#pragma once

// Instruments panel. 1.3 stub: draws the titled box only. Issue 4.1 fills it.
// No FTXUI and no libopenmpt here.

#include "ui/panel.hpp"

namespace modconductor::ui {

class InstrumentsPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Instruments; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
};

}  // namespace modconductor::ui
