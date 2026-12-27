// modconductor entry point: arguments -> library scan -> Settings -> Session
// -> Player -> ConductorApp::run, with the MPRIS server around it.
//
// Order matters: the scan runs before audio or the terminal is opened, so its
// stderr progress line is visible and "no modules found" never touches
// PortAudio.
//
// --export branches off before the scan: one file is rendered through an
// ExportQueue, with no PortAudio, terminal UI or settings.

#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <sys/ioctl.h>
#include <unistd.h>

#include "audio/export/export_job.hpp"
#include "core/audio_output.hpp"
#include "core/cli_args.hpp"
#include "core/library.hpp"
#include "core/player.hpp"
#include "core/quit_signals.hpp"
#include "core/session.hpp"
#include "core/settings.hpp"
#include "mpris/mpris_server.hpp"
#include "ui/app.hpp"

#ifndef MODCONDUCTOR_VERSION
#define MODCONDUCTOR_VERSION "0.0.0"
#endif

namespace fs = std::filesystem;
using namespace modconductor;

namespace {

// The track for an explicit file argument, if the scan kept it.
std::optional<TrackId> find_track(const Session& session, const fs::path& arg) {
  std::error_code ec;
  const fs::path want = fs::absolute(arg, ec).lexically_normal();
  for (const Track& t : session.tracks()) {
    if (t.path == want) return t.id;
  }
  for (const Track& t : session.tracks()) {
    if (fs::equivalent(t.path, arg, ec)) return t.id;
  }
  return std::nullopt;
}

// A file name made safe for one terminal line: invalid UTF-8 and C0/C1
// controls become '?'; longer than max_cols keeps the tail.
std::string printable(const fs::path& path, std::size_t max_cols = std::string::npos) {
  const std::string s = sanitize_utf8(path.string());
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const auto u = static_cast<unsigned char>(s[i]);
    if (u < 0x20 || u == 0x7F) {
      out += '?';
    } else if (u == 0xC2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) <= 0x9F) {
      out += '?';
      ++i;
    } else {
      out += s[i];
    }
  }
  if (out.size() <= max_cols) return out;
  std::size_t start = out.size() - (max_cols > 2 ? max_cols - 2 : 0);
  while (start < out.size() && (static_cast<unsigned char>(out[start]) & 0xC0) == 0x80) ++start;
  return ".." + out.substr(start);
}

