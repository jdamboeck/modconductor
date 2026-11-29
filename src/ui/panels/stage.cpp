// Stereo stage panel: 1.3 stub (titled box). Issue 5.1 fills it.

#include "ui/panels/stage.hpp"

namespace modconductor::ui {

void StagePanel::draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const {
  drawPanelBox(g, r, "Stereo stage", false);
}

}  // namespace modconductor::ui
