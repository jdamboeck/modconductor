#pragma once

// Golden harness (1.5): the frozen state the snapshots were taken in, built
// from the song bytes without a Player, a terminal or an audio device.
//
// Frozen state: order index 6 (ord 07/16), pattern 00, row 0x0B, speed 10,
// 125 bpm, playing; the playlist of PLAYLIST_SEED with entry 1 playing and
// selected. libopenmpt is used only to build SongInfo.

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/library.hpp"
#include "core/session.hpp"
#include "core/song_info.hpp"
#include "core/xmp_art.hpp"
#include "golden/compare.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/live_tracker.hpp"

namespace modconductor::golden {

// The 4ch snapshots keep channels 1, 4, 5 and 17 (CHANNEL_PICK in engine.js), 0-based.
inline const std::vector<int> kChannelPick = {0, 3, 4, 16};

struct Fixture {
  std::string variant;  // "4ch" or "18ch"
  std::shared_ptr<const SongInfo> info;
  std::shared_ptr<const InstrumentArt> art;
  std::unique_ptr<Session> session;  // owned here; the model points into it
  std::unique_ptr<ui::LiveTracker> live;  // the timeline replayed up to the frozen row; model.live points here
  ui::FrameModel model;              // everything but the layout

  Fixture() = default;
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  Fixture(Fixture&&) = default;
  Fixture& operator=(Fixture&&) = default;
};

// Reads the song file; throws std::runtime_error on failure. (The path is not
// echoed: it is local to the machine.)
std::vector<std::byte> readSongBytes(const std::string& path);

// The 18 seed tracks (PLAYLIST_SEED), favourites at seed entries 1, 4 and 12.
std::vector<Track> seedTracks();
std::vector<std::filesystem::path> seedFavourites();
// A Session over the seed tracks: tab all, entry 1 playing and selected.
std::unique_ptr<Session> seedSession();

// Builds the fixture: variant "18ch" (all channels) or "4ch" (channel pick).
Fixture makeFixture(const std::vector<std::byte>& song, const std::string& variant);

// The Snapshot of the frozen state, from the timeline of `info`.
Snapshot frozenSnapshot(const SongInfo& info);

// What the 7 snapshots show for a variant: nch = 4 or 18.
int variantChannels(const std::string& variant);

// The seam: one frame through drawFrame, at cols x rows. `layout_out`, if
// given, receives the frame's hit list and transport geometry.
ui::CellGrid renderGolden(const Fixture& fx, int cols, int rows, ui::FrameLayout* layout_out = nullptr);

// The transport row (L1) the frame must show.
TransportExpect transportExpect(const Fixture& fx, const ui::FrameLayout& drawn);

// Everything compareCase needs for this fixture and size.
CaseSpec caseSpec(const Fixture& fx, int cols, int rows, const TransportExpect* transport);

}  // namespace modconductor::golden
