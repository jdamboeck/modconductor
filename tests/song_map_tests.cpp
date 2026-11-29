// Song map panel (3.1), no song needed: geometry and fallback, glyphs, markers,
// hitTest, keys, actions and a few drawn cells on a synthetic SongInfo.

#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/input.hpp"
#include "ui/panels/song_map.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using K = KeyEvent::Key;
using MK = MouseEvent::Kind;

namespace {

struct Mock final : Commands {
  std::vector<std::string> calls;
  void togglePause() override {}
  void seekOrder(int o) override { calls.push_back("seekOrder " + std::to_string(o)); }
  void seekSeconds(double) override {}
  void setVolume(float) override {}
  void toggleLoop() override {}
  void play(TrackId) override {}
  void toggleFav(TrackId) override {}
  void remove(TrackId) override {}
  void undo() override {}
  void setMute(int ch, bool on) override { calls.push_back("mute " + std::to_string(ch) + (on ? " on" : " off")); }
  void solo(const std::vector<int>& chs) override {
    std::string s = "solo";
    for (int c : chs) s += " " + std::to_string(c);
    calls.push_back(s);
  }
  void setFilter(std::string_view) override {}
  void setTab(PlaylistTab) override {}
  void quit() override {}
};

// 18 channels in groups 1-3, 4, 5-12, 13-14, 15-16, 17, 18; 16 orders of 64 rows.
std::shared_ptr<const SongInfo> makeSong(int nch = 18) {
  auto s = std::make_shared<SongInfo>();
  s->nch = nch;
  s->norders = 16;
  s->npat = 4;
  Pattern p;
  p.rows = 64;
  s->patterns.assign(4, p);
  for (int o = 0; o < 16; ++o) s->order_pattern.push_back(o % 4);
  s->fine.assign(16, std::vector<std::array<int, 16>>(static_cast<std::size_t>(nch)));
  s->dom_ins.assign(16, std::vector<int>(static_cast<std::size_t>(nch), 0));
  s->ch_ins.assign(static_cast<std::size_t>(nch), 1);
  for (int o = 0; o < 16; ++o) {
    for (int c = 0; c < nch; ++c) {
      s->dom_ins[static_cast<std::size_t>(o)][static_cast<std::size_t>(c)] = 2 + c % 3;
      for (int k = 0; k < 16; ++k) s->fine[static_cast<std::size_t>(o)][static_cast<std::size_t>(c)][static_cast<std::size_t>(k)] = (o + c + k) % 5;
    }
  }
  if (nch == 18) {
    const int from[] = {0, 3, 4, 12, 14, 16, 17}, to[] = {2, 3, 11, 13, 15, 16, 17};
    for (int i = 0; i < 7; ++i) {
      Group g;
      g.from = from[i];
      g.to = to[i];
      g.ins = i + 1;
      g.label = from[i] == to[i] ? std::string(from[i] < 9 ? "0" : "") + std::to_string(from[i] + 1)
                                 : std::to_string(from[i] + 1) + "-" + std::to_string(to[i] + 1);
      s->groups.push_back(g);
    }
  }
  return s;
}

FrameModel makeModel(const std::shared_ptr<const SongInfo>& song, int cols, int rows, int order = 6, int row = 11) {
  FrameModel m;
  m.song = song;
  m.snap.has_song = m.snap.has_frame = true;
  m.snap.song_generation = 1;
  m.snap.frame.order = order;
  m.snap.frame.pattern = order % 4;
  m.snap.frame.row = row;
  m.snap.nch = song->nch;
  m.layout = computeLayout(cols, rows, frameMapRows(song.get(), m.ui.map_expand));
  return m;
}

Rect mapRect(const FrameModel& m) { return *m.layout.box(BoxId::Map); }

MouseEvent press(int x, int y) {
  MouseEvent e;
  e.x = x;
  e.y = y;
  e.kind = MK::Press;
  return e;
}

void geometryTests() {
  // 18ch snapshots: (w, h) of the map box per tier and the expected cw / rowH.
  struct Case {
    int w, h, cw, rowH;
  };
  const Case g18[] = {{138, 22, 8, 2}, {118, 18, 6, 2}, {98, 16, 5, 2}, {78, 10, 4, 1}, {62, 17, 4, 2}, {34, 17, 4, 2}};
  (void)g18;

  // The exact box sizes come from computeLayout.
  struct Snap {
    int cols, rows, cw, rowH18, rowH4;
  };
  const Snap snaps[] = {{180, 54, 8, 2, 4}, {160, 48, 6, 2, 4}, {140, 44, 5, 2, 4},
                        {120, 30, 4, 1, 3}, {96, 32, 4, 2, 3},  {64, 22, 4, 2, 4}};
  for (const Snap& s : snaps) {
    const Layout L18 = computeLayout(s.cols, s.rows, 7);
    const Layout L4 = computeLayout(s.cols, s.rows, 4);
    const Rect a = *L18.box(BoxId::Map), b = *L4.box(BoxId::Map);
    const MapGeometry g18v = mapGeometry(a.w, a.h, 18, 7, 16, 6, 6, false);
    const MapGeometry g4v = mapGeometry(b.w, b.h, 4, 0, 16, 6, 6, false);
    CHECK_EQ(g18v.cw, s.cw);
    CHECK_EQ(g4v.cw, s.cw);
    CHECK_EQ(g18v.rowH, s.rowH18);
    CHECK_EQ(g4v.rowH, s.rowH4);
    CHECK(g18v.mode == MapMode::Groups);
    CHECK(g4v.mode == MapMode::Channels);
  }

  // T4: window 01..13 with only a right marker; T5: o0 = 3, n = 6, both markers.
  const MapGeometry t4 = mapGeometry(62, 17, 18, 7, 16, 6, 6, false);
  CHECK_EQ(t4.o0, 0);
  CHECK_EQ(t4.n, 13);
  CHECK(!t4.showLeft && t4.showRight);
  const MapGeometry t5 = mapGeometry(34, 17, 18, 7, 16, 6, 6, false);
  CHECK_EQ(t5.o0, 3);
  CHECK_EQ(t5.n, 6);
  CHECK(t5.showLeft && t5.showRight);
  // The cursor shifts the window by the smallest amount that brings it in.
  CHECK_EQ(mapGeometry(34, 17, 18, 7, 16, 6, 0, false).o0, 0);
  CHECK_EQ(mapGeometry(34, 17, 18, 7, 16, 6, 15, false).o0, 10);
  CHECK_EQ(mapGeometry(34, 17, 18, 7, 16, 6, 9, false).o0, 4);
  CHECK_EQ(mapGeometry(34, 17, 18, 7, 16, 6, 3, false).o0, 3);
  // A wide map shows everything.
  const MapGeometry wide = mapGeometry(138, 22, 18, 7, 16, 6, 6, false);
  CHECK_EQ(wide.n, 16);
  CHECK(!wide.showLeft && !wide.showRight);

  // Fallback: expanded 18 channels need 18 rows; h - 3 = 19 fits, 16 does not.
  CHECK(mapGeometry(138, 22, 18, 7, 16, 0, 0, true).mode == MapMode::Channels);
  const MapGeometry fb = mapGeometry(138, 19, 18, 7, 16, 0, 0, true);
  CHECK(fb.mode == MapMode::Groups);
  CHECK_EQ(fb.rows, 7);
  const MapGeometry fs = mapGeometry(138, 9, 18, 7, 16, 0, 0, true);
  CHECK(fs.mode == MapMode::Summary);
  CHECK_EQ(fs.rows, 1);
  CHECK_EQ(fs.rowH, 6);
  // Not expanded and <= 8 channels: channels.
  CHECK(mapGeometry(100, 20, 8, 0, 16, 0, 0, false).mode == MapMode::Channels);

  // Right labels.
  CHECK_EQ(mapRightLabel(MapMode::Groups, 18, 7, 16, 138), std::string("18 ch in 7 groups · 16 orders"));
  CHECK_EQ(mapRightLabel(MapMode::Channels, 4, 0, 16, 98), std::string("4 ch · 16 orders"));
  CHECK_EQ(mapRightLabel(MapMode::Summary, 18, 7, 16, 98), std::string("all 18 ch combined · 16 orders"));
  CHECK_EQ(mapRightLabel(MapMode::Groups, 18, 7, 16, 71), std::string("18 ch in 7 groups · 16 orders"));
  CHECK(mapRightLabel(MapMode::Groups, 18, 7, 16, 70).empty());
  CHECK(mapRightLabel(MapMode::Groups, 18, 7, 16, 62).empty());
}

void glyphTests() {
  CHECK(mapShadeGlyph(0) == U'·');
  CHECK(mapShadeGlyph(0.01) == U'░');
  CHECK(mapShadeGlyph(0.24) == U'░');
  CHECK(mapShadeGlyph(0.25) == U'▒');
  CHECK(mapShadeGlyph(0.5) == U'▓');
  CHECK(mapShadeGlyph(0.75) == U'█');
  CHECK(mapShadeGlyph(1) == U'█');

  CHECK(mapBarGlyph(1, 2, 0) == U'▄');
  CHECK(mapBarGlyph(1, 2, 1) == U'█');
  CHECK(mapBarGlyph(0, 2, 0) == U' ');
  CHECK(mapBarGlyph(0, 2, 1) == U'·');
  for (int rowH = 2; rowH <= 6; ++rowH) {
    // Any v > 0 shows at least the lowest eighth on the bottom line.
    CHECK(mapBarGlyph(0.001, rowH, rowH - 1) != U' ');
    CHECK(mapBarGlyph(0.001, rowH, rowH - 1) != U'·');
    // A full bar fills every line but the topmost reaches a partial block.
    for (int l = 1; l < rowH; ++l) CHECK(mapBarGlyph(1, rowH, l) == U'█');
    CHECK(mapBarGlyph(1, rowH, 0) == U'▄');
    CHECK(mapBarGlyph(0, rowH, 0) == U' ');
  }
}

void markerTests() {
  std::array<bool, kMaxChannels> mute{};
  CHECK(mapRowMark(mute, 18, 0, 2) == RowMark::None);
  mute[0] = mute[1] = mute[2] = true;
  CHECK(mapRowMark(mute, 18, 0, 2) == RowMark::Muted);  // group 1-3
  CHECK(mapRowMark(mute, 18, 0, 0) == RowMark::Muted);  // channel 1
  CHECK(mapRowMark(mute, 18, 3, 3) == RowMark::None);
  CHECK(mapRowMark(mute, 18, 0, 17) == RowMark::Partial);  // the summary row
  mute[1] = false;
  CHECK(mapRowMark(mute, 18, 0, 2) == RowMark::Partial);
  // Solo of group 5-12: everything else muted.
  mute.fill(false);
  for (int c = 0; c < 18; ++c) mute[static_cast<std::size_t>(c)] = c < 4 || c > 11;
  CHECK(mapRowMark(mute, 18, 4, 11) == RowMark::Soloed);
  CHECK(mapRowMark(mute, 18, 4, 4) == RowMark::None);  // channel 5 alone is not the unmuted set
  CHECK(mapRowMark(mute, 18, 0, 2) == RowMark::Muted);
  // A solo of one channel.
  mute.fill(true);
  mute[5] = false;
  CHECK(mapRowMark(mute, 18, 5, 5) == RowMark::Soloed);
  CHECK(mapRowMark(mute, 18, 0, 17) == RowMark::Partial);
  // Everything unmuted is no solo, whatever the row.
  mute.fill(false);
  CHECK(mapRowMark(mute, 4, 0, 3) == RowMark::None);
}

void hitTests() {
  const auto song = makeSong();
  SongMapPanel p;

  // 180x54: cw 8, header at Y+1, label column left of cx0 = X+8.
  FrameModel m = makeModel(song, 180, 54);
  Rect r = mapRect(m);
  const int cx0 = r.x + 8;
  Action a = p.hitTest(r, press(cx0 + 3 * 8 + 2, r.y + 1), m);
  CHECK(a.kind == Action::Kind::SeekOrder);
  CHECK_EQ(a.a, 3);
  CHECK(p.hitTest(r, press(cx0 + 3 * 8 + 7, r.y + 1), m).none());  // the gap column
  a = p.hitTest(r, press(cx0 + 5 * 8, r.y + 2), m);                 // a cell
  CHECK(a.kind == Action::Kind::Panel && a.code == kMapCell && a.a == 0 && a.b == 5);
  a = p.hitTest(r, press(r.x + 3, r.y + 2 + 2 * 2 + 1), m);  // third group, second line
  CHECK(a.code == kMapSelect && a.a == 2);
  // [g] label: X+13, width = len("[g] expand") + 2.
  a = p.hitTest(r, press(r.x + 13, r.y), m);
  CHECK(a.kind == Action::Kind::Panel && a.code == kMapToggleExpand);
  CHECK(p.hitTest(r, press(r.x + 13 + 11, r.y), m).code == kMapToggleExpand);
  CHECK(p.hitTest(r, press(r.x + 13 + 12, r.y), m).none());
  CHECK(p.hitTest(r, press(r.x + 12, r.y), m).none());
  // Outside the box and on the border row below the cells.
  CHECK(p.hitTest(r, press(r.x - 1, r.y + 2), m).none());
  CHECK(p.hitTest(r, press(r.x + 3, r.y + r.h), m).none());
  CHECK(p.hitTest(r, press(r.x + 3, r.y + r.h - 1), m).none());
  // Wheel anywhere in the box.
  MouseEvent w = press(r.x + 20, r.y + 5);
  w.kind = MK::WheelUp;
  CHECK(p.hitTest(r, w, m).code == kMapCursor && p.hitTest(r, w, m).a == -1);
  w.kind = MK::WheelDown;
  CHECK(p.hitTest(r, w, m).a == 1);
  // Right button and release do nothing.
  MouseEvent rb = press(cx0, r.y + 1);
  rb.button = MouseEvent::Button::Right;
  CHECK(p.hitTest(r, rb, m).none());
  MouseEvent rel = press(cx0, r.y + 1);
  rel.kind = MK::Release;
  CHECK(p.hitTest(r, rel, m).none());

  // Windowed map (64x22, cw 4, o0 = 3): the first header is order 3.
  m = makeModel(song, 64, 22);
  r = mapRect(m);
  a = p.hitTest(r, press(r.x + 8 + 4, r.y + 1), m);
  CHECK(a.kind == Action::Kind::SeekOrder && a.a == 4);

  // 4 channels: no [g].
  const auto s4 = makeSong(4);
  FrameModel m4 = makeModel(s4, 120, 30);
  const Rect r4 = mapRect(m4);
  CHECK(p.hitTest(r4, press(r4.x + 13, r4.y), m4).none());
}

void keyTests() {
  const auto song = makeSong();
  SongMapPanel p;
  Mock cmd;
  FrameModel m = makeModel(song, 180, 54);
  m.ui.focus = Focus::SongMap;
  UiState ui = m.ui;
  const Rect r = mapRect(m);

  CHECK(p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd));
  CHECK_EQ(ui.map_sel_row, 1);
  m.ui = ui;
  for (int i = 0; i < 20; ++i) p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  CHECK_EQ(ui.map_sel_row, 6);  // clamped, no wrap
  for (int i = 0; i < 20; ++i) p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  CHECK_EQ(ui.map_sel_row, 0);

