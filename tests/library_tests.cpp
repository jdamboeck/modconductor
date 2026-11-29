// Library scanner: enumeration, probing, metadata, ordering, progress, cancel.
// Uses MODs from support/make_module; needs no third-party module.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>
#include <sys/wait.h>
#include <unistd.h>

#include "core/library.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"

using namespace modconductor;
using namespace modconductor::test;
namespace fs = std::filesystem;

namespace {

ModuleSpec simple_spec(const std::string& title, int orders = 1) {
  ModuleSpec spec;
  spec.title = title;
  spec.channels = 4;
  ModSample s;
  s.name = "tone";
  for (int i = 0; i < 32; ++i) s.data.push_back(static_cast<std::int8_t>(i < 16 ? 64 : -64));
  spec.samples.push_back(s);
  for (int i = 0; i < orders; ++i) spec.orders.push_back(0);
  ModPattern p;
  p.at(0, 0) = ModCell{49, 1, 0, 0};
  spec.patterns.push_back(p);
  return spec;
}

void write_text(const fs::path& p, const std::string& text) {
  std::ofstream f(p, std::ios::binary);
  f << text;
}

struct TempDir {
  fs::path path;
  TempDir() {
    path = fs::temp_directory_path() /
           ("modconductor_library_tests_" + std::to_string(static_cast<long long>(::getpid())));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::vector<std::string> names(const std::vector<Track>& tracks) {
  std::vector<std::string> out;
  for (const auto& t : tracks) out.push_back(t.path.filename().string());
  return out;
}

bool contains(const std::vector<std::string>& v, const std::string& s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}

Track typed(const std::string& type, const std::string& path) {
  Track t;
  t.type = type;
  t.path = path;
  return t;
}

}  // namespace

int main() {
  TempDir tmp;
  const fs::path root = tmp.path / "lib";
  fs::create_directories(root / "sub");
  write_file(root / "top.mod", make_module(simple_spec("Top Song")));
  write_file(root / "sub" / "nested.mod", make_module(simple_spec("Nested", 2)));
  write_file(root / "untitled.mod", make_module(simple_spec("")));
  write_file(root / "padded.mod", make_module(simple_spec("  Pad\tded  ")));
  write_text(root / "bad.mod", std::string(4000, 'x'));
  write_text(root / "readme.txt", "not a module\n");
  const fs::path outside = tmp.path / "explicit.dat";  // explicit file, unusual extension
  write_file(outside, make_module(simple_spec("Explicit")));

  // --- extensions -------------------------------------------------------------
  CHECK(has_supported_extension("a.mod"));
  CHECK(has_supported_extension("a.XM"));
  CHECK(has_supported_extension("dir/a.S3m"));
  CHECK(!has_supported_extension("a.txt"));
  CHECK(!has_supported_extension("mod"));

  // --- clean_title ------------------------------------------------------------
  CHECK_EQ(clean_title("  hello \x01world\t "), std::string("hello  world"));
  CHECK_EQ(clean_title("\x02\x03  "), std::string());

  // --- recursive scan (default) -----------------------------------------------
  {
    const std::vector<fs::path> inputs = {root};
    ScanResult r = scan_library(inputs);
    const auto n = names(r.tracks);
    CHECK(!r.cancelled);
    CHECK_EQ(r.tracks.size(), std::size_t{4});
    CHECK(contains(n, "top.mod"));
    CHECK(contains(n, "nested.mod"));
    CHECK(contains(n, "untitled.mod"));
    CHECK(!contains(n, "bad.mod"));
    CHECK(!contains(n, "readme.txt"));
    CHECK_EQ(r.skipped, std::size_t{1});  // bad.mod; readme.txt is ignored, not skipped
    for (std::size_t i = 0; i < r.tracks.size(); ++i) {
      const Track& t = r.tracks[i];
      CHECK_EQ(t.id, i);
      CHECK(t.path.is_absolute());
      CHECK(t.path == t.path.lexically_normal());
      CHECK_EQ(t.type, std::string("mod"));
      CHECK_EQ(t.nch, 4);
      CHECK(t.duration_s > 0.0);
      CHECK(t.artist.empty());
      if (t.path.filename() == "untitled.mod") CHECK_EQ(t.title, std::string("untitled.mod"));
      if (t.path.filename() == "top.mod") CHECK_EQ(t.title, std::string("Top Song"));
      if (t.path.filename() == "padded.mod") CHECK_EQ(t.title, std::string("Pad ded"));
    }
    // Sorted by path case-insensitively within the MOD group.
    CHECK(std::is_sorted(r.tracks.begin(), r.tracks.end(), track_less));
  }

  // --- non-recursive --------------------------------------------------------------
  {
    const std::vector<fs::path> inputs = {root};
    ScanOptions opt;
    opt.recursive = false;
    ScanResult r = scan_library(inputs, opt);
    const auto n = names(r.tracks);
    CHECK_EQ(r.tracks.size(), std::size_t{3});
    CHECK(contains(n, "top.mod"));
    CHECK(!contains(n, "nested.mod"));
  }

  // --- explicit files always included; duplicates once; missing inputs skipped ---
  {
    const std::vector<fs::path> inputs = {
        outside, root / "top.mod", root / "sub" / ".." / "top.mod", root / "sub", root / "missing.mod"};
    ScanOptions opt;
    opt.recursive = false;
    ScanResult r = scan_library(inputs, opt);
    const auto n = names(r.tracks);
    CHECK_EQ(r.tracks.size(), std::size_t{3});
    CHECK(contains(n, "explicit.dat"));
    CHECK(contains(n, "nested.mod"));
    CHECK_EQ(std::count(n.begin(), n.end(), std::string("top.mod")), 1);
    CHECK_EQ(r.skipped, std::size_t{1});  // missing.mod
  }
  {
    // A recursive scan of root plus root/sub lists nested.mod once.
    const std::vector<fs::path> inputs = {root, root / "sub", root / "sub" / "nested.mod"};
    const auto files = enumerate_candidates(inputs, true);
    const auto c = std::count_if(files.begin(), files.end(),
                                 [](const fs::path& p) { return p.filename() == "nested.mod"; });
    CHECK_EQ(c, 1);
  }

  // --- metadata from the skip-samples load matches a full load -------------------
  {
    const fs::path p = root / "sub" / "nested.mod";
    Track t;
    REQUIRE(load_track(p, t));
    std::ifstream f(p, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::ostringstream log;
    openmpt::module full(bytes, log);
    CHECK(std::fabs(full.get_duration_seconds() - t.duration_s) < 1e-9);
    CHECK_EQ(static_cast<int>(full.get_num_channels()), t.nch);
    Track junk;
    CHECK(!load_track(root / "bad.mod", junk));
    CHECK(!load_track(root / "does-not-exist.mod", junk));
  }

  // --- format_rank / sort_tracks ----------------------------------------------------
  {
    CHECK_EQ(format_rank("xm"), 0);
    CHECK_EQ(format_rank("MOD"), 1);
    CHECK_EQ(format_rank("s3m"), 2);
    CHECK_EQ(format_rank("it"), 3);
    CHECK_EQ(format_rank("669"), 4);
    CHECK_EQ(format_rank("mptm"), 4);

    std::vector<Track> v = {typed("it", "/a/1"), typed("xm", "/a/2"), typed("669", "/a/3"),
                            typed("mod", "/a/4"), typed("s3m", "/a/5")};
    sort_tracks(v);
    std::vector<std::string> types;
    for (const auto& t : v) types.push_back(t.type);
    CHECK(types == (std::vector<std::string>{"xm", "mod", "s3m", "it", "669"}));

    std::vector<Track> w = {typed("mtm", "/x"), typed("669", "/y"), typed("mod", "/b/Zed.mod"),
                            typed("mod", "/b/alpha.mod"), typed("mod", "/b/Beta.mod")};
    sort_tracks(w);
    CHECK_EQ(w[0].path.string(), std::string("/b/alpha.mod"));
    CHECK_EQ(w[1].path.string(), std::string("/b/Beta.mod"));
    CHECK_EQ(w[2].path.string(), std::string("/b/Zed.mod"));
    CHECK_EQ(w[3].type, std::string("669"));
    CHECK_EQ(w[4].type, std::string("mtm"));
  }

  // --- cancellation -------------------------------------------------------------
  {
    std::atomic<bool> cancel{true};
    const std::vector<fs::path> inputs = {root};
    ScanOptions opt;
    opt.cancel = &cancel;
    ScanResult r = scan_library(inputs, opt);
    CHECK(r.cancelled);
    CHECK(r.tracks.empty());
  }
  {
    // Cancel after the first file: the scan stops early with partial results.
    std::atomic<bool> cancel{false};
    const std::vector<fs::path> inputs = {root};
    ScanOptions opt;
    opt.threads = 1;
    opt.cancel = &cancel;
    std::size_t calls = 0;
    opt.progress = [&](std::size_t, std::size_t, const fs::path&) {
      ++calls;
      cancel.store(true);
    };
    ScanResult r = scan_library(inputs, opt);
    CHECK(r.cancelled);
    CHECK_EQ(calls, std::size_t{1});
    CHECK(r.tracks.size() + r.skipped <= 1);
  }

  // --- progress -------------------------------------------------------------------
  {
    const std::vector<fs::path> inputs = {root};
    ScanOptions opt;
    opt.threads = 4;
    std::vector<std::size_t> dones;
    std::size_t last_total = 0;
    opt.progress = [&](std::size_t done, std::size_t total, const fs::path&) {
      dones.push_back(done);
      last_total = total;
    };
    ScanResult r = scan_library(inputs, opt);
    CHECK(std::is_sorted(dones.begin(), dones.end()));
    REQUIRE(!dones.empty());
    CHECK_EQ(dones.back(), last_total);
    CHECK_EQ(last_total, std::size_t{5});  // four modules + bad.mod
    CHECK_EQ(r.tracks.size() + r.skipped, last_total);
  }

  // --- the stderr printer -----------------------------------------------------------
  {
    ScanResult r;
    r.tracks.resize(1830);
    r.skipped = 10;
    CHECK_EQ(ScanProgressPrinter::summary(r), std::string("found 1830 modules · 10 skipped"));

    auto read_back = [](std::FILE* f) {
      std::fflush(f);
      std::rewind(f);
      std::string s;
      int c;
      while ((c = std::fgetc(f)) != EOF) s.push_back(static_cast<char>(c));
      return s;
    };

    std::FILE* f = std::tmpfile();
    REQUIRE(f != nullptr);
    {
      ScanProgressPrinter p(f, false);
      p.update(1, 2, "/x/a.mod");
      p.update(2, 2, "/x/b.mod");
      p.finish(r);
    }
    CHECK_EQ(read_back(f), std::string("found 1830 modules · 10 skipped\n"));
    std::fclose(f);

    f = std::tmpfile();
    REQUIRE(f != nullptr);
    {
      ScanProgressPrinter p(f, true, 40);
      for (std::size_t i = 1; i <= 1000; ++i) p.update(i, 1000, "/very/long/directory/name/song.xm");
      p.finish(r);
    }
    const std::string out = read_back(f);
    std::fclose(f);
    const auto updates = std::count(out.begin(), out.end(), '\r');
    CHECK(out.rfind("\r\x1b[Kscanning 1/1000 · ", 0) == 0);
    CHECK(out.find("scanning 1000/1000 · ") != std::string::npos);
    CHECK(updates >= 3);    // first, last, and the final clear
    CHECK(updates < 100);   // throttled
    CHECK(out.find("song.xm") != std::string::npos);
    CHECK(out.find("/very/long") == std::string::npos);  // truncated from the left
    const std::string tail = "\r\x1b[Kfound 1830 modules · 10 skipped\n";
    CHECK(out.size() >= tail.size() && out.compare(out.size() - tail.size(), tail.size(), tail) == 0);
  }

  // Control bytes in a file name never reach the terminal.
  {
    std::FILE* f = std::tmpfile();
    REQUIRE(f != nullptr);
    {
      ScanProgressPrinter p(f, true, 80);
      p.update(1, 1, std::string("/x/a\x1b]0;t\x07\nb\rc\x7f.mod"));
    }
    std::fflush(f);
    std::rewind(f);
    std::string out;
    int c;
    while ((c = std::fgetc(f)) != EOF) out.push_back(static_cast<char>(c));
    std::fclose(f);
    CHECK_EQ(out, std::string("\r\x1b[Kscanning 1/1 · /x/a?]0;t??b?c?.mod"));
  }

  // C1 controls (U+0080..U+009F, UTF-8 C2 80..C2 9F) are replaced too; other
  // non-ASCII text such as U+00A0 and "é" is kept.
  {
    std::FILE* f = std::tmpfile();
    REQUIRE(f != nullptr);
    {
      ScanProgressPrinter p(f, true, 80);
      p.update(1, 1, std::string("/x/a\xC2\x9B" "2Jb\xC2\x9D" "0;t\xC2\x80\xC2\x9F\xC2\xA0\xC3\xA9.mod"));
    }
    std::fflush(f);
    std::rewind(f);
    std::string out;
    int c;
    while ((c = std::fgetc(f)) != EOF) out.push_back(static_cast<char>(c));
    std::fclose(f);
    CHECK_EQ(out, std::string("\r\x1b[Kscanning 1/1 · /x/a?2Jb?0;t??\xC2\xA0\xC3\xA9.mod"));
  }

  // --- SIGINT helper ----------------------------------------------------------------
  {
    struct sigaction before {};
    sigaction(SIGINT, nullptr, &before);
    {
      ScopedSigintCancel guard;
      CHECK(!guard.cancelled());
      std::raise(SIGINT);
      CHECK(guard.cancelled());
      struct sigaction during {};
      sigaction(SIGINT, nullptr, &during);
      CHECK(during.sa_handler != before.sa_handler);
    }
    struct sigaction after {};
    sigaction(SIGINT, nullptr, &after);
    CHECK(after.sa_handler == before.sa_handler);
  }

  // A second Ctrl+C restores the default handler and re-raises: run it in a
  // child so only the child dies.
  {
    std::fflush(nullptr);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
      struct sigaction dfl {};
      dfl.sa_handler = SIG_DFL;
      sigemptyset(&dfl.sa_mask);
      sigaction(SIGINT, &dfl, nullptr);
      ScopedSigintCancel guard;
      std::raise(SIGINT);
      if (!guard.cancelled()) _exit(2);
      std::raise(SIGINT);  // must not return
      _exit(3);
    }
    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    CHECK(WIFSIGNALED(status));
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGINT);
  }

  return check::report();
}
