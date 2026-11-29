#pragma once

// Stereo stage panel. 1.3 stub: draws the titled box only. Issue 5.1 fills it.
// No FTXUI and no libopenmpt here.

#include "ui/panel.hpp"

namespace modconductor::ui {

class StagePanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Stage; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
};

}  // namespace modconductor::ui