  // Cursor starts at the current order (6), moves, and Enter seeks to it.
  m.ui = ui;
  p.onKey(KeyEvent::of(K::Right), r, m, ui, cmd);
  CHECK_EQ(ui.map_cursor, 7);
  p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  CHECK_EQ(ui.map_cursor, 5);
  m.ui = ui;
  p.onKey(KeyEvent::of(K::Enter), r, m, ui, cmd);
  CHECK(!cmd.calls.empty() && cmd.calls.back() == "seekOrder 5");
  for (int i = 0; i < 30; ++i) p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  CHECK_EQ(ui.map_cursor, 0);

  // Mute: group 1-3 (row 0). All unmuted -> mute all three; all muted -> unmute.
  cmd.calls.clear();
  ui.map_sel_row = 0;
  p.onKey(KeyEvent::character(U'm'), r, m, ui, cmd);
  CHECK_EQ(cmd.calls.size(), std::size_t{3});
  CHECK(cmd.calls[0] == "mute 0 on" && cmd.calls[2] == "mute 2 on");
  m.snap.mute[0] = m.snap.mute[1] = m.snap.mute[2] = true;
  cmd.calls.clear();
  p.onKey(KeyEvent::character(U'm'), r, m, ui, cmd);
  CHECK(cmd.calls[0] == "mute 0 off" && cmd.calls[2] == "mute 2 off");
  // Partly muted: mutes them all.
  m.snap.mute[1] = false;
  cmd.calls.clear();
  p.onKey(KeyEvent::character(U'm'), r, m, ui, cmd);
  CHECK(cmd.calls[0] == "mute 0 on" && cmd.calls[1] == "mute 1 on");

