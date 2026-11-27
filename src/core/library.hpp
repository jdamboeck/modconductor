#pragma once

// Library scanner: turns the command-line inputs (files and directories) into
// a sorted list of Tracks with their static metadata. Metadata is loaded once,
// before the UI starts, on all cores. No FTXUI, no Player dependency.

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modconductor {

using TrackId = std::size_t;

struct Track {
  TrackId id = 0;               // stable index into the scan result / Session::tracks()
  std::filesystem::path path;   // absolute, lexically normal
  std::string title;            // trimmed metadata title, or the file name if empty
  std::string artist;           // may be empty (XM has no artist field)
  std::string type;             // lowercase get_metadata("type"), e.g. "xm", "mod"
  int nch = 0;                  // get_num_channels()
  double duration_s = 0.0;      // <= 0 or NaN means unknown (UI shows ··:··)
};

// Format-group rank: xm 0, mod 1, s3m 2, it 3, anything else 4.
int format_rank(std::string_view type);

// Deterministic order: XM, MOD, S3M, IT, other types alphabetically, then the
// path case-insensitively (ties broken by the exact path). Does not touch ids.
bool track_less(const Track& a, const Track& b);
void sort_tracks(std::vector<Track>& tracks);

// Title cleanup: control characters become spaces, surrounding whitespace is
// trimmed. Returns an empty string when nothing printable is left.
std::string clean_title(std::string_view raw);

// Lowercase extensions libopenmpt can load (openmpt::get_supported_extensions()).
const std::vector<std::string>& supported_extensions();
bool has_supported_extension(const std::filesystem::path& p);

// (done, total, path): called after each file, serialised, done never decreases.
using ScanProgress =
    std::function<void(std::size_t done, std::size_t total, const std::filesystem::path& path)>;

struct ScanOptions {
  bool recursive = true;
  ScanProgress progress;                     // may be empty
  const std::atomic<bool>* cancel = nullptr; // polled between files
  unsigned threads = 0;                      // 0 = max(1, hardware_concurrency())
};

struct ScanResult {
  std::vector<Track> tracks;  // sorted (sort_tracks), id == index
  std::size_t skipped = 0;    // unreadable, not a module, or a missing input
  bool cancelled = false;
};

// Candidate enumeration (step 1 of scan_library): explicit files are always
// included; directories contribute files with a supported extension, either
// recursively (without following directory symlinks, skipping permission
// errors) or only their direct children. Duplicates (by canonical path) are
// removed, keeping the first. Inputs that do not exist are counted in *missing.
std::vector<std::filesystem::path> enumerate_candidates(
    std::span<const std::filesystem::path> inputs, bool recursive,
    std::size_t* missing = nullptr, const std::atomic<bool>* cancel = nullptr);

// Loads metadata for one file: probe_file_header first, then openmpt::module
// with load.skip_samples / load.skip_plugins and a silent log. Returns false
// when the file is not a loadable module. Sets everything except id.
bool load_track(const std::filesystem::path& path, Track& out);

// Enumerates, then probes and loads in parallel. Empty inputs = current directory.
ScanResult scan_library(std::span<const std::filesystem::path> inputs,
                        const ScanOptions& options = {});

// The default stderr progress printer. On a TTY it writes
// "\r\x1b[Kscanning 812/1840 · <path>" at most 20 times per second (the
// first and the last update always print); finish() then clears the line and
// prints one summary line "found 1830 modules · 10 skipped". Off a TTY only
// the summary is printed.
class ScanProgressPrinter {
 public:
  explicit ScanProgressPrinter(std::FILE* out = stderr);
  ScanProgressPrinter(std::FILE* out, bool tty, std::size_t width = 0);

  void update(std::size_t done, std::size_t total, const std::filesystem::path& path);
  void finish(const ScanResult& result);
  ScanProgress callback();  // forwards to update(); the printer must outlive it

  static std::string summary(const ScanResult& result);

 private:
  std::FILE* out_;
  bool tty_;
  std::size_t width_;
  long long last_ns_ = -1;
  bool line_open_ = false;
};

// Installs a SIGINT handler that sets a lock-free atomic flag; the previous
// handler is restored on destruction. A second Ctrl+C while the flag is set
// restores the default handler and re-raises, so the process exits.
// Only one instance may exist at a time.
class ScopedSigintCancel {
 public:
  ScopedSigintCancel();
  ~ScopedSigintCancel();
  ScopedSigintCancel(const ScopedSigintCancel&) = delete;
  ScopedSigintCancel& operator=(const ScopedSigintCancel&) = delete;

  const std::atomic<bool>& flag() const;
  bool cancelled() const { return flag().load(std::memory_order_relaxed); }
};

}  // namespace modconductor
