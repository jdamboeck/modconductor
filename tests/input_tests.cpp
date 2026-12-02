// Input dispatch (1.3): raw key decoding (Shift-arrow CSI), global keys and
// fallbacks, focus cycling and T6 forcing, search-mode routing, double-click
// timing, drag capture, wheel routing and hover changes. A recording mock
// stands in for Player/Session. Needs no song.

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/events.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/input.hpp"
#include "ui/layout.hpp"
#include "ui/panel.hpp"
#include "ui/panels/chrome.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using K = KeyEvent::Key;
using MK = MouseEvent::Kind;
using namespace std::chrono_literals;

namespace {

struct MockCommands final : Commands {
  std::vector<std::string> calls;
  void togglePause() override { calls.push_back("togglePause"); }
  void seekOrder(int o) override { calls.push_back("seekOrder " + std::to_string(o)); }
  void seekSeconds(double d) override {
    char b[64];
    std::snprintf(b, sizeof b, "seekSeconds %.2f", d);
    calls.push_back(b);
  }
  void setVolume(float v) override {
    char b[64];
    std::snprintf(b, sizeof b, "setVolume %.2f", v);
    calls.push_back(b);
  }
  void toggleLoop() override { calls.push_back("toggleLoop"); }
  void play(TrackId id) override { calls.push_back("play " + std::to_string(id)); }
  void toggleFav(TrackId id) override { calls.push_back("toggleFav " + std::to_string(id)); }
  void remove(TrackId id) override { calls.push_back("remove " + std::to_string(id)); }
  void undo() override { calls.push_back("undo"); }
  void setMute(int ch, bool on) override { calls.push_back("setMute " + std::to_string(ch) + (on ? " on" : " off")); }
  void solo(const std::vector<int>& chs) override { calls.push_back("solo " + std::to_string(chs.size())); }
  void setFilter(std::string_view q) override { calls.push_back("setFilter '" + std::string(q) + "'"); }
  void setTab(PlaylistTab t) override { calls.push_back(t == PlaylistTab::All ? "setTab all" : "setTab favs"); }
  void quit() override { calls.push_back("quit"); }

  std::string last() const { return calls.empty() ? std::string() : calls.back(); }
  void clear() { calls.clear(); }
};

// A panel that records what reaches it. Press returns a capturing Panel
// action when `capture` is set; Move returns an action whose code is the row.
struct RecordingPanel final : Panel {
  explicit RecordingPanel(PanelId id) : id_(id) {}
  PanelId id() const override { return id_; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& /*m*/) const override { drawPanelBox(g, r, "x", false); }
  Action hitTest(const Rect& r, const MouseEvent& e, const FrameModel& /*m*/) const override {
    events.push_back(e);
    Action a;
    a.kind = Action::Kind::Panel;
    a.owner = id_;
    a.code = e.y - r.y;
    a.capture = capture && e.kind == MK::Press;
    return a;
  }
  bool onKey(const KeyEvent& e, const Rect&, const FrameModel&, UiState&, Commands&) override {
    keys.push_back(e);
    return true;
  }
  void apply(const Action& a, const Rect&, const FrameModel&, UiState&, Commands&) override { applied.push_back(a); }

  PanelId id_;
  bool capture = false;
  mutable std::vector<MouseEvent> events;
  std::vector<KeyEvent> keys;
  std::vector<Action> applied;
};

struct Fixture {
  FrameModel m;
  FrameLayout L;
  CellGrid g;
  Panels panels;
  MockCommands cmd;
  InputDispatcher input;
  RecordingPanel* playlist;
  RecordingPanel* map;
  TimePoint t0 = TimePoint{} + 1000s;

