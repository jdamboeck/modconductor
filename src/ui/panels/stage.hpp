#pragma once

// Stereo stage panel (plan 5.1): every channel as a bar on a left-right axis,
// x = live pan, height = live level; above 8 channels the labels name channel
// groups instead of single channels. Port of `pStage` in
// docs/design/reference/panels.js. No FTXUI and no libopenmpt here.

#include <array>
#include <bitset>
#include <span>

#include "core/song_info.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

namespace stage {

// One channel as the stage draws it.
struct Channel {
  float pan01 = 0.5f;  // 0 = left, 1 = right
  float level = 0;     // 0..1
  int ins = 0;         // current instrument, falling back to the song's channel instrument; 0 = none
};

// Plain-integer geometry shared by draw and the tests (panel box r).
struct Geometry {
  int sx0 = 0, sw = 0;   // stage origin and width: x+3, w-6
  int base = 0;          // bar baseline row
  int axis = 0;          // axis row, base + 1
  int maxH = 0;          // tallest bar, max(2, base-y-1)
  int first_label = 0;   // first label row, base + 2
  int label_rows = 0;    // label rows that fit above the bottom border, 0..3
  bool many = false;     // nch > 8
  int bar_w = 2;         // bar width in columns
  int centre = 0;        // column of the axis crossing
};

Geometry geometry(const Rect& r, int nch);

// Math.round semantics (halves go up).
int roundHalfUp(double v);

// x = sx0 + 1 + round(pan01 * (sw - 4)); pan01 is clamped to 0..1.
int panToX(float pan01, int sx0, int sw);

// round(level * maxH), level clamped to 0..1.
int barHeight(float level, int maxH);

// Label x: group labels (centred) are offset by len/2; the result is clamped to
// sx0 .. sx0+sw-len.
int labelX(int x, int len, bool centred, int sx0, int sw);

// Occupancy of the three label rows. Fixed size: no allocation while drawing.
class LabelRows {
 public:
  static constexpr int kRows = 3;
  static constexpr int kCols = 1024;  // columns relative to the box; wider boxes lose collision checks beyond it

  // First row < max_rows where cells x-1 .. x+len are all free (then marks x .. x+len-1 taken);
  // -1 when none is free. `x` is a column relative to the left edge of the box.
  int place(int x, int len, int max_rows);

 private:
  bool taken(int row, int col) const;
  std::array<std::bitset<kCols>, kRows> occ_{};
};

}  // namespace stage

// Draws the stage into `r`. `groups` is only used above 8 channels.
void drawStage(CellGrid& g, const Rect& r, std::span<const stage::Channel> channels,
               std::span<const Group> groups);

class StagePanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Stage; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  // The stage has no interactions; focus clicks are the dispatcher's.
  Action hitTest(const Rect&, const MouseEvent&, const FrameModel&) const override { return {}; }
};

}  // namespace modconductor::ui
