#pragma once

// ConductorApp: the modconductor terminal UI. FTXUI is used for terminal I/O
// only (ScreenInteractive, one GridNode); everything on screen is drawn by
// drawFrame into a CellGrid.
//
// Threading: every Player and Session call happens on the main (UI) thread.
// Songs load on one worker (std::async + LoadedSong::open); the frame tick
// polls the future and calls Player::swap on the main thread.
//
// The 50 ms frame tick (~20 fps) is driven from the main thread: its loop
// posts ftxui::Event::Custom when a tick is due and runs Loop::RunOnce, with a
// 10 ms poll. No other thread posts to the screen: ScreenInteractive::Post
// reads its task sender without a lock while Install()/ExitNow() replace or
// reset it (on q, Ctrl+C, SIGTERM, Ctrl+Z), so a separate ticker thread would
// race with them.

// MPRIS: the server thread never calls into the app. Each tick the app drains
// its command queue through applyMprisCommand and publishes the state made by
// MprisStateBuilder.

#include <cstdint>
#include <optional>
#include <string>

#include "core/library.hpp"
#include "core/snapshot.hpp"
#include "mpris/mpris_state.hpp"

namespace modconductor {

class MprisServer;
class Player;
class Session;
class Settings;

namespace ui {

class Commands;
struct FrameModel;

// The playback state MPRIS commands are decided against. applyMprisCommand
// updates it, so several commands in one tick see each other's effect.
struct MprisPlayer {
  bool has_song = false;
  bool paused = false;
  bool loop = false;
  std::uint64_t generation = 0;
  std::int64_t length_us = 0;  // <= 0 = unknown
};

// One MPRIS request, carried out through the same Commands the keys use.
// `session` supplies the next / previous track.
void applyMprisCommand(const MprisCommand& c, MprisPlayer& player, Session& session, Commands& cmd);

// Maps one frame's model to the MPRIS state. Keeps what it needs between
// frames to notice position jumps (seeks, order jumps, loop wraps).
class MprisStateBuilder {
 public:
  MprisState update(const FrameModel& m);

 private:
  std::uint64_t generation_ = 0;
  std::uint64_t seek_serial_ = 0;
  bool have_position_ = false;
  double position_s_ = 0;
  TimePoint at_{};
  std::optional<TimePoint> seek_heard_at_;  // a seek was heard, its Frame not yet
};

struct AppResult {
  int exit_code = 0;
  std::string error;  // printed by the caller after the terminal is restored
  bool settings_saved = true;
};

class ConductorApp {
 public:
  // Runs until q / Ctrl+C, or until every track in a full cycle failed to
  // load. Starts `first`. On exit it joins the in-flight load and saves the
  // volume and favourites through `settings`. The song stays swapped in.
  // `mpris` (may be null) gets the state and supplies commands; the caller
  // starts and stops it.
  static AppResult run(Player& player, Session& session, Settings& settings, TrackId first,
                       MprisServer* mpris = nullptr);
};

}  // namespace ui
}  // namespace modconductor
