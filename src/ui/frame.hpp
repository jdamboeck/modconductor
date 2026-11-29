#pragma once

// drawFrame: one complete Conductor frame (chrome + every panel in the
// layout) from a FrameModel, plus the hit list the input dispatcher uses.
// A pure function: no FTXUI, no libopenmpt. ConductorApp and the golden
// harness (1.5) both call it.

#include <array>
#include <memory>
#include <vector>

#include "ui/cell_grid.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// One mouse region. Chrome regions carry their Action; for a panel rect the
// action is None and the dispatcher asks owner->hitTest().
struct Hit {
  Rect r;
  PanelId owner = PanelId::None;
  Action action;
};

// Seek-bar geometry of the transport row (valid() == false when not drawn).
struct TransportGeom {
  int y = -1, x0 = 7, bw = 0;
  double total_s = 0;
  bool valid() const { return y >= 0 && bw > 0 && total_s > 0; }
};

struct FrameLayout {
  Layout layout;
  std::vector<Hit> hits;        // chrome regions first, then the panel rects
  std::vector<KeyHint> hints;   // the hint pairs offered this frame
  TransportGeom transport;
};

// The panel instances, one per PanelId (Playlist..Log).
class Panels {
 public:
  Panels();
  Panel& get(PanelId id) { return *p_[static_cast<int>(id)]; }
  const Panel& get(PanelId id) const { return *p_[static_cast<int>(id)]; }
  // Replaces one panel (tests use recording panels).
  void set(PanelId id, std::unique_ptr<Panel> p) { p_[static_cast<int>(id)] = std::move(p); }

 private:
  std::array<std::unique_ptr<Panel>, kPanelCount> p_;
};

// Shared stateless instances, used when no Panels is passed.
const Panels& defaultPanels();

PanelId panelFor(BoxId b);
// The rect a panel occupies in the layout, if any (not drawable ones included).
std::optional<Rect> rectFor(const Layout& L, PanelId id);
// The panel whose keys and hints are active: the song map only while it has
// focus and a box.
PanelId focusedPanel(const FrameModel& m);

// Draws into g (cleared first; size = g's size), using m.layout as is.
// `out` is cleared and refilled; its vectors keep their capacity.
void drawFrame(CellGrid& g, const FrameModel& m, FrameLayout& out, const Panels& panels = defaultPanels());
FrameLayout drawFrame(CellGrid& g, const FrameModel& m);

}  // namespace modconductor::ui
