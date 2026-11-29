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

#include <string>

#include "core/library.hpp"

namespace modconductor {

class Player;
class Session;
class Settings;

namespace ui {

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
  static AppResult run(Player& player, Session& session, Settings& settings, TrackId first);
};

}  // namespace ui
}  // namespace modconductor
