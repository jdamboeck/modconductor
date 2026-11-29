// Event log panel: 1.3 stub (titled box). Issue 5.3 fills it.

#include "ui/panels/log.hpp"

namespace modconductor::ui {

void LogPanel::draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const {
  drawPanelBox(g, r, "Event log", false);
}

}  // namespace modconductor::ui
