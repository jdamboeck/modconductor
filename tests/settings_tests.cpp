// Settings: XDG directory, config key=value round trip, favourites, atomic writes.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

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

  std::error_code ec;
  fs::remove_all(base, ec);
  return check::report();
}