  // Solo: group 5-12 (row 2); on the soloed row a second `s` clears.
  m.snap.mute.fill(false);
  ui.map_sel_row = 2;
  cmd.calls.clear();
  p.onKey(KeyEvent::character(U's'), r, m, ui, cmd);
  CHECK_EQ(cmd.calls.size(), std::size_t{1});
  CHECK(cmd.calls[0] == "solo 4 5 6 7 8 9 10 11");
  for (int c = 0; c < 18; ++c) m.snap.mute[static_cast<std::size_t>(c)] = c < 4 || c > 11;
  cmd.calls.clear();
  p.onKey(KeyEvent::character(U's'), r, m, ui, cmd);
  CHECK(cmd.calls.size() == 1 && cmd.calls[0] == "solo");
  m.snap.mute.fill(false);

  // g toggles expand and keeps the row: group 5-12 -> channel 5 -> group 5-12.
  CHECK(p.onKey(KeyEvent::character(U'g'), r, m, ui, cmd));
  CHECK(ui.map_expand);
  CHECK_EQ(ui.map_sel_row, 4);
  m.ui = ui;
  m.layout = computeLayout(180, 54, frameMapRows(song.get(), true));  // the layout follows the flag
  const Rect rx = mapRect(m);
  CHECK(p.onKey(KeyEvent::character(U'g'), rx, m, ui, cmd));
  CHECK(!ui.map_expand);
  CHECK_EQ(ui.map_sel_row, 2);
  // Channel 9 (index 8) belongs to group 5-12 (row 2).
  ui.map_expand = true;
  ui.map_sel_row = 8;
  ui.map_sel_mode = -1;  // set directly, so it is in the current mode
  m.ui = ui;
  p.onKey(KeyEvent::character(U'g'), rx, m, ui, cmd);
  CHECK_EQ(ui.map_sel_row, 2);

