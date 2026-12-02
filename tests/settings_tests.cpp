// Settings: XDG directory, config key=value round trip, favourites, atomic writes.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <chrono>

#include "core/settings.hpp"
#include "support/check.hpp"

using namespace modconductor;
namespace fs = std::filesystem;

namespace {

std::string read_all(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

void write_text(const fs::path& p, const std::string& text) {
  std::ofstream f(p, std::ios::binary);
  f << text;
}

bool has_tmp_files(const fs::path& dir) {
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().extension() == ".tmp") return true;
  return false;
}

}  // namespace

int main() {
  const fs::path base = fs::temp_directory_path() /
                        ("modconductor_settings_tests_" + std::to_string(static_cast<long long>(::getpid())));
  fs::remove_all(base);
  fs::create_directories(base);
  const fs::path xdg = base / "xdg";
  const fs::path dir = xdg / "modconductor";

  {  // a stale temp file with the same pid/counter name does not fail the save
    const fs::path d = base / "stale";
    Settings s = Settings::load_from(d);
    s.set_volume(0.4);
    fs::create_directories(d);
    // First save in the process: the counter is 0. Occupy 0..2.
    for (int i = 0; i < 3; ++i)
      std::ofstream(d / ("config." + std::to_string(::getpid()) + "." + std::to_string(i) + ".tmp")) << "x";
    CHECK(s.save());
    CHECK_EQ(Settings::load_from(d).volume(), 0.4);
  }


  // --- directory resolution ---------------------------------------------------------
  ::setenv("XDG_CONFIG_HOME", xdg.c_str(), 1);
  ::setenv("HOME", (base / "home").c_str(), 1);
  CHECK(Settings::default_dir() == std::optional<fs::path>(dir));
  ::setenv("XDG_CONFIG_HOME", "relative/ignored", 1);
  CHECK(Settings::default_dir() == std::optional<fs::path>(base / "home" / ".config" / "modconductor"));
  ::unsetenv("XDG_CONFIG_HOME");
  CHECK(Settings::default_dir() == std::optional<fs::path>(base / "home" / ".config" / "modconductor"));
  ::unsetenv("HOME");
  CHECK(!Settings::default_dir());
  {
    Settings mem = Settings::load();  // warns once, runs in memory
    CHECK(mem.in_memory());
    CHECK(!mem.config_path());
    mem.set_volume(0.5);
    CHECK(mem.save());  // a no-op that succeeds
  }
  ::setenv("HOME", (base / "home").c_str(), 1);
  ::setenv("XDG_CONFIG_HOME", xdg.c_str(), 1);

  // --- missing files: defaults, and the directory is not created ----------------------
  {
    Settings s = Settings::load();
    CHECK(!s.in_memory());
    CHECK(s.dir() == std::optional<fs::path>(dir));
    CHECK_EQ(s.volume(), 1.0);
    CHECK(s.favorites().empty());
    CHECK(!fs::exists(dir));
    CHECK(s.effects_path() == std::optional<fs::path>(dir / "effects"));
  }

  // --- volume round trip, clamping, parse --------------------------------------------
  {
    Settings s = Settings::load();
    s.set_volume(0.42);
    CHECK(s.save_config());
    CHECK(fs::exists(dir / "config"));
    CHECK(!has_tmp_files(dir));
    Settings t = Settings::load();
    CHECK_EQ(t.volume(), 0.42);
    t.set_volume(3.0);
    CHECK_EQ(t.volume(), 1.0);
    t.set_volume(-1.0);
    CHECK_EQ(t.volume(), 0.0);
    CHECK_EQ(Settings::parse_volume("0.25"), 0.25);
    CHECK_EQ(Settings::parse_volume(" 7 "), 1.0);
    CHECK_EQ(Settings::parse_volume("loud", 0.3), 0.3);
    CHECK_EQ(Settings::parse_volume("nan", 0.3), 0.3);
  }

  // --- unknown keys and comments ------------------------------------------------------
  {
    write_text(dir / "config",
               "# a comment\n"
               "\n"
               "volume = 0.75\r\n"
               "effect.reverb=freeverb\n"
               "garbage line without equals\n"
               "future.key = some value\n");
    Settings s = Settings::load();
    CHECK_EQ(s.volume(), 0.75);
    CHECK(s.get("effect.reverb") == std::optional<std::string>("freeverb"));
    CHECK(s.get("future.key") == std::optional<std::string>("some value"));
    CHECK(!s.get("missing"));
    s.set_volume(0.5);
    s.set("effect.delay", "tape");
    CHECK(s.save_config());
    const std::string text = read_all(dir / "config");
    CHECK(text.find("effect.reverb=freeverb\n") != std::string::npos);
    CHECK(text.find("future.key=some value\n") != std::string::npos);
    CHECK(text.find("effect.delay=tape\n") != std::string::npos);
    CHECK(text.find("volume=0.5\n") != std::string::npos);
    Settings t = Settings::load();
    CHECK_EQ(t.volume(), 0.5);
    CHECK(t.get("effect.delay") == std::optional<std::string>("tape"));
    CHECK(!has_tmp_files(dir));
  }

  // --- keys with line breaks or '=' are rejected; values have line breaks replaced ----
  {
    write_text(dir / "config", "volume=0.25\n");
    Settings s = Settings::load();
    s.set("x\nvolume", "0.9");
    s.set("y\rvolume", "0.9");
    s.set("a=b", "1");
    s.set("ctl\x01key", "1");
    s.set("ok.key", "line1\nvolume=0.9\rmore");
    CHECK(!s.get("x\nvolume"));
    CHECK(!s.get("y\rvolume"));
    CHECK(!s.get("a=b"));
    CHECK(!s.get("ctl\x01key"));
    CHECK(s.get("ok.key") == std::optional<std::string>("line1 volume=0.9 more"));
    CHECK(s.save_config());
    Settings t = Settings::load();
    CHECK_EQ(t.volume(), 0.25);
    CHECK(t.get("ok.key") == std::optional<std::string>("line1 volume=0.9 more"));
    CHECK(!t.get("x"));
    CHECK(!t.get("y"));
    CHECK(!t.get("a"));
  }

  // --- favourites -------------------------------------------------------------------------
  {
    Settings s = Settings::load();
    const std::vector<fs::path> favs = {"/music/with space/song one.xm", "/music/b.mod"};
    s.set_favorites(favs);
    CHECK(s.save_favorites());
    CHECK(!has_tmp_files(dir));
    Settings t = Settings::load();
    CHECK(t.favorites() == favs);

    write_text(dir / "favorites", "/a/x.it\n\n   \n/b/y z.s3m\r\n");
    Settings u = Settings::load();
    CHECK(u.favorites() == (std::vector<fs::path>{"/a/x.it", "/b/y z.s3m"}));

    fs::remove(dir / "favorites");
    Settings v = Settings::load();
    CHECK(v.favorites().empty());
  }

  // --- atomic writes: a failed write leaves the old file and no temp file --------------------
  {
    const fs::path target = dir / "atomic";
    CHECK(Settings::write_atomic(target, "one\n"));
    CHECK_EQ(read_all(target), std::string("one\n"));
    CHECK(Settings::write_atomic(target, "two\n"));
    CHECK_EQ(read_all(target), std::string("two\n"));
    CHECK(!fs::exists(dir / "atomic.tmp"));

    // rename onto a non-empty directory fails.
    const fs::path blocked = dir / "blocked";
    fs::create_directories(blocked / "child");
    CHECK(!Settings::write_atomic(blocked, "x"));
    CHECK(fs::is_directory(blocked));
    CHECK(!fs::exists(dir / "blocked.tmp"));
  }

  // --- merge across instances ----------------------------------------------------------------
  {
    const fs::path d = base / "merge";
    fs::create_directories(d);
    write_text(d / "config", "volume=0.5\neffect.x=one\nother=keep\n");
    write_text(d / "favorites", "/a.xm\n/b.xm\n/c.xm\n");
    Settings a = Settings::load_from(d);
    Settings b = Settings::load_from(d);
    a.set("effect.x", "two");
    b.set_volume(0.8);
    b.set("new.key", "n");
    CHECK(a.save());
    CHECK(b.save());
    Settings r = Settings::load_from(d);
    CHECK(r.get("effect.x") == std::optional<std::string>("two"));  // A's change survives B's save
    CHECK_EQ(r.volume(), 0.8);                                      // B's change
    CHECK(r.get("other") == std::optional<std::string>("keep"));
    CHECK(r.get("new.key") == std::optional<std::string>("n"));

    // A saved a key, then B saves without touching it: B must not revert it.
    a.set("effect.x", "three");
    CHECK(a.save());
    b.set("other", "changed");
    CHECK(b.save());
    r = Settings::load_from(d);
    CHECK(r.get("effect.x") == std::optional<std::string>("three"));
    CHECK(r.get("other") == std::optional<std::string>("changed"));

    // Favourites: A adds, B removes another; disk order kept, additions appended.
    a.set_favorites({"/a.xm", "/b.xm", "/c.xm", "/new-a.xm"});
    b.set_favorites({"/a.xm", "/c.xm"});
    CHECK(a.save());
    CHECK(b.save());
    r = Settings::load_from(d);
    CHECK(r.favorites() == (std::vector<fs::path>{"/a.xm", "/c.xm", "/new-a.xm"}));
    // B's later save keeps A's addition; A removing it works.
    b.set_favorites({"/a.xm", "/c.xm", "/new-b.xm"});
    CHECK(b.save());
    a.set_favorites({"/a.xm", "/b.xm", "/c.xm"});  // A removes /new-a.xm
    CHECK(a.save());
    r = Settings::load_from(d);
    CHECK(r.favorites() == (std::vector<fs::path>{"/a.xm", "/c.xm", "/new-b.xm"}));
    CHECK(!has_tmp_files(d));
  }

  // --- lock held elsewhere: try_save writes nothing, save() falls back after the wait ----------
  {
    const fs::path d = base / "lock";
    fs::create_directories(d);
    Settings s = Settings::load_from(d);
    s.set_volume(0.3);
    const int fd = ::open((d / ".lock").c_str(), O_RDWR | O_CREAT, 0644);
    CHECK(fd >= 0);
    CHECK(::flock(fd, LOCK_EX) == 0);
    CHECK(!s.try_save());
    CHECK(!fs::exists(d / "config"));
    CHECK(s.save_config(std::chrono::milliseconds(50)));  // unmerged fallback
    CHECK(fs::exists(d / "config"));
    ::close(fd);
    CHECK(s.try_save());
  }

  // --- unique temporary files, none left behind -------------------------------------------------
  {
    const fs::path d = base / "tmpfiles";
    fs::create_directories(d);
    write_text(d / "f.tmp", "stale");
    CHECK(Settings::write_atomic(d / "f", "1"));
    CHECK(Settings::write_atomic(d / "f", "2"));
    CHECK_EQ(read_all(d / "f"), std::string("2"));
    CHECK_EQ(read_all(d / "f.tmp"), std::string("stale"));  // never the shared name
    fs::remove(d / "f.tmp");
    CHECK(!has_tmp_files(d));
    // Failed rename (target is a non-empty directory): no temporary file left.
    fs::create_directories(d / "g" / "child");
    CHECK(!Settings::write_atomic(d / "g", "x"));
    CHECK(!has_tmp_files(d));
    // A failed settings save leaves none either.
    fs::create_directories(d / "config" / "child");
    Settings s = Settings::load_from(d);
    s.set_volume(0.1);
    CHECK(!s.save_config());
    CHECK(!has_tmp_files(d));
  }

  // --- debounced autosave (injected clock) -------------------------------------------------------
  {
    using namespace std::chrono_literals;
    const fs::path d = base / "autosave";
    Settings s = Settings::load_from(d);
    SettingsAutosave as(s);
    const auto t0 = SettingsAutosave::Clock::time_point{} + 100s;
    std::vector<fs::path> favs;
    auto fav_fn = [&] { return favs; };
    CHECK(!as.tick(t0, 1.0, false, 0, fav_fn));  // first observation: nothing to save
    CHECK(!as.pending());
    CHECK(!fs::exists(d / "config"));
    CHECK(!as.tick(t0 + 100ms, 0.6, false, 0, fav_fn));  // volume changed: pending, not due
    CHECK(as.pending());
    CHECK(!as.tick(t0 + 600ms, 0.6, false, 0, fav_fn));
    CHECK(!fs::exists(d / "config"));
    CHECK(as.tick(t0 + 1100ms, 0.6, false, 0, fav_fn));  // a second after the change
    CHECK(!as.pending());
    CHECK_EQ(Settings::load_from(d).volume(), 0.6);
    favs = {"/x.xm"};
    CHECK(!as.tick(t0 + 2000ms, 0.6, true, 1, fav_fn));  // hide_empty + favourites
    CHECK(as.tick(t0 + 3000ms, 0.6, true, 1, fav_fn));
    Settings r = Settings::load_from(d);
    CHECK(r.get("instruments.hide_empty") == std::optional<std::string>("1"));
    CHECK(r.favorites() == (std::vector<fs::path>{"/x.xm"}));
    fs::remove(d / "config");  // no change, no write
    CHECK(!as.tick(t0 + 9000ms, 0.6, true, 1, fav_fn));
    CHECK(!fs::exists(d / "config"));
  }

  {  // debounce: due 1 s after the LAST change, capped at 5 s after the first
    using namespace std::chrono_literals;
    const fs::path d = base / "debounce";
    Settings s = Settings::load_from(d);
    SettingsAutosave as(s);
    const auto t0 = SettingsAutosave::Clock::time_point{} + 100s;
    std::vector<fs::path> favs;
    auto fav_fn = [&] { return favs; };
    as.tick(t0, 1.0, false, 0, fav_fn);
    as.tick(t0 + 100ms, 0.9, false, 0, fav_fn);
    as.tick(t0 + 800ms, 0.8, false, 0, fav_fn);          // moves the deadline to +1800 ms
    CHECK(!as.tick(t0 + 1200ms, 0.8, false, 0, fav_fn));
    CHECK(as.tick(t0 + 1900ms, 0.8, false, 0, fav_fn));
    CHECK_EQ(Settings::load_from(d).volume(), 0.8);
    double v = 0.8;
    bool saved = false;
    for (int ms = 2000; ms < 8000 && !saved; ms += 500) {  // held key, never idle for 1 s
      v -= 0.01;
      saved = as.tick(t0 + std::chrono::milliseconds(ms), v, false, 0, fav_fn);
    }
    CHECK(saved);  // the cap forced a save
  }

  std::error_code ec;
  fs::remove_all(base, ec);
  return check::report();
}
