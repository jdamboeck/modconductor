#include "core/library.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>
#include <thread>

#include <sys/ioctl.h>
#include <unistd.h>

#include <libopenmpt/libopenmpt.hpp>

namespace modconductor {
namespace fs = std::filesystem;

namespace {

std::string to_lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

int compare_ci(std::string_view a, std::string_view b) {
  const std::size_t n = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i) {
    const int ca = std::tolower(static_cast<unsigned char>(a[i]));
    const int cb = std::tolower(static_cast<unsigned char>(b[i]));
    if (ca != cb) return ca < cb ? -1 : 1;
  }
  if (a.size() == b.size()) return 0;
  return a.size() < b.size() ? -1 : 1;
}

fs::path absolute_normal(const fs::path& p) {
  std::error_code ec;
  fs::path abs = fs::absolute(p, ec);
  if (ec) abs = p;
  return abs.lexically_normal();
}

// Canonical key for duplicate removal; falls back to the lexical path.
std::string dedupe_key(const fs::path& abs) {
  std::error_code ec;
  fs::path c = fs::weakly_canonical(abs, ec);
  return ec ? abs.string() : c.string();
}

bool cancel_requested(const std::atomic<bool>* cancel) {
  return cancel != nullptr && cancel->load(std::memory_order_relaxed);
}

// Reads the probe header first and the rest of the file only when the probe
// does not reject it.
enum class ReadResult { Ok, Rejected, Error };

ReadResult read_probed(const fs::path& path, std::vector<std::uint8_t>& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return ReadResult::Error;
  f.seekg(0, std::ios::end);
  const std::streamoff size = f.tellg();
  if (size <= 0) return ReadResult::Rejected;
  f.seekg(0, std::ios::beg);
  const auto filesize = static_cast<std::uint64_t>(size);
  const std::size_t head =
      static_cast<std::size_t>(std::min<std::uint64_t>(filesize, openmpt::probe_file_header_get_recommended_size()));
  out.resize(head);
  if (!f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(head))) return ReadResult::Error;
  if (openmpt::probe_file_header(openmpt::probe_file_header_flags_default2, out.data(), head, filesize) ==
      openmpt::probe_file_header_result_failure)
    return ReadResult::Rejected;
  out.resize(static_cast<std::size_t>(filesize));
  const auto rest = static_cast<std::streamsize>(filesize - head);
  if (rest > 0 && !f.read(reinterpret_cast<char*>(out.data() + head), rest)) return ReadResult::Error;
  return ReadResult::Ok;
}

long long now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

int format_rank(std::string_view type) {
  static constexpr std::array<std::string_view, 4> kOrder = {"xm", "mod", "s3m", "it"};
  const std::string t = to_lower(type);
  for (std::size_t i = 0; i < kOrder.size(); ++i)
    if (t == kOrder[i]) return static_cast<int>(i);
  return static_cast<int>(kOrder.size());
}

bool track_less(const Track& a, const Track& b) {
  const int ra = format_rank(a.type);
  const int rb = format_rank(b.type);
  if (ra != rb) return ra < rb;
  if (ra == format_rank("")) {
    const int t = compare_ci(a.type, b.type);
    if (t != 0) return t < 0;
  }
  const std::string pa = a.path.string();
  const std::string pb = b.path.string();
  const int c = compare_ci(pa, pb);
  if (c != 0) return c < 0;
  return pa < pb;
}

void sort_tracks(std::vector<Track>& tracks) {
  std::stable_sort(tracks.begin(), tracks.end(), track_less);
}

std::string clean_title(std::string_view raw) {
  std::string s(raw);
  for (char& c : s) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F) c = ' ';
  }
  const auto first = s.find_first_not_of(' ');
  if (first == std::string::npos) return {};
  const auto last = s.find_last_not_of(' ');
  return s.substr(first, last - first + 1);
}

const std::vector<std::string>& supported_extensions() {
  static const std::vector<std::string> exts = [] {
    std::vector<std::string> v;
    for (const auto& e : openmpt::get_supported_extensions()) v.push_back(to_lower(e));
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
  }();
  return exts;
}

bool has_supported_extension(const fs::path& p) {
  std::string ext = p.extension().string();
  if (ext.size() < 2) return false;
  ext = to_lower(std::string_view(ext).substr(1));
  const auto& exts = supported_extensions();
  return std::binary_search(exts.begin(), exts.end(), ext);
}