  // A mode change without g (resize): the selection follows the channel, not the row number.
  ui.map_expand = false;
  ui.map_sel_row = 8;
  ui.map_sel_mode = static_cast<int>(MapMode::Channels);
  m.ui = ui;
  m.layout = computeLayout(180, 54, frameMapRows(song.get(), false));
  p.onKey(KeyEvent::of(KeyEvent::Key::Down), mapRect(m), m, ui, cmd);  // groups now: channel 9 is in group row 2
  CHECK_EQ(ui.map_sel_row, 3);

  // Summary mode (expanded and too short): s does nothing, m toggles every channel.
  FrameModel ms = makeModel(song, 100, 12);
  ms.layout.boxes[static_cast<int>(BoxId::Map)] = Rect{0, 0, 100, 9};
  ms.ui.focus = Focus::SongMap;
  ms.ui.map_expand = true;
  UiState us = ms.ui;
  cmd.calls.clear();
  CHECK(p.onKey(KeyEvent::character(U's'), Rect{0, 0, 100, 9}, ms, us, cmd));
  CHECK(cmd.calls.empty());
  p.onKey(KeyEvent::character(U'm'), Rect{0, 0, 100, 9}, ms, us, cmd);
  CHECK_EQ(cmd.calls.size(), std::size_t{18});

