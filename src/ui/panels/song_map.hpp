#pragma once

// Song map panel. 1.3 stub: the titled box, focus border and key hints.
// Issue 3.1 fills it (channels / groups / summary, `g`, playhead, order jump,
// row selection, mute/solo with markers). No FTXUI and no libopenmpt here.

#include "ui/panel.hpp"

namespace modconductor::ui {

class SongMapPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::SongMap; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  void hints(const FrameModel& m, std::vector<KeyHint>& out) const override;
};

}  // namespace modconductor::ui
