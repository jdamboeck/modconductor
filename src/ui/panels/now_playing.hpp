#pragma once

// Now-playing card at the bottom of the playlist (never removed). Contract
// fixed by 1.3; issue 2.2 fills drawNowPlaying (meters for up to 6 channels,
// the 2-line channel strip for more). No FTXUI and no libopenmpt here.

#include "ui/cell_grid.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"

namespace modconductor::ui {

// Meter rows under the card: boxH >= 32 ? (nch > 6 ? 3 : nch) : 0.
int nowPlayingMeterRows(int boxH, int nch);
// Card height: 8 + nowPlayingMeterRows(boxH, nch).
int nowPlayingCardHeight(int boxH, int nch);
// Draws the card into `card` = {x, y, w, 6 + meterRows}; its first row is the divider.
void drawNowPlaying(CellGrid& g, const Rect& card, const FrameModel& m);

}  // namespace modconductor::ui
