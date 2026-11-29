#pragma once

// Pulse panel. 1.3 stub: draws the titled box only. Issue 5.2 fills it.
// No FTXUI and no libopenmpt here.

#include "ui/panel.hpp"

namespace modconductor::ui {

class PulsePanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Pulse; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
};

}  // namespace modconductor::ui
