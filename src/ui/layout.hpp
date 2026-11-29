#pragma once

// Responsive layout of the Conductor dashboard: a verbatim port of
// computeLayout in docs/design/reference/layoutcore.js. Pure arithmetic: no
// FTXUI, no CellGrid, no libopenmpt.
//
// The layout depends only on cols x rows x map rows. At tiny terminals the
// port returns the last tier (playlist only) with playlist.h = rows - 3, which
// can be <= 0; callers must cope with empty rects.

#include <array>
#include <optional>
#include <vector>

namespace modconductor::ui {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;

  int right() const { return x + w; }   // one past the last column
  int bottom() const { return y + h; }  // one past the last row
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  bool operator==(const Rect&) const = default;
};

enum class BoxId { Map = 0, Inst, Stage, Harm, Pulse, Log };
inline constexpr int kBoxCount = 6;

struct Tier {
  const char* id;    // "T0".."T6"
  const char* name;  // "full", "no event log", ... "playlist + now playing"
  std::vector<BoxId> set;
};

struct Layout {
  const Tier* tier = nullptr;
  int cols = 0, rows = 0;
  Rect playlist;
  std::array<std::optional<Rect>, kBoxCount> boxes;

  const std::optional<Rect>& box(BoxId id) const { return boxes[static_cast<int>(id)]; }
};

// The seven tiers in the order they are tried (T0 first).
const std::vector<Tier>& tiers();

// (nch <= 8 || expanded) ? nch : ngroups
int mapRows(int nch, int ngroups, bool expanded);

Layout computeLayout(int cols, int rows, int mapRows);

}  // namespace modconductor::ui