std::vector<fs::path> enumerate_candidates(std::span<const fs::path> inputs, bool recursive,
                                           std::size_t* missing,
                                           const std::atomic<bool>* cancel) {
  std::vector<fs::path> out;
  std::set<std::string> seen;
  std::size_t n_missing = 0;

  auto add = [&](const fs::path& p) {
    fs::path abs = absolute_normal(p);
    if (seen.insert(dedupe_key(abs)).second) out.push_back(std::move(abs));
  };

  // Sorted per directory so the progress order is reproducible.
  auto add_sorted = [&](std::vector<fs::path>& found) {
    std::sort(found.begin(), found.end());
    for (const auto& f : found) add(f);
  };

  for (const fs::path& input : inputs) {
    if (cancel_requested(cancel)) break;
    std::error_code ec;
    const fs::file_status st = fs::status(input, ec);
    if (ec || !fs::exists(st)) {
      ++n_missing;
      continue;
    }
    if (!fs::is_directory(st)) {
      add(input);  // explicit files are always included
      continue;
    }

    std::vector<fs::path> found;
    auto consider = [&](const fs::directory_entry& entry) {
      std::error_code fec;
      if (entry.is_regular_file(fec) && !fec && has_supported_extension(entry.path()))
        found.push_back(entry.path());
    };
    if (recursive) {
      fs::recursive_directory_iterator it(input, fs::directory_options::skip_permission_denied, ec);
      for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (cancel_requested(cancel)) break;
        consider(*it);
      }
    } else {
      fs::directory_iterator it(input, fs::directory_options::skip_permission_denied, ec);
      for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (cancel_requested(cancel)) break;
        consider(*it);
      }
    }
    add_sorted(found);
  }
  if (missing != nullptr) *missing = n_missing;
  return out;
}

bool load_track(const fs::path& path, Track& out) {
  std::vector<std::uint8_t> data;
  if (read_probed(path, data) != ReadResult::Ok) return false;

  try {
    std::ostringstream silent;
    const std::map<std::string, std::string> ctls = {
        {"load.skip_samples", "1"},
        {"load.skip_plugins", "1"},
    };
    openmpt::module mod(data.data(), data.size(), silent, ctls);
    out.path = absolute_normal(path);
    out.title = clean_title(mod.get_metadata("title"));
    if (out.title.empty()) out.title = out.path.filename().string();
    out.artist = clean_title(mod.get_metadata("artist"));
    out.type = to_lower(mod.get_metadata("type"));
    out.nch = static_cast<int>(mod.get_num_channels());
    out.duration_s = mod.get_duration_seconds();
    return true;
  } catch (...) {
    return false;
  }
}

ScanResult scan_library(std::span<const fs::path> inputs, const ScanOptions& options) {
  ScanResult result;
  const std::array<fs::path, 1> cwd = {fs::path(".")};
  if (inputs.empty()) inputs = cwd;

  std::size_t missing = 0;
  const std::vector<fs::path> files =
      enumerate_candidates(inputs, options.recursive, &missing, options.cancel);
  result.skipped = missing;

  const std::size_t total = files.size();
  std::vector<Track> loaded(total);
  std::vector<char> ok(total, 0);

  std::atomic<std::size_t> next{0};
  std::mutex progress_mutex;
  std::size_t done = 0;

  auto worker = [&] {
    for (;;) {
      if (cancel_requested(options.cancel)) return;
      const std::size_t i = next.fetch_add(1, std::memory_order_relaxed);
      if (i >= total) return;
      ok[i] = load_track(files[i], loaded[i]) ? 1 : 0;
      std::lock_guard<std::mutex> lock(progress_mutex);
      ++done;
      if (options.progress) options.progress(done, total, files[i]);
    }
  };

  unsigned n_threads = options.threads != 0 ? options.threads
                                            : std::max(1u, std::thread::hardware_concurrency());
  n_threads = static_cast<unsigned>(std::min<std::size_t>(n_threads, std::max<std::size_t>(total, 1)));
  {
    std::vector<std::jthread> pool;
    pool.reserve(n_threads);
    for (unsigned t = 0; t < n_threads; ++t) pool.emplace_back(worker);
  }

  result.cancelled = cancel_requested(options.cancel);
  // Files a cancelled scan never reached are neither found nor skipped.
  const std::size_t attempted = std::min(next.load(), total);
  for (std::size_t i = 0; i < total; ++i) {
    if (ok[i]) {
      result.tracks.push_back(std::move(loaded[i]));
    } else if (i < attempted) {
      ++result.skipped;
    }
  }
  sort_tracks(result.tracks);
  for (std::size_t i = 0; i < result.tracks.size(); ++i) result.tracks[i].id = i;
  return result;
}

// --- ScanProgressPrinter ---------------------------------------------------

