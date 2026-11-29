// Pulse panel: 1.3 stub (titled box). Issue 5.2 fills it.

#include "ui/panels/pulse.hpp"

namespace modconductor::ui {

void PulsePanel::draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const {
  drawPanelBox(g, r, "Pulse", false);
}

}  // namespace modconductor::ui
