#pragma once

// Pulse panel (plan 5.2): bar/beat/row line, four beat blocks, a tick bar for
// the current speed and one activity cell per drum instrument. Port of `pPulse`
// in docs/design/reference/panels.js. No FTXUI and no libopenmpt here.

#include <string>

#include "ui/panel.hpp"

namespace modconductor::ui {

namespace pulse {

inline constexpr int kRowsPerBeat = 4;
inline constexpr int kBeatsPerBar = 4;
inline constexpr int kRowsPerBar = kRowsPerBeat * kBeatsPerBar;  // 16
inline constexpr int kDrumStride = 8;  // columns between drum cells
inline constexpr int kDrumWidth = 5;   // "05 ··"

// Beat 0..3 within the bar.
int beatOf(int row);

// "bar 1/4  beat 3/4  row 0B". The bar count is ceil(pattern_rows / 16), at least 1
// (4 for 64-row patterns); pattern_rows <= 0 means 64.
std::string rowText(int row, int pattern_rows);

// Beat block width for a box of width w: max(3, (w-4)/4 - 1).
int blockWidth(int w);

// One cell per tick of `speed`, at most `max_cells`: filled for k <= tick, else shaded.
// Speed <= 0 gives an empty string.
std::string tickBar(int speed, int tick, int max_cells);

// Right label "<bpm> bpm · spd <speed>" (bpm rounded to the nearest integer).
std::string rightLabel(double tempo, int speed);

// Whether the box shows the right label at all (w > 34).
bool showRightLabel(int w);

// The drum row sits at y+10 and needs the box to be at least 12 rows high.
bool hasDrumRow(int h);

// Drums whose 5-cell label fits inside the box (at most `count`).
int drumsThatFit(int w, int count);

}  // namespace pulse

class PulsePanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Pulse; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  Action hitTest(const Rect&, const MouseEvent&, const FrameModel&) const override { return {}; }
};

}  // namespace modconductor::ui
