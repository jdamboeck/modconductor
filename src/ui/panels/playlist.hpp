#pragma once

// Playlist panel (left column, full height, never removed). 1.3 stub: the
// titled box, focus border and key hints. Issue 2.1 fills it (tabs, format
// groups, entries, scrollbar, fav/delete/undo, mouse, double-click play) and
// calls drawNowPlaying (2.2). No FTXUI and no libopenmpt here.

#include "ui/panel.hpp"

namespace modconductor::ui {

class PlaylistPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Playlist; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  void hints(const FrameModel& m, std::vector<KeyHint>& out) const override;
};

}  // namespace modconductor::ui