namespace {

std::size_t terminal_width(std::FILE* out) {
  winsize ws{};
  if (ioctl(fileno(out), TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
  return 80;
}

// Replaces C0 control bytes, DEL and C1 controls (U+0080..U+009F, UTF-8
// C2 80..C2 9F) with '?', so a file name cannot break the single-line progress
// or send escape sequences (C1 CSI/OSC included) to the terminal.
std::string printable_path(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    const auto u = static_cast<unsigned char>(s[i]);
    if (u < 0x20 || u == 0x7F) {
      out.push_back('?');
    } else if (u == 0xC2 && i + 1 < s.size() &&
               static_cast<unsigned char>(s[i + 1]) >= 0x80 &&
               static_cast<unsigned char>(s[i + 1]) <= 0x9F) {
      out.push_back('?');
      ++i;
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

// Byte-truncates from the left, keeping the tail of the path ("…/dir/file.xm"),
// without splitting a UTF-8 sequence.
std::string truncate_left(const std::string& s, std::size_t max_cols) {
  if (max_cols == 0) return {};
  if (s.size() <= max_cols) return s;
  std::size_t start = s.size() - (max_cols - 1);
  while (start < s.size() && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) ++start;
  return "…" + s.substr(start);
}

}  // namespace

ScanProgressPrinter::ScanProgressPrinter(std::FILE* out)
    : ScanProgressPrinter(out, out != nullptr && isatty(fileno(out)) != 0) {}

ScanProgressPrinter::ScanProgressPrinter(std::FILE* out, bool tty, std::size_t width)
    : out_(out), tty_(tty), width_(width) {
  if (tty_ && width_ == 0 && out_ != nullptr) width_ = terminal_width(out_);
  if (width_ == 0) width_ = 80;
}

void ScanProgressPrinter::update(std::size_t done, std::size_t total, const fs::path& path) {
  if (!tty_ || out_ == nullptr) return;
  constexpr long long kMinIntervalNs = 50'000'000;  // 20 updates per second
  const long long t = now_ns();
  if (last_ns_ >= 0 && done < total && t - last_ns_ < kMinIntervalNs) return;
  last_ns_ = t;
  const std::string prefix = "scanning " + std::to_string(done) + "/" + std::to_string(total) + " · ";
  const std::size_t prefix_cols = prefix.size() - 1;  // the middle dot is 2 bytes, 1 column
  const std::size_t room = width_ > prefix_cols + 1 ? width_ - prefix_cols - 1 : 0;
  const std::string line = prefix + truncate_left(printable_path(path.string()), room);
  std::fprintf(out_, "\r\x1b[K%s", line.c_str());
  std::fflush(out_);
  line_open_ = true;
}

std::string ScanProgressPrinter::summary(const ScanResult& result) {
  std::string s = "found " + std::to_string(result.tracks.size()) +
                  (result.tracks.size() == 1 ? " module" : " modules");
  s += " · " + std::to_string(result.skipped) + " skipped";
  if (result.cancelled) s += " · cancelled";
  return s;
}

void ScanProgressPrinter::finish(const ScanResult& result) {
  if (out_ == nullptr) return;
  if (tty_ && line_open_) std::fputs("\r\x1b[K", out_);
  line_open_ = false;
  std::fprintf(out_, "%s\n", summary(result).c_str());
  std::fflush(out_);
}

ScanProgress ScanProgressPrinter::callback() {
  return [this](std::size_t done, std::size_t total, const fs::path& path) { update(done, total, path); };
}

// --- ScopedSigintCancel ----------------------------------------------------

namespace {

static_assert(std::atomic<bool>::is_always_lock_free, "the SIGINT flag must be lock-free");

std::atomic<bool> g_sigint_flag{false};
struct sigaction g_previous_action {};

extern "C" void modconductor_sigint_handler(int sig) {
  if (g_sigint_flag.load(std::memory_order_relaxed)) {
    // Second Ctrl+C: give up on a graceful stop.
    struct sigaction dfl {};
    dfl.sa_handler = SIG_DFL;
    sigemptyset(&dfl.sa_mask);
    sigaction(sig, &dfl, nullptr);
    raise(sig);
    return;
  }
  g_sigint_flag.store(true, std::memory_order_relaxed);
}

}  // namespace

ScopedSigintCancel::ScopedSigintCancel() {
  g_sigint_flag.store(false, std::memory_order_relaxed);
  struct sigaction act {};
  act.sa_handler = modconductor_sigint_handler;
  sigemptyset(&act.sa_mask);
  act.sa_flags = 0;  // no SA_RESTART: blocking reads return early
  sigaction(SIGINT, &act, &g_previous_action);
}

ScopedSigintCancel::~ScopedSigintCancel() { sigaction(SIGINT, &g_previous_action, nullptr); }

const std::atomic<bool>& ScopedSigintCancel::flag() const { return g_sigint_flag; }

}  // namespace modconductor
