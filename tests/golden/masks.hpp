#pragma once

// Golden harness (1.5): regions, their status and the mask table.
//
// This is the single source for what the golden comparison checks. The table
// in masks.cpp is what docs/design/DEVIATIONS.md (6.1) documents and what
// issue 6.2 edits. See README.md.

#include <string>
#include <string_view>
#include <vector>

#include "ui/layout.hpp"

namespace modconductor::golden {

enum class Region {
  Chrome,
  Playlist,
  NowPlaying,
  SongMap,
  Instruments,
  Stage,
  Harmony,
  Pulse,
  Log,
};
inline constexpr int kRegionCount = 9;

const char* regionName(Region r);  // "chrome", "playlist", "now_playing", "song_map", ...

// stub: only the frame is compared, the interior is reported "skipped".
// ready: every unmasked cell is compared.
enum class Status { Stub, Ready };

const char* statusName(Status s);
Status regionStatus(Region r);  // the status table of masks.cpp

// One masked rectangle. x/y/w/h are relative to the region's bounds:
// negative x or y counts from the right or bottom edge, w or h = 0 means "up
// to the edge", a negative w or h stops that many cells before the edge. variant is "4ch",
// "18ch" or "*"; size is "WxH" or "*".
struct Mask {
  const char* id;
  Region region;
  const char* variant;
  const char* size;
  int x, y, w, h;
  const char* reason;
  // true: the resolved rectangle is clamped to the box interior (never covers the border).
  bool clamp_interior = false;
};

const std::vector<Mask>& masks();

bool maskApplies(const Mask& m, Region region, std::string_view variant, int cols, int rows);

// The absolute rectangle of mask m inside `bounds` (may be empty).
ui::Rect resolveMask(const Mask& m, const ui::Rect& bounds);

// The cells of one region at one size.
struct RegionCells {
  Region region = Region::Chrome;
  bool present = false;         // false: the layout has no such box at this size
  ui::Rect bounds;              // what masks are relative to
  std::vector<ui::Rect> parts;  // the region's cells are the union of these
  bool contains(int x, int y) const;
};

// Chrome: rows 0, H-2 and H-1. Playlist: the playlist rect minus the card rows
// (the card rect {pl.x, pl.y+3+vis, pl.w, 6+meterRows}). NowPlaying: the card
// rect. The other regions: their box rect. `nch` is the song's channel count.
std::vector<RegionCells> regionCells(const ui::Layout& layout, int nch);

// The cells that belong to the region's frame (box border; for now_playing
// the card's left and right columns): the only ones a stub region compares.
bool onFrame(const RegionCells& rc, int x, int y);

// The now_playing card rect for a playlist rect.
ui::Rect nowPlayingCard(const ui::Rect& playlist, int nch);

// One snapshot size and its tier id.
struct GoldenSize {
  int cols, rows;
  const char* tier;  // "T6" ... "T0"
};
const std::vector<GoldenSize>& goldenSizes();  // 44x18 T6 ... 180x54 T0
std::string sizeName(int cols, int rows);       // "44x18"
std::string snapshotName(const GoldenSize& s);  // "44x18_T6"

}  // namespace modconductor::golden