std::size_t stderr_columns() {
  winsize ws{};
  if (ioctl(STDERR_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
  return 80;
}

int export_error(const std::string& message) {
  // Messages can carry file names.
  std::fprintf(stderr, "modconductor: %s\n", printable(message).c_str());
  return 1;
}

// Signals that were ignored on entry (nohup, a background shell job). The
// export must keep ignoring them rather than be cancelled by them.
class IgnoredSignals {
 public:
  IgnoredSignals() {
    for (std::size_t i = 0; i < kSignals.size(); ++i) {
      struct sigaction current {};
      ignored_[i] = sigaction(kSignals[i], nullptr, &current) == 0 && current.sa_handler == SIG_IGN;
    }
  }
  // Call after installing handlers.
  void reapply() const {
    for (std::size_t i = 0; i < kSignals.size(); ++i) {
      if (ignored_[i]) std::signal(kSignals[i], SIG_IGN);
    }
  }

 private:
  static constexpr std::array<int, 4> kSignals{SIGINT, SIGHUP, SIGTERM, SIGQUIT};
  std::array<bool, kSignals.size()> ignored_{};
};

int run_export(const CliArgs& args) {
  const fs::path& input = args.inputs.front();
  const auto format = format_from_path(args.export_output);
  if (!format) {
    return export_error("unknown export format '" + args.export_output.string() +
                        "' (use .wav, .flac or .mp3)");
  }
  if (!format_available(*format)) return export_error(unavailable_reason(*format));
  std::error_code ec;
  if (!fs::is_regular_file(input, ec)) return export_error("cannot open " + input.string());

  ExportRequest request;
  request.input = input;
  request.output = args.export_output;
  request.format = *format;
  request.overwrite = args.overwrite ? OverwritePolicy::Overwrite : OverwritePolicy::KeepBoth;

  const IgnoredSignals ignored;
  ScopedSigintCancel sigint;
  QuitSignals signals;  // SIGHUP/SIGTERM/SIGQUIT also remove the partial file
  ignored.reapply();
  const bool tty = isatty(STDERR_FILENO) != 0;
  const std::size_t name_cols = stderr_columns() > 40 ? (stderr_columns() - 22) / 2 : 9;

  ExportQueue queue;
  const auto status = queue.enqueue(std::move(request));
  bool line_open = false;
  ExportState state;
  while (!is_terminal(state = status->state.load(std::memory_order_acquire))) {
    if (state == ExportState::Paused) break;  // write failure
    if (sigint.cancelled() || QuitSignals::pending() != 0) queue.cancel_all();
    if (tty) {
      std::fprintf(stderr, "\r\x1b[Kexporting %d%% · %s → %s",
                   static_cast<int>(status->progress() * 100.0),
                   printable(input.filename(), name_cols).c_str(),
                   printable(args.export_output.filename(), name_cols).c_str());
      std::fflush(stderr);
      line_open = true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  if (line_open) std::fputs("\r\x1b[K", stderr);

  switch (state) {
    case ExportState::Done:
      std::fprintf(stderr, "exported %s → %s\n", printable(input.filename()).c_str(),
                   printable(status->output).c_str());
      return 0;
    case ExportState::Cancelled:
      return export_error("export cancelled");
    default: {
      const std::string message = "export failed: " + status->error;
      queue.cancel_all();
      return export_error(message);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  // 1. Arguments.
  const CliArgs args = parse_cli_args(argc, argv);
  switch (args.action) {
    case CliAction::Help:
      std::fputs(cli_usage().c_str(), stdout);
      return 0;
    case CliAction::Version:
      std::printf("modconductor %s\n", MODCONDUCTOR_VERSION);
      return 0;
    case CliAction::Error:
      std::fprintf(stderr, "modconductor: %s\n%s", args.error.c_str(), cli_usage().c_str());
      return cli_exit_code(args);
    case CliAction::Export:
      return run_export(args);
    case CliAction::Run:
      break;
  }

  // 2. Scan under the SIGINT guard, with stderr progress. File names that are
  // not valid UTF-8 (e.g. Latin-1) are sanitised before they reach the terminal.
  ScanResult scan;
  {
    ScopedSigintCancel sigint;
    ScanProgressPrinter printer(stderr);
    ScanOptions opts;
    opts.recursive = args.recursive;
    opts.cancel = &sigint.flag();
    opts.progress = [&printer](std::size_t done, std::size_t total, const fs::path& path) {
      printer.update(done, total, fs::path(sanitize_utf8(path.string())));
    };
    scan = scan_library(std::span<const fs::path>(args.inputs), opts);
    printer.finish(scan);
  }

  // 3. Nothing to play.
  if (scan.tracks.empty()) {
    std::fprintf(stderr, "modconductor: no modules found\n");
    return 1;
  }

  // 4. Settings (volume, favourites). 5. Session.
  Settings settings = Settings::load();
  Session session(std::move(scan.tracks), settings.favorites());

  // First track: the first argument when it is a file the scan kept, else the
  // first track in playlist order.
  std::optional<TrackId> first;
  std::error_code ec;
  if (args.explicit_inputs && fs::is_regular_file(args.inputs.front(), ec)) {
    first = find_track(session, args.inputs.front());
  }
  if (!first) first = session.playlist().front();

  // 6. Player on the PortAudio output. sub_block_frames stays at its default
  // (128 frames, ~3 ms): the end-of-song check needs sub-blocks well under 50 ms.
  std::unique_ptr<Player> player;
  try {
    player = std::make_unique<Player>(open_portaudio_output());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "modconductor: cannot open audio output: %s\n", e.what());
    return 1;
  }
  player->set_volume(static_cast<float>(settings.volume()));

  // 7. + 8. Start the first track and run the Conductor. It saves the volume
  // and favourites through Settings when it quits.
  MprisServer mpris;
  if (args.mpris) mpris.start();
  const ui::AppResult result =
      ui::ConductorApp::run(*player, session, settings, *first, args.mpris ? &mpris : nullptr);
  mpris.stop();  // after the settings are saved

  // 9. Shut down: free the song on this thread, then stop the audio thread,
  // close the stream and terminate PortAudio.
  if (!result.settings_saved) std::fprintf(stderr, "modconductor: could not save settings\n");
  player->swap(nullptr);
  player.reset();

  if (!result.error.empty()) std::fprintf(stderr, "%s\n", result.error.c_str());
  if (const std::string e = mpris.error(); !e.empty()) std::fprintf(stderr, "modconductor: %s\n", e.c_str());
  return result.exit_code;
}
