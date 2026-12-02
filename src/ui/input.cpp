// Input translation (FTXUI -> KeyEvent/MouseEvent) and the Conductor input
// dispatcher. See input.hpp.

#include "ui/input.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include <ftxui/component/event.hpp>
#include <ftxui/component/mouse.hpp>

#include "ui/cell_grid.hpp"
#include "ui/panels/chrome.hpp"

namespace modconductor::ui {

using K = KeyEvent::Key;

// --- decoding ------------------------------------------------------------------

KeyEvent decodeKey(std::string_view s) {
  if (s.empty()) return {};
  struct Seq {
    std::string_view in;
    K key;
  };
  static constexpr Seq kSeqs[] = {
      {"\x1b[A", K::Up},          {"\x1bOA", K::Up},          {"\x1b[B", K::Down},
      {"\x1bOB", K::Down},        {"\x1b[C", K::Right},       {"\x1bOC", K::Right},
      {"\x1b[D", K::Left},        {"\x1bOD", K::Left},        {"\x1b[1;2A", K::ShiftUp},
      {"\x1b[1;2B", K::ShiftDown}, {"\x1b[1;2C", K::ShiftRight}, {"\x1b[1;2D", K::ShiftLeft},
      {"\x1b[H", K::Home},        {"\x1bOH", K::Home},        {"\x1b[1~", K::Home},
      {"\x1b[7~", K::Home},       {"\x1b[F", K::End},         {"\x1bOF", K::End},
      {"\x1b[4~", K::End},        {"\x1b[8~", K::End},        {"\x1b[3~", K::Delete},
      {"\x1b[5~", K::PageUp},     {"\x1b[6~", K::PageDown},   {"\x1b[Z", K::ShiftTab},
      {"\x1b", K::Escape},        {"\t", K::Tab},             {"\r", K::Enter},
      {"\n", K::Enter},           {"\x7f", K::Backspace},     {"\x08", K::Backspace},
      {"\x15", K::CtrlU},         {"\x03", K::CtrlC},
  };
  for (const Seq& q : kSeqs) {
    if (s == q.in) return KeyEvent::of(q.key);
  }
  // One printable code point.
  std::size_t i = 0;
  const char32_t cp = decodeUtf8(s, i);
  if (i == s.size() && cp >= 0x20 && cp != 0x7F && cp != 0xFFFD && !(cp >= 0x80 && cp < 0xA0)) {
    return KeyEvent::character(cp);
  }
  return {};
}

KeyEvent translateKey(const ftxui::Event& e) {
  if (e.is_mouse()) return {};
  return decodeKey(e.input());
}

bool translateMouse(const ftxui::Event& ev, MouseEvent& out) {
  if (!ev.is_mouse()) return false;
  ftxui::Event e = ev;
  const ftxui::Mouse& mo = e.mouse();
  out = MouseEvent{};
  out.x = mo.x;
  out.y = mo.y;
  switch (mo.button) {
    case ftxui::Mouse::Left: out.button = MouseEvent::Button::Left; break;
    case ftxui::Mouse::Middle: out.button = MouseEvent::Button::Middle; break;
    case ftxui::Mouse::Right: out.button = MouseEvent::Button::Right; break;
    default: out.button = MouseEvent::Button::None; break;
  }
  if (mo.button == ftxui::Mouse::WheelUp || mo.button == ftxui::Mouse::WheelDown) {
    if (mo.motion != ftxui::Mouse::Pressed) return false;
    out.kind = mo.button == ftxui::Mouse::WheelUp ? MouseEvent::Kind::WheelUp : MouseEvent::Kind::WheelDown;
    out.button = MouseEvent::Button::None;
    return true;
  }
  if (mo.button == ftxui::Mouse::WheelLeft || mo.button == ftxui::Mouse::WheelRight) return false;
  switch (mo.motion) {
    case ftxui::Mouse::Pressed: out.kind = MouseEvent::Kind::Press; break;
    case ftxui::Mouse::Released: out.kind = MouseEvent::Kind::Release; break;
    case ftxui::Mouse::Moved:
      out.kind = out.button == MouseEvent::Button::None ? MouseEvent::Kind::Move : MouseEvent::Kind::Drag;
      break;
  }
  return true;
}

// --- dispatch ------------------------------------------------------------------

void setFocus(UiState& ui, Focus f) {
  if (ui.focus != f && (ui.focus == Focus::SongMap || f == Focus::SongMap)) ui.map_cursor = -1;
  ui.focus = f;
}

void resetCursorOnNewSong(UiState& ui, std::uint64_t generation, std::uint64_t& seen) {
  if (generation == seen) return;
  seen = generation;
  ui.map_cursor = -1;
  ui.inst_mode = 0;
  ui.inst_scroll = 0;
}

void enforceFocus(UiState& ui, const Layout& L) {
  if (!L.box(BoxId::Map)) setFocus(ui, Focus::Playlist);
}

namespace {
// Panels set ui.focus directly (a wheel over the map focuses it and seeds the
// cursor). Whatever an event does, losing the map's focus drops the cursor.
struct FocusGuard {
  UiState& ui;
  Focus before;
  explicit FocusGuard(UiState& u) : ui(u), before(u.focus) {}
  ~FocusGuard() {
    if (before == Focus::SongMap && ui.focus != Focus::SongMap) ui.map_cursor = -1;
  }
};
}  // namespace

void InputDispatcher::cycleFocus(InputContext& c) {
  if (!c.L.layout.box(BoxId::Map)) {
    setFocus(c.ui, Focus::Playlist);
    return;
  }
  setFocus(c.ui, c.ui.focus == Focus::Playlist ? Focus::SongMap : Focus::Playlist);
}

void InputDispatcher::clearSearch(InputContext& c) {
  c.ui.search.clear();
  c.ui.search_query.clear();
  c.cmd.setFilter("");
}

bool InputDispatcher::panelKey(PanelId id, const KeyEvent& e, InputContext& c) {
  const auto r = rectFor(c.L.layout, id);
  if (!r) return false;
  return c.panels.get(id).onKey(e, *r, c.m, c.ui, c.cmd);
}

// Keys that stay global in every mode (search editing included).
bool InputDispatcher::globalKey(const KeyEvent& e, InputContext& c) {
  auto volume = [&](float d) { c.cmd.setVolume(std::clamp(c.m.volume + d, 0.0f, 1.0f)); };
  switch (e.key) {
    case K::CtrlC: c.cmd.quit(); return true;
    case K::ShiftUp: volume(kVolumeStep); return true;
    case K::ShiftDown: volume(-kVolumeStep); return true;
    case K::ShiftLeft: c.cmd.seekSeconds(-kSeekStepS); return true;
    case K::ShiftRight: c.cmd.seekSeconds(kSeekStepS); return true;
    default: return false;
  }
}

bool InputDispatcher::searchKey(const KeyEvent& e, InputContext& c) {
  switch (e.key) {
    case K::Up:
    case K::Down: panelKey(PanelId::Playlist, e, c); return true;
    case K::Enter: c.ui.search_editing = false; return true;
    case K::Tab:
    case K::ShiftTab:
      c.ui.search_editing = false;
      cycleFocus(c);
      return true;
    case K::Escape:
      clearSearch(c);
      c.ui.search_editing = false;
      return true;
    case K::Char:
    case K::Left:
    case K::Right:
    case K::Home:
    case K::End:
    case K::Backspace:
    case K::Delete:
    case K::CtrlU: {
      if (!c.ui.search.handle(e)) return true;  // swallowed: never a shortcut while typing
      if (c.ui.search.text() != c.ui.search_query) {
        c.ui.search_query = c.ui.search.text();
        c.cmd.setFilter(c.ui.search_query);
      }
      return true;
    }
    default: return false;
  }
}

bool InputDispatcher::key(const KeyEvent& e, InputContext& c) {
  FocusGuard guard(c.ui);
  if (globalKey(e, c)) return true;
  if (c.ui.search_editing) return searchKey(e, c);

  switch (e.key) {
    case K::Escape:
      if (c.ui.overlay_open) {
        c.ui.overlay_open = false;
        return true;
      }
      if (!c.ui.search_query.empty()) {
        clearSearch(c);
        return true;
      }
      return false;
    case K::Tab:
    case K::ShiftTab: cycleFocus(c); return true;
    case K::Char:
      switch (e.ch) {
        case U' ': c.cmd.togglePause(); return true;
        case U'q': c.cmd.quit(); return true;
        case U'r': c.cmd.toggleLoop(); return true;
        case U'/':
          setFocus(c.ui, Focus::Playlist);
          c.ui.search_editing = true;
          c.ui.search.set(c.ui.search_query);
          return true;
        case U'i': panelKey(PanelId::Instruments, e, c); return true;
        case U'I': c.ui.inst_hide_empty = !c.ui.inst_hide_empty; return true;
        case U'+': c.cmd.setVolume(std::clamp(c.m.volume + kVolumeStep, 0.0f, 1.0f)); return true;
        case U'-': c.cmd.setVolume(std::clamp(c.m.volume - kVolumeStep, 0.0f, 1.0f)); return true;
        case U'<': c.cmd.seekSeconds(-kSeekStepS); return true;
        case U'>': c.cmd.seekSeconds(kSeekStepS); return true;
        default: break;
      }
      break;
    default: break;
  }
  enforceFocus(c.ui, c.L.layout);
  return panelKey(c.ui.focus == Focus::SongMap ? PanelId::SongMap : PanelId::Playlist, e, c);
}

const Hit* InputDispatcher::hitAt(const FrameLayout& L, int x, int y) const {
  for (const Hit& h : L.hits) {
    if (h.r.contains(x, y)) return &h;
  }
  return nullptr;
}

HitId InputDispatcher::hoverAt(const MouseEvent& e, InputContext& c) const {
  const Hit* h = hitAt(c.L, e.x, e.y);
  if (!h) return {};
  if (h->owner == PanelId::Chrome) return HitId{h->owner, h->action.code, h->action.a};
  const Action a = c.panels.get(h->owner).hitTest(h->r, e, c.m);
  return HitId{h->owner, a.none() ? 0 : a.code, a.none() ? 0 : a.a};
}

void InputDispatcher::seekTo(double target_s, InputContext& c) {
  // Player::seekSeconds is relative to the decoder's current position, which
  // keeps advancing while playing. The model snapshot is not refreshed between
  // mouse events, so advance the expected position by the wall-clock time since
  // the last seek (exact while paused, within the ring latency while playing).
  const TimePoint now = PlayerClock::now();
  if (!c.m.snap.paused && c.m.snap.error_kind == PlaybackError::none && drag_base_t_ != TimePoint{}) {
    drag_base_s_ += std::chrono::duration<double>(now - drag_base_t_).count();
  }
  c.cmd.seekSeconds(target_s - drag_base_s_);
  drag_base_s_ = target_s;
  drag_base_t_ = now;
}

void InputDispatcher::perform(const Action& a, PanelId owner, const Rect& r, const MouseEvent& e, InputContext& c) {
  const PanelId who = a.owner != PanelId::None ? a.owner : owner;
  drag_base_s_ = c.m.snap.has_frame ? c.m.snap.frame.pos_s : 0.0;
  drag_base_t_ = PlayerClock::now();
  switch (a.kind) {
    case Action::Kind::None: break;
    case Action::Kind::TogglePause: c.cmd.togglePause(); break;
    case Action::Kind::SeekOrder: {
      c.cmd.seekOrder(a.a);
      const auto starts = orderStarts(c.m);
      if (a.a >= 0 && a.a < static_cast<int>(starts.size())) drag_base_s_ = starts[a.a];
      break;
    }
    case Action::Kind::SeekFraction:
      if (a.b > 0) seekTo(songTotal(c.m) * std::clamp(a.a, 0, a.b) / a.b, c);
      break;
    case Action::Kind::Focus:
      setFocus(c.ui, static_cast<Focus>(a.a));
      enforceFocus(c.ui, c.L.layout);
      break;
    case Action::Kind::Panel:
      if (who != PanelId::Chrome && who != PanelId::None) c.panels.get(who).apply(a, r, c.m, c.ui, c.cmd);
      break;
  }
  if (a.capture && who != PanelId::None) {
    c.ui.drag.owner = who;
    c.ui.drag.kind = a.code;
    c.ui.drag.last_x = e.x;
    c.ui.drag.last_y = e.y;
  }
}

bool InputDispatcher::mouse(MouseEvent e, TimePoint now, InputContext& c) {
  FocusGuard guard(c.ui);
  using MK = MouseEvent::Kind;

  // A capture routes Drag / Release to its owner, wherever the pointer is.
  if (c.ui.drag.active() && (e.kind == MK::Drag || e.kind == MK::Release)) {
    const PanelId owner = c.ui.drag.owner;
    const bool moved = e.x != c.ui.drag.last_x || e.y != c.ui.drag.last_y;
    if (owner == PanelId::Chrome) {
      const TransportGeom& t = c.L.transport;
      if (e.kind == MK::Drag && moved && t.valid()) {
        const int dx = std::clamp(e.x - t.x0, 0, t.bw);
        seekTo(t.total_s * dx / t.bw, c);
      }
    } else if (const auto r = rectFor(c.L.layout, owner); r && (moved || e.kind == MK::Release)) {
      const Action a = c.panels.get(owner).hitTest(*r, e, c.m);
      if (!a.none()) {
        Action routed = a;
        routed.capture = false;
        const double base = drag_base_s_;
        const TimePoint base_t = drag_base_t_;
        perform(routed, owner, *r, e, c);
        drag_base_s_ = base;
        drag_base_t_ = base_t;
      }
    }
    c.ui.drag.last_x = e.x;
    c.ui.drag.last_y = e.y;
    if (e.kind == MK::Release) c.ui.drag = DragState{};
    return true;
  }

  switch (e.kind) {
    case MK::Press: {
      if (e.button != MouseEvent::Button::Left) return false;
      const bool dbl = have_press_ && now - last_press_ < kDoubleClick && e.x == last_x_ && e.y == last_y_;
      e.clicks = dbl ? 2 : 1;
      have_press_ = !dbl;  // a third click starts over
      last_press_ = now;
      last_x_ = e.x;
      last_y_ = e.y;

      const Hit* h = hitAt(c.L, e.x, e.y);
      if (!h) return false;
      if (h->owner == PanelId::Chrome) {
        Action a = h->action;
        if (a.kind == Action::Kind::SeekFraction) a.a = e.x - h->r.x;
        perform(a, h->owner, h->r, e, c);
        return true;
      }
      bool changed = false;
      if (h->owner == PanelId::Playlist || h->owner == PanelId::SongMap) {
        const Focus f = h->owner == PanelId::Playlist ? Focus::Playlist : Focus::SongMap;
        changed = c.ui.focus != f;
        setFocus(c.ui, f);
      }
      const Action a = c.panels.get(h->owner).hitTest(h->r, e, c.m);
      perform(a, h->owner, h->r, e, c);
      return changed || !a.none();
    }
    case MK::WheelUp:
    case MK::WheelDown: {
      const Hit* h = hitAt(c.L, e.x, e.y);
      if (!h || h->owner == PanelId::Chrome) return false;
      const Action a = c.panels.get(h->owner).hitTest(h->r, e, c.m);
      perform(a, h->owner, h->r, e, c);
      return !a.none();
    }
    case MK::Move:
    case MK::Drag: {
      const HitId id = hoverAt(e, c);
      if (id == c.ui.hover) return false;
      c.ui.hover = id;
      return true;
    }
    case MK::Release: return false;
  }
  return false;
}

}  // namespace modconductor::ui
