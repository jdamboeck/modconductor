// Song map panel: 1.3 stub (titled box, focus border, hints). Issue 3.1 fills it.

#include "ui/panels/song_map.hpp"

namespace modconductor::ui {

void SongMapPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  drawPanelBox(g, r, "Song map", m.ui.focus == Focus::SongMap);
}

void SongMapPanel::hints(const FrameModel& m, std::vector<KeyHint>& out) const {
  out.push_back({"↑/↓", "row"});
  out.push_back({"←/→", "order"});
  out.push_back({"enter", "jump"});
  out.push_back({"m", "mute"});
  out.push_back({"s", "solo"});
  if (m.song && m.song->nch > 8) out.push_back({"g", m.ui.map_expand ? "group" : "expand"});
}

}  // namespace modconductor::ui