  // Expanded view does not fit (64x22): the display stays in groups, so g keeps the selected row.
  {
    FrameModel mf = makeModel(song, 64, 22);
    mf.ui.focus = Focus::SongMap;
    mf.ui.map_sel_row = 2;
    UiState uf = mf.ui;
    const Rect rf = mapRect(mf);
    CHECK(p.onKey(KeyEvent::character(U'g'), rf, mf, uf, cmd));
    CHECK(uf.map_expand);
    CHECK_EQ(uf.map_sel_row, 2);
    CHECK(p.onKey(KeyEvent::character(U'g'), rf, mf, uf, cmd));
    CHECK(!uf.map_expand);
    CHECK_EQ(uf.map_sel_row, 2);
  }

  // 4 channels: g is not used.
  const auto s4 = makeSong(4);
  FrameModel m4 = makeModel(s4, 120, 30);
  m4.ui.focus = Focus::SongMap;
  UiState u4 = m4.ui;
  CHECK(!p.onKey(KeyEvent::character(U'g'), mapRect(m4), m4, u4, cmd));
  CHECK(!u4.map_expand);
}

void applyTests() {
  const auto song = makeSong();
  SongMapPanel p;
  Mock cmd;
  FrameModel m = makeModel(song, 180, 54);
  UiState ui = m.ui;
  const Rect r = mapRect(m);

  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapCell, 3, 9}, r, m, ui, cmd);
  CHECK(ui.focus == Focus::SongMap);
  CHECK_EQ(ui.map_sel_row, 3);
  CHECK(cmd.calls.back() == "seekOrder 9");
  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapSelect, 1, 0}, r, m, ui, cmd);
  CHECK_EQ(ui.map_sel_row, 1);
  // Wheel: moves the cursor from the current order (6) and focuses the map.
  ui.focus = Focus::Playlist;
  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapCursor, 1, 0}, r, m, ui, cmd);
  CHECK(ui.focus == Focus::SongMap);
  CHECK_EQ(ui.map_cursor, 7);
  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapCursor, -1, 0}, r, m, ui, cmd);
  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapCursor, -1, 0}, r, m, ui, cmd);
  CHECK_EQ(ui.map_cursor, 5);
  // Toggle through the label.
  p.apply(Action{Action::Kind::Panel, PanelId::SongMap, kMapToggleExpand, 0, 0}, r, m, ui, cmd);
  CHECK(ui.map_expand);
}