  Fixture(int cols, int rows, bool song = true) {
    auto pl = std::make_unique<RecordingPanel>(PanelId::Playlist);
    auto mp = std::make_unique<RecordingPanel>(PanelId::SongMap);
    playlist = pl.get();
    map = mp.get();
    panels.set(PanelId::Playlist, std::move(pl));
    panels.set(PanelId::SongMap, std::move(mp));
    if (song) {
      auto s = std::make_shared<SongInfo>();
      s->title = "t";
      s->nch = 4;
      s->norders = 4;
      s->duration_s = 100;
      m.song = s;
      m.snap.has_song = true;
      m.snap.has_frame = true;
      m.snap.frame.pos_s = 10;
    }
    m.volume = 0.5f;
    m.layout = computeLayout(cols, rows, 4);
    redraw();
  }
  void redraw() {
    g.resize(m.layout.cols, m.layout.rows);
    drawFrame(g, m, L, panels);
  }
  bool key(KeyEvent e) {
    InputContext c{m, L, m.ui, cmd, panels};
    return input.key(e, c);
  }
  bool ch(char32_t c) { return key(KeyEvent::character(c)); }
  bool mouse(MK kind, int x, int y, TimePoint t, MouseEvent::Button b = MouseEvent::Button::Left) {
    MouseEvent e;
    e.kind = kind;
    e.x = x;
    e.y = y;
    e.button = b;
    InputContext c{m, L, m.ui, cmd, panels};
    return input.mouse(e, t, c);
  }
};

void decodeTests() {
  CHECK(decodeKey("\x1b[1;2A").key == K::ShiftUp);
  CHECK(decodeKey("\x1b[1;2B").key == K::ShiftDown);
  CHECK(decodeKey("\x1b[1;2C").key == K::ShiftRight);
  CHECK(decodeKey("\x1b[1;2D").key == K::ShiftLeft);
  CHECK(decodeKey("\x1b[A").key == K::Up);
  CHECK(decodeKey("\x1bOB").key == K::Down);
  CHECK(decodeKey("\x1b[C").key == K::Right);
  CHECK(decodeKey("\x1b[D").key == K::Left);
  CHECK(decodeKey("\x1b[1;5A").key == K::None);  // Ctrl+Up: not ours
  CHECK(decodeKey("\x1b[Z").key == K::ShiftTab);
  CHECK(decodeKey("\t").key == K::Tab);
  CHECK(decodeKey("\n").key == K::Enter);
  CHECK(decodeKey("\r").key == K::Enter);
  CHECK(decodeKey("\x1b").key == K::Escape);
  CHECK(decodeKey("\x7f").key == K::Backspace);
  CHECK(decodeKey("\x1b[3~").key == K::Delete);
  CHECK(decodeKey("\x1b[H").key == K::Home);
  CHECK(decodeKey("\x1b[F").key == K::End);
  CHECK(decodeKey("\x15").key == K::CtrlU);
  CHECK(decodeKey("\x03").key == K::CtrlC);
  CHECK(decodeKey(" ").is(U' '));
  CHECK(decodeKey("q").is(U'q'));
  CHECK(decodeKey("+").is(U'+'));
  CHECK(decodeKey("ä").is(U'ä'));
  CHECK(decodeKey("ab").key == K::None);
  CHECK(decodeKey("").key == K::None);
  CHECK(decodeKey(std::string(1, '\0')).key == K::None);  // FTXUI's resize event
}

void globalKeyTests() {
  Fixture f(96, 32);
  CHECK(f.key(KeyEvent::of(K::ShiftUp)));
  CHECK_EQ(f.cmd.last(), std::string("setVolume 0.55"));
  f.key(KeyEvent::of(K::ShiftDown));
  CHECK_EQ(f.cmd.last(), std::string("setVolume 0.45"));
  f.key(KeyEvent::of(K::ShiftLeft));
  CHECK_EQ(f.cmd.last(), std::string("seekSeconds -5.00"));
  f.key(KeyEvent::of(K::ShiftRight));
  CHECK_EQ(f.cmd.last(), std::string("seekSeconds 5.00"));
  // Hidden fallbacks.
  f.ch(U'+');
  CHECK_EQ(f.cmd.last(), std::string("setVolume 0.55"));
  f.ch(U'-');
  CHECK_EQ(f.cmd.last(), std::string("setVolume 0.45"));
  f.ch(U'<');
  CHECK_EQ(f.cmd.last(), std::string("seekSeconds -5.00"));
  f.ch(U'>');
  CHECK_EQ(f.cmd.last(), std::string("seekSeconds 5.00"));
  // Volume clamps.
  f.m.volume = 1.0f;
  f.ch(U'+');
  CHECK_EQ(f.cmd.last(), std::string("setVolume 1.00"));
  f.ch(U' ');
  CHECK_EQ(f.cmd.last(), std::string("togglePause"));
  f.ch(U'r');
  CHECK_EQ(f.cmd.last(), std::string("toggleLoop"));
  f.ch(U'q');
  CHECK_EQ(f.cmd.last(), std::string("quit"));
  f.key(KeyEvent::of(K::CtrlC));
  CHECK_EQ(f.cmd.last(), std::string("quit"));

  // Everything else goes to the focused panel.
  f.cmd.clear();
  f.key(KeyEvent::of(K::Up));
  f.ch(U'f');
  CHECK_EQ(f.playlist->keys.size(), std::size_t{2});
  CHECK(f.cmd.calls.empty());
  f.m.ui.focus = Focus::SongMap;
  f.ch(U'm');
  f.key(KeyEvent::of(K::Enter));
  CHECK_EQ(f.map->keys.size(), std::size_t{2});
}

void focusTests() {
  {
    Fixture f(96, 32);  // T4: has a map
    REQUIRE(f.m.layout.box(BoxId::Map).has_value());
    CHECK(f.m.ui.focus == Focus::Playlist);
    f.key(KeyEvent::of(K::Tab));
    CHECK(f.m.ui.focus == Focus::SongMap);
    f.key(KeyEvent::of(K::Tab));
    CHECK(f.m.ui.focus == Focus::Playlist);
    f.key(KeyEvent::of(K::ShiftTab));
    CHECK(f.m.ui.focus == Focus::SongMap);
    // The focused border is acc; the other one is line (the real stubs).
    const Rect map = *f.m.layout.box(BoxId::Map);
    const Rect pl = f.m.layout.playlist;
    CellGrid g(96, 32);
    drawFrame(g, f.m);
    CHECK(g.get(map.x, map.y).fg == pal::acc);
    CHECK(g.get(pl.x, pl.y).fg == pal::line);
    f.m.ui.focus = Focus::Playlist;
    drawFrame(g, f.m);
    CHECK(g.get(map.x, map.y).fg == pal::line);
    CHECK(g.get(pl.x, pl.y).fg == pal::acc);
    f.m.ui.focus = Focus::SongMap;
    // Click into the playlist box moves focus back.
    f.mouse(MK::Press, pl.x + 3, pl.y + 3, f.t0);
    CHECK(f.m.ui.focus == Focus::Playlist);
    f.mouse(MK::Press, map.x + 3, map.y + 3, f.t0 + 1s);
    CHECK(f.m.ui.focus == Focus::SongMap);
  }
  {
    Fixture f(44, 18);  // T6: no map
    REQUIRE(!f.m.layout.box(BoxId::Map).has_value());
    f.key(KeyEvent::of(K::Tab));
    CHECK(f.m.ui.focus == Focus::Playlist);
    f.key(KeyEvent::of(K::ShiftTab));
    CHECK(f.m.ui.focus == Focus::Playlist);
    f.m.ui.focus = Focus::SongMap;
    enforceFocus(f.m.ui, f.m.layout);
    CHECK(f.m.ui.focus == Focus::Playlist);
  }
}

void mapCursorTests() {
  // Focus change resets the order cursor at once, whatever moves the focus.
  {
    Fixture f(96, 32);
    f.m.ui.focus = Focus::SongMap;
    f.m.ui.map_cursor = 9;
    f.key(KeyEvent::of(K::Tab));
    CHECK(f.m.ui.focus == Focus::Playlist);
    CHECK_EQ(f.m.ui.map_cursor, -1);
    f.m.ui.map_cursor = 4;  // stale value while unfocused: gaining focus drops it too
    f.key(KeyEvent::of(K::Tab));
    CHECK(f.m.ui.focus == Focus::SongMap);
    CHECK_EQ(f.m.ui.map_cursor, -1);

    f.m.ui.map_cursor = 5;
    const Rect pl = f.m.layout.playlist;
    f.mouse(MK::Press, pl.x + 3, pl.y + 3, f.t0);  // click focus
    CHECK(f.m.ui.focus == Focus::Playlist);
    CHECK_EQ(f.m.ui.map_cursor, -1);

    f.m.ui.focus = Focus::SongMap;
    f.m.ui.map_cursor = 5;
    f.ch(U'/');  // search moves focus to the playlist
    CHECK_EQ(f.m.ui.map_cursor, -1);
  }
  {
    Fixture f(44, 18);  // T6: the map disappears under the focus
    f.m.ui.focus = Focus::SongMap;
    f.m.ui.map_cursor = 3;
    enforceFocus(f.m.ui, f.m.layout);
    CHECK_EQ(f.m.ui.map_cursor, -1);
  }
  // A new song generation resets the cursor once.
  {
    UiState ui;
    std::uint64_t seen = 0;
    ui.map_cursor = 7;
    resetCursorOnNewSong(ui, 0, seen);
    CHECK_EQ(ui.map_cursor, 7);
    resetCursorOnNewSong(ui, 3, seen);
    CHECK_EQ(ui.map_cursor, -1);
    CHECK_EQ(seen, std::uint64_t{3});
    ui.map_cursor = 2;
    resetCursorOnNewSong(ui, 3, seen);
    CHECK_EQ(ui.map_cursor, 2);
  }
}

void searchTests() {
  Fixture f(96, 32);
  f.m.ui.focus = Focus::SongMap;
  CHECK(f.ch(U'/'));
  CHECK(f.m.ui.search_editing);
  CHECK(f.m.ui.focus == Focus::Playlist);
  f.cmd.clear();
  f.ch(U'a');
  CHECK_EQ(f.cmd.last(), std::string("setFilter 'a'"));
  f.ch(U'q');  // typed, not quit
  CHECK_EQ(f.cmd.last(), std::string("setFilter 'aq'"));
  f.ch(U' ');  // typed, not play/pause
  CHECK_EQ(f.cmd.last(), std::string("setFilter 'aq '"));
  f.ch(U'r');
  f.ch(U'f');
  CHECK_EQ(f.cmd.last(), std::string("setFilter 'aq rf'"));
  f.key(KeyEvent::of(K::Backspace));
  CHECK_EQ(f.cmd.last(), std::string("setFilter 'aq r'"));
  CHECK_EQ(f.cmd.calls.size(), std::size_t{6});
  for (const auto& c : f.cmd.calls) CHECK(c.rfind("setFilter", 0) == 0);
  CHECK(f.playlist->keys.empty());
  // Up/Down reach the playlist; Shift-arrows stay global.
  f.key(KeyEvent::of(K::Down));
  CHECK_EQ(f.playlist->keys.size(), std::size_t{1});
  f.key(KeyEvent::of(K::ShiftUp));
  CHECK_EQ(f.cmd.last(), std::string("setVolume 0.55"));
  CHECK(f.m.ui.search_editing);
  // Enter keeps the filter.
  f.cmd.clear();
  f.key(KeyEvent::of(K::Enter));
  CHECK(!f.m.ui.search_editing);
  CHECK_EQ(f.m.ui.search_query, std::string("aq r"));
  CHECK(f.cmd.calls.empty());
  // Keys are shortcuts again.
  f.ch(U' ');
  CHECK_EQ(f.cmd.last(), std::string("togglePause"));
  // '/' reopens with the kept query.
  f.ch(U'/');
  CHECK_EQ(f.m.ui.search.text(), std::string("aq r"));
  // Esc while editing clears it.
  f.key(KeyEvent::of(K::Escape));
  CHECK(!f.m.ui.search_editing);
  CHECK(f.m.ui.search_query.empty());
  CHECK_EQ(f.cmd.last(), std::string("setFilter ''"));
  // Esc after editing (kept query) clears it too.
  f.ch(U'/');
  f.ch(U'x');
  f.key(KeyEvent::of(K::Enter));
  CHECK_EQ(f.m.ui.search_query, std::string("x"));
  f.cmd.clear();
  CHECK(f.key(KeyEvent::of(K::Escape)));
  CHECK(f.m.ui.search_query.empty());
  CHECK_EQ(f.cmd.last(), std::string("setFilter ''"));
  // With no query, Esc does nothing.
  f.cmd.clear();
  CHECK(!f.key(KeyEvent::of(K::Escape)));
  CHECK(f.cmd.calls.empty());
  // The overlay closes first.
  f.ch(U'/');
  f.ch(U'y');
  f.key(KeyEvent::of(K::Enter));
  f.m.ui.overlay_open = true;
  f.key(KeyEvent::of(K::Escape));
  CHECK(!f.m.ui.overlay_open);
  CHECK_EQ(f.m.ui.search_query, std::string("y"));
  // Tab stops editing (keeping the filter) and cycles focus.
  f.ch(U'/');
  f.ch(U'z');
  f.key(KeyEvent::of(K::Tab));
  CHECK(!f.m.ui.search_editing);
  CHECK_EQ(f.m.ui.search_query, std::string("yz"));
  CHECK(f.m.ui.focus == Focus::SongMap);
}

void doubleClickTests() {
  Fixture f(96, 32);
  const Rect pl = f.m.layout.playlist;
  const int x = pl.x + 4, y = pl.y + 5;
  f.mouse(MK::Press, x, y, f.t0);
  CHECK_EQ(f.playlist->events.back().clicks, 1);
  f.mouse(MK::Press, x, y, f.t0 + 349ms);
  CHECK_EQ(f.playlist->events.back().clicks, 2);
  // Third press starts over.
  f.mouse(MK::Press, x, y, f.t0 + 500ms);
  CHECK_EQ(f.playlist->events.back().clicks, 1);
  f.mouse(MK::Press, x, y, f.t0 + 500ms + 351ms);
  CHECK_EQ(f.playlist->events.back().clicks, 1);
  f.mouse(MK::Press, x + 1, y, f.t0 + 500ms + 351ms + 10ms);  // different cell
  CHECK_EQ(f.playlist->events.back().clicks, 1);
  f.mouse(MK::Press, x + 1, y + 1, f.t0 + 500ms + 351ms + 20ms);
  CHECK_EQ(f.playlist->events.back().clicks, 1);
  f.mouse(MK::Press, x + 1, y + 1, f.t0 + 500ms + 351ms + 369ms);  // 349 ms
  CHECK_EQ(f.playlist->events.back().clicks, 2);
}

void dragTests() {
  // Panel capture: Drag/Release go to the owner even outside its rect.
  {
    Fixture f(96, 32);
    f.playlist->capture = true;
    const Rect pl = f.m.layout.playlist;
    const Rect map = *f.m.layout.box(BoxId::Map);
    f.mouse(MK::Press, pl.x + 2, pl.y + 2, f.t0);
    CHECK(f.m.ui.drag.owner == PanelId::Playlist);
    const std::size_t n = f.playlist->events.size();
    f.mouse(MK::Drag, map.x + 5, map.y + 5, f.t0 + 10ms);
    CHECK_EQ(f.playlist->events.size(), n + 1);
    CHECK(f.playlist->events.back().kind == MK::Drag);
    CHECK(f.map->events.empty());
    f.mouse(MK::Release, map.x + 5, map.y + 5, f.t0 + 20ms);
    CHECK(f.playlist->events.back().kind == MK::Release);
    CHECK(!f.m.ui.drag.active());
    // After release, drags are hover moves again.
    f.mouse(MK::Drag, map.x + 6, map.y + 6, f.t0 + 30ms);
    CHECK(f.playlist->events.back().kind == MK::Release);
    CHECK_EQ(f.playlist->applied.size(), std::size_t{3});  // press, drag, release
  }
  // Chrome: order-span click jumps; dragging seeks (delta from the expected position).
  {
    Fixture f(96, 32);
    const std::vector<double> starts = {0, 25, 50, 75};
    f.m.order_start_s = starts;
    f.redraw();
    const TransportGeom t = f.L.transport;
    REQUIRE(t.valid());
    const int x2 = transportTickX(t, 50);
    f.mouse(MK::Press, x2, t.y, f.t0);
    CHECK_EQ(f.cmd.last(), std::string("seekOrder 2"));
    CHECK(f.m.ui.drag.owner == PanelId::Chrome);
    // Drag to the bar's end: target 100 s, from the order start (50 s).
    f.mouse(MK::Drag, t.x0 + t.bw, t.y + 3, f.t0 + 10ms);
    CHECK_EQ(f.cmd.last(), std::string("seekSeconds 50.00"));
    // Same cell: no new seek.
    f.cmd.clear();
    f.mouse(MK::Drag, t.x0 + t.bw, t.y + 3, f.t0 + 20ms);
    CHECK(f.cmd.calls.empty());
    // Back to the start, clamped: -100 s from the expected 100 s.
    f.mouse(MK::Drag, 0, t.y, f.t0 + 30ms);
    CHECK_EQ(f.cmd.last(), std::string("seekSeconds -100.00"));
    f.mouse(MK::Release, 0, t.y, f.t0 + 40ms);
    CHECK(!f.m.ui.drag.active());
  }
  // A playback error freezes the position: the drag base does not advance with wall-clock time.
  {
    Fixture f(96, 32);
    const std::vector<double> starts = {0, 25, 50, 75};
    f.m.order_start_s = starts;
    f.m.snap.error = true;
    f.m.snap.error_kind = PlaybackError::device;
    f.redraw();
    const TransportGeom t = f.L.transport;
    REQUIRE(t.valid());
    f.mouse(MK::Press, transportTickX(t, 50), t.y, f.t0);
    f.mouse(MK::Drag, t.x0 + t.bw, t.y + 3, f.t0 + 10ms);
    CHECK_EQ(f.cmd.last(), std::string("seekSeconds 50.00"));
    std::this_thread::sleep_for(60ms);  // wall clock passes; the frozen position must not
    f.mouse(MK::Drag, 0, t.y, f.t0 + 30ms);
    CHECK_EQ(f.cmd.last(), std::string("seekSeconds -100.00"));
  }
  // Orders sharing a column (an unvisited order takes the next start): a
  // click on the shared tick jumps to the later order.
  {
    Fixture f(96, 32);
    const std::vector<double> starts = {0, 25, 25, 75};
    f.m.order_start_s = starts;
    f.redraw();
    const TransportGeom t = f.L.transport;
    const int shared = transportTickX(t, 25);
    f.mouse(MK::Press, shared, t.y, f.t0);
    CHECK_EQ(f.cmd.last(), std::string("seekOrder 2"));
    f.mouse(MK::Release, shared, t.y, f.t0 + 10ms);
    f.mouse(MK::Press, shared + 1, t.y, f.t0 + 1s);
    CHECK_EQ(f.cmd.last(), std::string("seekOrder 2"));
    f.mouse(MK::Release, 0, t.y, f.t0 + 1s + 10ms);
    f.mouse(MK::Press, shared - 1, t.y, f.t0 + 2s);
    CHECK_EQ(f.cmd.last(), std::string("seekOrder 0"));
    f.mouse(MK::Release, 0, t.y, f.t0 + 2s + 10ms);
  }
  // [ || ] click -> togglePause.
  {
    Fixture f(96, 32);
    f.mouse(MK::Press, 96 - 8, 0, f.t0);
    CHECK_EQ(f.cmd.last(), std::string("togglePause"));
    CHECK(!f.m.ui.drag.active());
  }
}

void wheelAndHoverTests() {
  Fixture f(96, 32);
  const Rect pl = f.m.layout.playlist;
  const Rect map = *f.m.layout.box(BoxId::Map);
  // The wheel reaches the panel under the cursor, without changing focus.
  CHECK(f.mouse(MK::WheelDown, map.x + 3, map.y + 3, f.t0, MouseEvent::Button::None));
  REQUIRE(!f.map->events.empty());
  CHECK(f.map->events.back().kind == MK::WheelDown);
  CHECK(f.m.ui.focus == Focus::Playlist);
  f.mouse(MK::WheelUp, pl.x + 3, pl.y + 3, f.t0, MouseEvent::Button::None);
  CHECK(f.playlist->events.back().kind == MK::WheelUp);
  // Hover: redraw only when the hovered element changes.
  CHECK(f.mouse(MK::Move, pl.x + 3, pl.y + 3, f.t0, MouseEvent::Button::None));
  CHECK(f.m.ui.hover.owner == PanelId::Playlist);
  CHECK(!f.mouse(MK::Move, pl.x + 4, pl.y + 3, f.t0, MouseEvent::Button::None));  // same row code
  CHECK(f.mouse(MK::Move, pl.x + 4, pl.y + 4, f.t0, MouseEvent::Button::None));   // next row
  CHECK(f.mouse(MK::Move, map.x + 4, map.y + 4, f.t0, MouseEvent::Button::None));
  CHECK(f.m.ui.hover.owner == PanelId::SongMap);
  CHECK(f.mouse(MK::Move, 96 - 8, 0, f.t0, MouseEvent::Button::None));  // the play button
  CHECK(f.m.ui.hover.owner == PanelId::Chrome);
  CHECK(!f.mouse(MK::Move, 96 - 7, 0, f.t0, MouseEvent::Button::None));
  CHECK(f.mouse(MK::Move, 0, 31, f.t0, MouseEvent::Button::None));  // nothing there
  CHECK(f.m.ui.hover == HitId{});
  CHECK(!f.mouse(MK::Move, 1, 31, f.t0, MouseEvent::Button::None));
}

}  // namespace

int main() {
  decodeTests();
  globalKeyTests();
  focusTests();
  mapCursorTests();
  searchTests();
  doubleClickTests();
  dragTests();
  wheelAndHoverTests();
  return check::report();
}
