// modconductor entry point: arguments -> library scan -> Settings -> Session
// -> Player -> the app. Until ConductorApp lands (1.3), the app is the
// temporary minimal player in minimal_app.cpp.
//
// Order matters: the scan runs before audio or the terminal is opened, so its
// stderr progress line is visible and "no modules found" never touches
// PortAudio.

#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/audio_output.hpp"
#include "core/cli_args.hpp"
#include "core/library.hpp"
#include "core/player.hpp"
#include "core/session.hpp"
#include "core/settings.hpp"
#include "minimal_app.hpp"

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

  // 7. + 8. Start the first track and run the minimal app.
  const MinimalAppResult result = run_minimal_app(*player, session, *first);

  // 9. Save settings and shut down: free the song on this thread, then stop
  // the audio thread, close the stream and terminate PortAudio.
  settings.set_volume(player->volume());
  settings.set_favorites(session.favourite_paths());
  if (!settings.save()) std::fprintf(stderr, "modconductor: could not save settings\n");
  player->swap(nullptr);
  player.reset();

  if (!result.error.empty()) std::fprintf(stderr, "%s\n", result.error.c_str());
  return result.exit_code;
}
