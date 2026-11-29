// drawFrame and the panel registry. See frame.hpp.

#include "ui/frame.hpp"

#include "ui/panels/chrome.hpp"
#include "ui/panels/harmony.hpp"
#include "ui/panels/instruments.hpp"
#include "ui/panels/log.hpp"
#include "ui/panels/playlist.hpp"
#include "ui/panels/pulse.hpp"
#include "ui/panels/song_map.hpp"
#include "ui/panels/stage.hpp"

namespace modconductor::ui {

Panels::Panels() {
  p_[static_cast<int>(PanelId::Playlist)] = std::make_unique<PlaylistPanel>();
  p_[static_cast<int>(PanelId::SongMap)] = std::make_unique<SongMapPanel>();
  p_[static_cast<int>(PanelId::Instruments)] = std::make_unique<InstrumentsPanel>();
  p_[static_cast<int>(PanelId::Stage)] = std::make_unique<StagePanel>();
  p_[static_cast<int>(PanelId::Harmony)] = std::make_unique<HarmonyPanel>();
  p_[static_cast<int>(PanelId::Pulse)] = std::make_unique<PulsePanel>();
  p_[static_cast<int>(PanelId::Log)] = std::make_unique<LogPanel>();
}

const Panels& defaultPanels() {
  static const Panels panels;
  return panels;
}

PanelId panelFor(BoxId b) {
  switch (b) {
    case BoxId::Map: return PanelId::SongMap;
    case BoxId::Inst: return PanelId::Instruments;
    case BoxId::Stage: return PanelId::Stage;
    case BoxId::Harm: return PanelId::Harmony;
    case BoxId::Pulse: return PanelId::Pulse;
    case BoxId::Log: return PanelId::Log;
  }
  return PanelId::None;
}

std::optional<Rect> rectFor(const Layout& L, PanelId id) {
  if (id == PanelId::Playlist) return L.playlist;
  for (int b = 0; b < kBoxCount; ++b) {
    if (panelFor(static_cast<BoxId>(b)) == id) return L.boxes[b];
  }
  return std::nullopt;
}

PanelId focusedPanel(const FrameModel& m) {
  return m.ui.focus == Focus::SongMap && m.layout.box(BoxId::Map) ? PanelId::SongMap : PanelId::Playlist;
}

void drawFrame(CellGrid& g, const FrameModel& m, FrameLayout& out, const Panels& panels) {
  g.clear();
  out.layout = m.layout;
  out.hits.clear();
  out.hints.clear();
  out.transport = {};

  // Chrome regions first: they win over the panel rects.
  drawHeader(g, m, out.hits);
  out.transport = drawTransport(g, m, out.hits);

  auto panel = [&](PanelId id, const Rect& r) {
    if (r.w <= 0 || r.h <= 0) return;
    panels.get(id).draw(g, r, m);
    out.hits.push_back(Hit{r, id, Action{}});
  };
  panel(PanelId::Playlist, m.layout.playlist);
  for (int b = 0; b < kBoxCount; ++b) {
    if (const auto& r = m.layout.boxes[b]) panel(panelFor(static_cast<BoxId>(b)), *r);
  }

  collectHints(m, panels.get(focusedPanel(m)), out.hints);
  drawHints(g, m, out.hints);
}

FrameLayout drawFrame(CellGrid& g, const FrameModel& m) {
  FrameLayout out;
  drawFrame(g, m, out);
  return out;
}

}  // namespace modconductor::ui
