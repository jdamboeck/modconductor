// Harmony panel: 1.3 stub (titled box). Issue 5.4 fills it.

#include "ui/panels/harmony.hpp"

namespace modconductor::ui {

void HarmonyPanel::draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const {
  drawPanelBox(g, r, "Harmony", false);
}

}  // namespace modconductor::ui
