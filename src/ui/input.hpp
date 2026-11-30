#pragma once

// Input dispatch for the Conductor: global keys, focus, search-mode routing,
// mouse hits, double-click detection, drag capture and hover. The dispatcher
// itself is FTXUI-free and takes the time as a parameter, so input_tests drive
// it directly; only the ftxui::Event translation (input.cpp) touches FTXUI.

#include <chrono>

#include "core/player.hpp"
#include "ui/events.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/panel.hpp"

namespace ftxui {
struct Event;
}

namespace modconductor::ui {

inline constexpr float kVolumeStep = 0.05f;
inline constexpr double kSeekStepS = 5.0;
inline constexpr auto kDoubleClick = std::chrono::milliseconds(350);

// FTXUI event -> our events (input.cpp). Mouse: false when `e` is not a mouse
// event. Mouse coordinates are FTXUI's, 0-based screen cells.
KeyEvent translateKey(const ftxui::Event& e);
bool translateMouse(const ftxui::Event& e, MouseEvent& out);

// Focus is forced to the playlist when the layout has no song map box.
void enforceFocus(UiState& ui, const Layout& L);

// Sets the focus; the song map's order cursor goes back to "follow playback"
// whenever the map gains or loses focus.
void setFocus(UiState& ui, Focus f);

// Call once per frame with the snapshot's song generation: a new song resets
// the song map's order cursor and the Instruments mode override and scroll. `seen` is the caller's last generation.
void resetCursorOnNewSong(UiState& ui, std::uint64_t generation, std::uint64_t& seen);

struct InputContext {
  const FrameModel& m;   // the model of the frame on screen
  const FrameLayout& L;  // its layout and hit list
  UiState& ui;
  Commands& cmd;
  Panels& panels;
};

class InputDispatcher {
 public:
  // Both return true when the frame must be redrawn.
  bool key(const KeyEvent& e, InputContext& c);
  bool mouse(MouseEvent e, TimePoint now, InputContext& c);

 private:
  bool globalKey(const KeyEvent& e, InputContext& c);
  bool searchKey(const KeyEvent& e, InputContext& c);
  bool panelKey(PanelId id, const KeyEvent& e, InputContext& c);
  void cycleFocus(InputContext& c);
  void clearSearch(InputContext& c);
  void perform(const Action& a, PanelId owner, const Rect& r, const MouseEvent& e, InputContext& c);
  void seekTo(double target_s, InputContext& c);
  const Hit* hitAt(const FrameLayout& L, int x, int y) const;
  HitId hoverAt(const MouseEvent& e, InputContext& c) const;

  bool have_press_ = false;
  TimePoint last_press_{};
  int last_x_ = 0, last_y_ = 0;
  double drag_base_s_ = 0;  // expected song position at drag_base_t_ (last seek of a drag)
  TimePoint drag_base_t_{};
};

}  // namespace modconductor::ui
