// Now-playing card. The size helpers are final; drawNowPlaying is a 1.3 stub
// that issue 2.2 fills.

#include "ui/panels/now_playing.hpp"

namespace modconductor::ui {

int nowPlayingMeterRows(int boxH, int nch) { return boxH >= 32 ? (nch > 6 ? 3 : nch) : 0; }

int nowPlayingCardHeight(int boxH, int nch) { return 8 + nowPlayingMeterRows(boxH, nch); }

void drawNowPlaying(CellGrid& /*g*/, const Rect& /*card*/, const FrameModel& /*m*/) {}

}  // namespace modconductor::ui
