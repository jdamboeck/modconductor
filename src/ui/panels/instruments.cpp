// Instruments panel: 1.3 stub (titled box). Issue 4.1 fills it.

#include "ui/panels/instruments.hpp"

namespace modconductor::ui {

void InstrumentsPanel::draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const {
  drawPanelBox(g, r, "Instruments", false);
}

}  // namespace modconductor::ui
