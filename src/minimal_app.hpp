#pragma once

// TEMPORARY minimal player app (issue 0.8). Issue 1.3 deletes this file when
// ConductorApp lands.
//
// It is compiled into the modconductor executable only, never into
// modconductor_ui. It uses ftxui::ScreenInteractive with a Renderer of a few
// ftxui::text lines: a deliberate, documented exception to "src/ui draws only
// into CellGrid", allowed only because it lives outside src/ui and is removed
// by 1.3.
//
// Keys: Space pause/resume, n next track (wraps), q quit. Ctrl+C also quits
// and restores the terminal. When a song finishes, the next one starts (wraps).
//
// Threading: every Player and Session call happens on the main (UI) thread.
// LoadedSong::open runs on one worker (std::async); the frame tick polls its
// future and calls Player::swap on the main thread. The main thread drives
// the frame tick itself: its loop posts ftxui::Event::Custom about 15 times a
// second and calls Loop::RunOnce (no other thread posts to the screen). Each
// tick takes one Player::snapshot(), and the renderer draws only from that
// snapshot and Player::song() (SongInfo), never from libopenmpt.

#include <string>

#include "core/library.hpp"

namespace modconductor {

class Player;
class Session;

struct MinimalAppResult {
  int exit_code = 0;
  std::string error;  // printed by the caller after the terminal is restored
};

// Runs until q / Ctrl+C, or until every track in a full cycle failed to load.
// Returns with the in-flight load joined and the song still swapped in.
MinimalAppResult run_minimal_app(Player& player, Session& session, TrackId first);

}  // namespace modconductor
