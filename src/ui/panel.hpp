#pragma once

// The panel interface. Every Conductor panel lives in its own file under
// src/ui/panels/ and implements Panel. Panels draw only into CellGrid, read
// only the FrameModel, and change state only through UiState and Commands.
// No FTXUI and no libopenmpt here.

#include <string_view>
#include <vector>

#include "core/library.hpp"
#include "core/session.hpp"
#include "ui/cell_grid.hpp"
#include "ui/events.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"

namespace modconductor::ui {

// What a hit test (or a chrome region) asks for. Generic kinds are handled by
// the dispatcher; Kind::Panel is routed back to owner->apply(), and each panel
// defines its own `code` values in its own file.
struct Action {
  enum class Kind {
    None,
    TogglePause,
    SeekOrder,     // a = order
    SeekFraction,  // a / b of the song (b > 0)
    Focus,         // a = static_cast<int>(ui::Focus)
    Panel,         // owner-defined code, a, b
  };
  Kind kind = Kind::None;
  PanelId owner = PanelId::None;
  int code = 0, a = 0, b = 0;
  bool capture = false;  // route the following Drag/Release events to owner

  bool none() const { return kind == Kind::None; }
};

// One key-hint pair. Both views must point at static storage.
struct KeyHint {
  std::string_view key;
  std::string_view action;
};

// Everything a key or click may change outside UiState. Implemented over
// Player + Session by ConductorApp; tests use a recording mock.
class Commands {
 public:
  virtual ~Commands() = default;
  virtual void togglePause() = 0;
  virtual void seekOrder(int order) = 0;
  virtual void seekSeconds(double delta_s) = 0;
  virtual void setVolume(float v) = 0;  // 0..1
  virtual void toggleLoop() = 0;
  virtual void play(TrackId id) = 0;
  virtual void toggleFav(TrackId id) = 0;
  virtual void remove(TrackId id) = 0;
  virtual void undo() = 0;
  virtual void setMute(int ch, bool on) = 0;
  virtual void solo(const std::vector<int>& chs) = 0;  // empty clears
  // Empty query: session.set_filter(nullptr); else make_filter(query, tracks).
  virtual void setFilter(std::string_view query) = 0;
  virtual void setTab(PlaylistTab tab) = 0;
  virtual void quit() = 0;
};

class Panel {
 public:
  virtual ~Panel() = default;
  virtual PanelId id() const = 0;

  // Draws into `r`. Empty or non-positive rects draw nothing.
  virtual void draw(CellGrid& g, const Rect& r, const FrameModel& m) const = 0;

  // Press / Release / Move / Drag / Wheel inside `r` (or, while this panel
  // holds a capture, anywhere). Move results only feed ui.hover.
  virtual Action hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const {
    (void)r, (void)e, (void)m;
    return {};
  }

  // Keys the dispatcher forwards to the focused panel. Returns true if used.
  virtual bool onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
    (void)e, (void)r, (void)m, (void)ui, (void)cmd;
    return false;
  }

  // Applies an Action::Kind::Panel action this panel returned.
  virtual void apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
    (void)a, (void)r, (void)m, (void)ui, (void)cmd;
  }

  // Key hints shown while this panel has focus.
  virtual void hints(const FrameModel& m, std::vector<KeyHint>& out) const {
    (void)m, (void)out;
  }
};

// True when `r` can hold a box at all.
inline bool drawable(const Rect& r) { return r.w >= 2 && r.h >= 2; }

// The titled box every panel draws, its border in acc when focused.
inline void drawPanelBox(CellGrid& g, const Rect& r, std::string_view title, bool focused) {
  if (!drawable(r)) return;
  g.box(r.x, r.y, r.w, r.h, title, focused ? pal::acc : pal::line, pal::acc);
}

}  // namespace modconductor::ui