void drawTests() {
  const auto song = makeSong();
  SongMapPanel p;
  FrameModel m = makeModel(song, 180, 54);
  Rect r = mapRect(m);
  CellGrid g(180, 54);
  p.draw(g, r, m);

  auto row = [&](int y) {
    std::string s;
    for (int x = r.x; x < r.x + r.w; ++x) ui::appendUtf8(s, g.get(x, y).ch);
    return s;
  };
  CHECK(row(r.y).find("┌─ Song map ─ [g] expand ─") == 0);
  CHECK(row(r.y).find("18 ch in 7 groups · 16 orders ─┐") != std::string::npos);
  CHECK(row(r.y + 1).find("07·p02") != std::string::npos);
  CHECK(g.get(r.x, r.y).fg == pal::line);
  // Group labels and counts: rowH 2.
  CHECK(row(r.y + 2).find("│ 1-3") == 0);
  CHECK(row(r.y + 3).find("│ 3ch") == 0);
  CHECK(row(r.y + 4).find("│ 04") == 0);
  CHECK(row(r.y + 5).find("│ 04") == std::string::npos);  // no "1ch" under single-channel groups
  CHECK(row(r.y + 5).find("1ch") == std::string::npos);
  // The playhead on the bottom border at cx0 + 6*8 + floor(11*7/64).
  CHECK(g.get(r.x + 8 + 6 * 8 + 1, r.y + r.h - 1).ch == U'▲');
  CHECK(g.get(r.x + 8 + 6 * 8 + 1, r.y + r.h - 1).fg == pal::acc);
  // Current order header: hi on sel; others dim.
  const ui::Cell& cur = g.get(r.x + 8 + 6 * 8, r.y + 1);
  CHECK(cur.fg == pal::hi && cur.bg == pal::sel);
  CHECK(g.get(r.x + 8, r.y + 1).fg == pal::dim);

  // Focus: acc border; selected row inverted; cursor header in acc.
  SongMapPanel pf;
  m.ui.focus = Focus::SongMap;
  m.ui.map_sel_row = 1;
  {
    Mock c2;
    UiState u2 = m.ui;
    for (int i = 0; i < 3; ++i) pf.onKey(KeyEvent::of(K::Right), r, m, u2, c2);  // from order 6: cursor 9
    CHECK_EQ(u2.map_cursor, 9);
    m.ui = u2;
  }
  g.clear();
  pf.draw(g, r, m);
  CHECK(g.get(r.x, r.y).fg == pal::acc);
  CHECK(g.get(r.x + 8 + 9 * 8, r.y + 1).fg == pal::acc);
  CHECK(g.get(r.x + 2, r.y + 4).bg == insColor(2) && g.get(r.x + 2, r.y + 4).fg == pal::bg);
  CHECK(g.get(r.x + 6, r.y + 4).bg == insColor(2));  // padded to 5 cells
  CHECK(g.get(r.x + 2, r.y + 2).bg == pal::bg);

  // Losing focus drops the cursor at once: the very next draw shows no stale cursor.
  {
    FrameModel mu = m;
    setFocus(mu.ui, Focus::Playlist);
    CHECK_EQ(mu.ui.map_cursor, -1);
    CellGrid gu(g.width(), g.height());
    pf.draw(gu, r, mu);
    CHECK(gu.get(r.x + 8 + 9 * 8, r.y + 1).fg == pal::dim);
    CHECK(gu.get(r.x, r.y).fg == pal::line);
  }

  // Muted and soloed markers at X+7.
  m.snap.mute.fill(false);
  m.snap.mute[0] = m.snap.mute[1] = m.snap.mute[2] = true;
  g.clear();
  p.draw(g, r, m);
  CHECK(g.get(r.x + 7, r.y + 2).ch == U'M');
  CHECK(g.get(r.x + 2, r.y + 2).fg == pal::faint);
  m.snap.mute.fill(false);
  for (int c = 0; c < 18; ++c) m.snap.mute[static_cast<std::size_t>(c)] = c < 4 || c > 11;
  g.clear();
  p.draw(g, r, m);
  CHECK(g.get(r.x + 7, r.y + 2 + 2 * 2).ch == U'S');
  CHECK(g.get(r.x + 7, r.y + 2 + 2 * 2).fg == pal::acc);
  CHECK(g.get(r.x + 7, r.y + 2).ch == U'M');
  // Partly muted group keeps its colours, M in dim.
  m.snap.mute.fill(false);
  m.snap.mute[0] = true;
  g.clear();
  p.draw(g, r, m);
  CHECK(g.get(r.x + 7, r.y + 2).ch == U'M' && g.get(r.x + 7, r.y + 2).fg == pal::dim);

  // Expanded 18ch at a size where only the groups fit: label reads [g] expand's counterpart
  // only while channels are drawn.
  FrameModel me = makeModel(song, 180, 54);
  me.ui.map_expand = true;
  me.layout = computeLayout(180, 54, frameMapRows(song.get(), true));
  const Rect re = mapRect(me);
  CellGrid ge(180, 54);
  p.draw(ge, re, me);
  std::string top;
  for (int x = re.x; x < re.x + re.w; ++x) ui::appendUtf8(top, ge.get(x, re.y).ch);
  CHECK(top.find("[g] group") != std::string::npos);  // channels are drawn: the label offers the way back
  CHECK(top.find("[g] expand") == std::string::npos);
  CHECK(top.find("18 ch") != std::string::npos);

  // Expanded flag set but the channels do not fit (64x22): groups are drawn, label stays "[g] expand".
  {
    FrameModel mf = makeModel(song, 64, 22);
    mf.ui.map_expand = true;
    const Rect rf = mapRect(mf);
    CellGrid gf(64, 22);
    p.draw(gf, rf, mf);
    std::string tf;
    for (int x = rf.x; x < rf.x + rf.w; ++x) ui::appendUtf8(tf, gf.get(x, rf.y).ch);
    CHECK(tf.find("[g] expand") != std::string::npos);
    CHECK(tf.find("[g] group") == std::string::npos);
  }

  // Cell colours (groups mode, row of group "4", insColor(2)): past .7, current 1.0, upcoming .88,
  // empty cells in line, live slice on mix(bg, hi, .25), current order on sel.
  {
    FrameModel mc = makeModel(song, 180, 54);
    CellGrid gc(180, 54);
    p.draw(gc, r, mc);
    const int y0 = r.y + 4;
    const int cx0 = r.x + 8;
    // Order 5 (past), 6 (current, row 11 -> slice 2), 7 (upcoming), each 8 cells wide.
    auto firstFilled = [&](int order, int sliceFrom, int sliceTo) -> const ui::Cell* {
      for (int k = sliceFrom; k <= sliceTo; ++k) {
        const ui::Cell& c = gc.get(cx0 + order * 8 + k, y0);
        if (!(c.fg == pal::line)) return &c;
      }
      return nullptr;
    };
    const ui::Cell* past = firstFilled(5, 0, 6);
    const ui::Cell* upc = firstFilled(7, 0, 6);
    CHECK(past != nullptr && upc != nullptr);
    if (past && upc) {
      CHECK(past->fg == mix(pal::bg, insColor(2), 0.7));
      CHECK(upc->fg == mix(pal::bg, insColor(2), 0.88));
      CHECK(past->bg == pal::bg && upc->bg == pal::bg);
    }
    bool sawCur = false, sawHere = false;
    for (int k = 0; k < 7; ++k) {
      const ui::Cell& c = gc.get(cx0 + 6 * 8 + k, y0);
      const int sl = k * 16 / 7;
      if (sl == 11 * 16 / 64) {
        CHECK(c.bg == mix(pal::bg, pal::hi, 0.25));
        sawHere = true;
      } else {
        CHECK(c.bg == pal::sel);
      }
      if (c.fg == mix(pal::bg, insColor(2), 1.0)) sawCur = true;
    }
    CHECK(sawHere);
    CHECK(sawCur);
  }

  // No frame yet: draws with order 0 and no playhead problems; no song: box only.
  FrameModel mn = makeModel(song, 180, 54);
  mn.snap.has_frame = false;
  CellGrid gn(180, 54);
  p.draw(gn, r, mn);
  CHECK(gn.get(r.x + 8, r.y + 1).fg == pal::hi);
  FrameModel m0;
  m0.layout = m.layout;
  CellGrid g0(180, 54);
  p.draw(g0, r, m0);
  CHECK(g0.get(r.x, r.y).ch == U'┌');
}

}  // namespace

int main() {
  SongMapPanel p;
  CHECK(p.id() == PanelId::SongMap);
  geometryTests();
  glyphTests();
  markerTests();
  hitTests();
  keyTests();
  applyTests();
  drawTests();
  return check::report();
}
