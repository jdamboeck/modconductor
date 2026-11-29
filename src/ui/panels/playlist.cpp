// Playlist panel: 1.3 stub (titled box, focus border, hints). Issue 2.1 fills it.

#include "ui/panels/playlist.hpp"

namespace modconductor::ui {

void PlaylistPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  drawPanelBox(g, r, "Playlist", m.ui.focus == Focus::Playlist);
}

void PlaylistPanel::hints(const FrameModel& /*m*/, std::vector<KeyHint>& out) const {
  out.push_back({"↑/↓", "track"});
  out.push_back({"←/→", "group"});
  out.push_back({"enter", "play"});
  out.push_back({"f", "fav"});
  out.push_back({"d", "delete"});
  out.push_back({"u", "undo"});
}

}  // namespace modconductor::ui
