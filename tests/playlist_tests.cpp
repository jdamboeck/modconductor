// Playlist panel (2.1): line flattening, the vis / scrollbar formulas, rendering
// against the snapshots (card rows excluded), hit tests, fav / delete / undo,
// keep-in-view, double-click timing and the search line. Needs no song.

#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/input.hpp"
#include "ui/layout.hpp"
#include "ui/panels/now_playing.hpp"
#include "ui/panels/playlist.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using K = KeyEvent::Key;
using MK = MouseEvent::Kind;
using namespace std::chrono_literals;

namespace {

// --- helpers -------------------------------------------------------------------

using Screen = std::vector<std::u32string>;

std::u32string decode(const std::string& s) {
  std::u32string out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(decodeUtf8(s, i));
  return out;
}

std::string utf8(const std::u32string& s) {
  std::string out;
  for (char32_t c : s) appendUtf8(out, c);
  return out;
}

Screen loadSnapshot(const std::string& dir, const std::string& name) {
  std::ifstream f(std::string(MODCONDUCTOR_SNAPSHOT_DIR) + "/" + dir + "/" + name + ".txt");
  REQUIRE(f.good());
  Screen lines;
  std::string line;
  while (std::getline(f, line)) lines.push_back(decode(line));
  return lines;
}

std::u32string row(const CellGrid& g, int y, int x0, int x1) {
  std::u32string s;
  for (int x = x0; x <= x1; ++x) s.push_back(g.get(x, y).ch);
  return s;
}

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

std::string snapName(const Size& sz) {
  return std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
}

struct SeedEntry {
  const char* title;
  const char* meta;
  const char* fmt;
  bool fav;
  int len_s;  // 0 = unknown
};

// PLAYLIST_SEED of docs/design/reference/playlist4.js.
const SeedEntry kSeed[] = {
    {"Cydonian Sky", "dubmood · xm", "xm", true, 0},
    {"Songs from the synthetic style", "", "xm", false, 221},
    {"space_debris", "Captain", "mod", false, 0},
    {"Elysium", "Jester", "mod", true, 0},
    {"Stardust Memories", "Jester", "mod", false, 0},
    {"Hybrid Song", "Jester", "mod", false, 0},
    {"Guitar Slinger", "Jogeir Liljedahl", "mod", false, 0},
    {"Klisje paa klisje", "Jogeir Liljedahl", "mod", false, 0},
    {"Aryx", "Karsten Obarski", "mod", false, 0},
    {"Enigma", "Tip & Firefox", "mod", false, 0},
    {"Cream of the Earth", "Romeo Knight", "mod", false, 0},
    {"Second Reality", "Purple Motion", "s3m", true, 0},
    {"Unreal ][", "Purple Motion", "s3m", false, 0},
    {"Satellite One", "Purple Motion", "s3m", false, 0},
    {"Starshine", "Purple Motion", "s3m", false, 0},
    {"Catch That Goblin!!", "Skaven", "s3m", false, 0},
    {"Ice Frontier", "Skaven", "s3m", false, 0},
    {"Point of Departure", "Necros", "s3m", false, 0},
};

std::string seedPath(int i, const std::string& fmt) {
  return std::string("/seed/") + (i < 9 ? "0" : "") + std::to_string(i + 1) + "." + fmt;
}

std::vector<Track> seedTracks() {
  std::vector<Track> v;
  int i = 0;
  for (const SeedEntry& e : kSeed) {
    Track t;
    t.id = static_cast<TrackId>(i);
    t.path = seedPath(i, e.fmt);
    t.title = e.title;
    t.artist = e.meta;
    t.type = e.fmt;
    t.nch = 4;
    t.duration_s = e.len_s;
    v.push_back(t);
    ++i;
  }
  return v;
}

std::unique_ptr<Session> seedSession() {
  std::vector<std::filesystem::path> favs;
  int i = 0;
  for (const SeedEntry& e : kSeed) {
    if (e.fav) favs.push_back(seedPath(i, e.fmt));
    ++i;
  }
  auto s = std::make_unique<Session>(seedTracks(), favs);
  s->set_playing(0);
  return s;
}

std::shared_ptr<SongInfo> song(int nch, double duration) {
  auto s = std::make_shared<SongInfo>();
  s->title = "Cydonian Sky";
  s->artist = "dubmood";
  s->type = "xm";
  s->nch = nch;
  s->duration_s = duration;
  return s;
}

// Commands over a real Session; everything else is recorded or ignored.
struct SessionCommands final : Commands {
  explicit SessionCommands(Session& s) : session(s) {}
  Session& session;
  std::vector<TrackId> played;
  void togglePause() override {}
  void seekOrder(int) override {}
  void seekSeconds(double) override {}
  void setVolume(float) override {}
  void toggleLoop() override {}
  void play(TrackId id) override { played.push_back(id); }
  void toggleFav(TrackId id) override { session.toggle_fav(id); }
  void remove(TrackId id) override { session.remove(id); }
  void undo() override { session.undo(); }
  void setMute(int, bool) override {}
  void solo(const std::vector<int>&) override {}
  void setFilter(std::string_view) override {}
  void setTab(PlaylistTab t) override { session.set_tab(t); }
  void quit() override {}
};

FrameModel makeModel(Session& s, int cols, int rows, int nch) {
  FrameModel m;
  m.session = SessionView(&s);
  m.song = song(nch, 180);
  m.snap.has_song = true;
  m.layout = computeLayout(cols, rows, nch == 4 ? 4 : 7);
  return m;
}

Rect plRect(const FrameModel& m) { return m.layout.playlist; }

KeyEvent ch(char32_t c) { return KeyEvent::character(c); }

MouseEvent press(int x, int y, int clicks = 1) {
  MouseEvent e;
  e.x = x;
  e.y = y;
  e.kind = MK::Press;
  e.clicks = clicks;
  return e;
}

// --- flattening ------------------------------------------------------------------

void flattenTests() {
  auto s = seedSession();
  const auto lines = flattenPlaylist(s->visible(), s->tracks());
  CHECK_EQ(lines.size(), 3u + 18u * 2u);
  CHECK(lines[0].kind == PlLine::Kind::Header && lines[0].type == "xm" && lines[0].n == 2);
  CHECK(lines[1].kind == PlLine::Kind::Line1 && lines[1].id == 0);
  CHECK(lines[2].kind == PlLine::Kind::Line2 && lines[2].id == 0);
  CHECK(lines[5].kind == PlLine::Kind::Header && lines[5].type == "mod" && lines[5].n == 9);
  CHECK(lines[5 + 1 + 18].kind == PlLine::Kind::Header);
  CHECK(lines[5 + 1 + 18].type == "s3m" && lines[5 + 1 + 18].n == 7);

  // XM, MOD, S3M, IT, then other types alphabetically.
  std::vector<Track> tr;
  const char* types[] = {"669", "it", "xm", "mod", "s3m", "ahx", "it"};
  for (int i = 0; i < 7; ++i) {
    Track t;
    t.id = static_cast<TrackId>(i);
    t.path = std::string("/t/") + std::to_string(i) + "." + types[i];
    t.title = "t";
    t.type = types[i];
    tr.push_back(t);
  }
  Session s2(tr);
  const auto l2 = flattenPlaylist(s2.visible(), s2.tracks());
  std::vector<std::string> hdr;
  for (const PlLine& l : l2) {
    if (l.kind == PlLine::Kind::Header) hdr.push_back(l.type + ":" + std::to_string(l.n));
  }
  const std::vector<std::string> want = {"xm:1", "mod:1", "s3m:1", "it:2", "669:1", "ahx:1"};
  CHECK(hdr == want);
  CHECK(flattenPlaylist({}, s2.tracks()).empty());
}

// --- vis / scrollbar -------------------------------------------------------------

void formulaTests() {
  const int h[] = {15, 19, 29, 27, 41, 45, 51};
  const int v4[] = {3, 7, 17, 15, 25, 29, 35};
  const int v18[] = {3, 7, 17, 15, 26, 30, 36};
  for (int i = 0; i < 7; ++i) {
    check::record(playlistVisibleLines(h[i], 4) == v4[i], "vis nch=4", __FILE__, __LINE__, "h=" + std::to_string(h[i]));
    check::record(playlistVisibleLines(h[i], 18) == v18[i], "vis nch=18", __FILE__, __LINE__,
                  "h=" + std::to_string(h[i]));
  }
  CHECK_EQ(playlistVisibleLines(10, 4), 0);  // 10 - 4 - 8 < 3
  CHECK_EQ(playlistVisibleLines(41, 0), 29);  // no song: no meter rows

  // 39 lines at vis 17: maxS 22, trackH 15, thumb round(15*17/39) = 7.
  PlaylistBar b = playlistBar(17, 39, 0);
  CHECK_EQ(b.maxS, 22);
  CHECK_EQ(b.trackH, 15);
  CHECK_EQ(b.th, 7);
  CHECK_EQ(b.ty, 0);
  CHECK_EQ(playlistBar(17, 39, 11).ty, 4);
  CHECK_EQ(playlistBar(17, 39, 22).ty, 8);
  CHECK_EQ(playlistBar(17, 39, 99).ty, 8);  // clamped
  // Fits: the thumb fills the track.
  b = playlistBar(30, 20, 5);
  CHECK_EQ(b.maxS, 0);
  CHECK_EQ(b.th, b.trackH);
  CHECK_EQ(b.ty, 0);
  // The thumb is at least 2 cells.
  CHECK_EQ(playlistBar(5, 5000, 0).th, 2);
}

// --- snapshots -------------------------------------------------------------------

void snapshotTests() {
  for (const char* dir : {"4ch", "18ch"}) {
    const int nch = std::string(dir) == "4ch" ? 4 : 18;
    for (const Size& sz : kSizes) {
      const std::string ctx = std::string(dir) + " " + snapName(sz);
      const Screen file = loadSnapshot(dir, snapName(sz));
      auto s = seedSession();
      FrameModel m = makeModel(*s, sz.cols, sz.rows, nch);
      m.ui.focus = Focus::Playlist;
      const Rect r = plRect(m);
      CellGrid g(sz.cols, sz.rows);
      PlaylistPanel p;
      p.draw(g, r, m);

      const int vis = playlistVisibleLines(r.h, nch);
      const int card0 = r.y + 3 + vis;
      const int card1 = card0 + 6 + nowPlayingMeterRows(r.h, nch);  // exclusive
      for (int y = r.y; y < r.y + r.h; ++y) {
        if (y >= card0 && y < card1) continue;
        std::u32string got = row(g, y, r.x, r.x + r.w - 1);
        std::u32string want = file[static_cast<std::size_t>(y)].substr(static_cast<std::size_t>(r.x),
                                                                       static_cast<std::size_t>(r.w));
        if (y == r.y + 3 + 2) {  // line 2 of the playing entry: its length is a live value
          for (int k = r.w - 8; k <= r.w - 5; ++k) got[static_cast<std::size_t>(k)] = want[static_cast<std::size_t>(k)] = U'#';
        }
        check::record(got == want, "playlist row matches the snapshot", __FILE__, __LINE__,
                      ctx + " row " + std::to_string(y) + " got '" + utf8(got) + "' want '" + utf8(want) + "'");
      }
      // The playing entry shows the SongInfo duration.
      CHECK(row(g, r.y + 5, r.x + r.w - 8, r.x + r.w - 5) == decode("3:00"));
    }
  }
}

void colourTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);
  m.ui.focus = Focus::Playlist;
  const Rect r = plRect(m);
  CellGrid g(96, 32);
  PlaylistPanel p;
  p.draw(g, r, m);
  CHECK(g.get(0, 1).fg == pal::acc);                 // focused border
  CHECK(g.get(2, 2).bg == pal::acc);                  // active tab inverted
  CHECK(g.get(2, 2).fg == pal::bg);
  CHECK(g.get(12, 2).fg == pal::dim);                 // inactive tab
  CHECK(g.get(r.w - 8, 5).fg == pal::fav);            // fav star
  CHECK(g.get(r.w - 8, 7).fg == pal::faint);          // not a fav
  CHECK(g.get(5, 5).fg == pal::hi);                   // playing title
  CHECK(g.get(5, 7).fg == pal::fg);
  CHECK(g.get(3, 5).bg == pal::sel);                  // selected (first) entry
  CHECK(g.get(3, 6).bg == pal::sel);
  CHECK(g.get(3, 7).bg == pal::bg);
  CHECK(g.get(r.w - 2, 4).ch == U'▲');
  CHECK(g.get(r.w - 2, 4).fg == pal::dim);            // the list scrolls
  m.ui.focus = Focus::SongMap;
  CellGrid g2(96, 32);
  p.draw(g2, r, m);
  CHECK(g2.get(0, 1).fg == pal::line);
  // Paused playing entry.
  m.snap.paused = true;
  CellGrid g3(96, 32);
  p.draw(g3, r, m);
  CHECK(g3.get(2, 5).ch == U'=');
}

// --- hit tests -------------------------------------------------------------------

void hitTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);  // playlist {0,1,34,29}, vis 17, 39 lines
  const Rect r = plRect(m);
  PlaylistPanel p;
  auto hit = [&](int x, int y, int clicks = 1) { return p.hitTest(r, press(x, y, clicks), m); };

  // Tabs.
  CHECK(hit(2, 2).code == kPlTab && hit(2, 2).a == 0);
  CHECK(hit(9, 2).code == kPlTab && hit(9, 2).a == 0);
  CHECK(hit(10, 2).none());  // the gap
  CHECK(hit(11, 2).code == kPlTab && hit(11, 2).a == 1);
  CHECK(hit(20, 2).code == kPlTab);
  CHECK(hit(21, 2).none());
  CHECK(hit(1, 2).none());
  CHECK(hit(5, 3).none());  // divider
  // No / search hint at w = 34; it is hit-testable at w = 42.
  {
    FrameModel m2 = makeModel(*s, 44, 18, 4);
    const Rect r2 = plRect(m2);
    CHECK(r2.w == 44);
    const Action a = p.hitTest(r2, press(r2.w - 3, 2), m2);
    CHECK(a.code == kPlSearch);
    CHECK(p.hitTest(r2, press(r2.w - 10, 2), m2).code == kPlSearch);
    CHECK(p.hitTest(r2, press(r2.w - 11, 2), m2).none());
    CHECK(p.hitTest(r2, press(r2.w - 2, 2), m2).none());
  }

  // Entries: header row 4, entry 1 on rows 5-6, entry 2 on rows 7-8.
  CHECK(hit(5, 4).none());
  CHECK(hit(1, 5).none());
  CHECK(hit(2, 5).code == kPlSelect && hit(2, 5).a == 0);
  CHECK(hit(24, 5).code == kPlSelect);        // x + w - 10
  CHECK(hit(25, 5).none());
  CHECK(hit(26, 5).code == kPlFav && hit(26, 5).a == 0);  // w - 8
  CHECK(hit(27, 5).none());
  CHECK(hit(28, 5).code == kPlDelete && hit(28, 5).a == 0);  // w - 6
  CHECK(hit(29, 5).none());
  CHECK(hit(5, 7).code == kPlSelect && hit(5, 7).a == 1);
  CHECK(hit(5, 8).code == kPlSelect && hit(5, 8).a == 1);     // line 2 selects too
  CHECK(hit(26, 8).none());                                    // no star on line 2
  CHECK(hit(5, 7, 2).code == kPlPlay && hit(5, 7, 2).a == 1);  // double click plays
  CHECK(hit(5, 8, 2).code == kPlPlay);
  CHECK(hit(26, 5, 2).none());   // double-click on * / x must not repeat
  CHECK(hit(28, 5, 2).none());

  // Scrollbar: arrows at rows 4 and 20, track 5..19, thumb 7 tall at the top.
  CHECK(hit(32, 4).code == kPlScroll && hit(32, 4).a == -2);
  CHECK(hit(32, 20).code == kPlScroll && hit(32, 20).a == 2);
  CHECK(hit(32, 5).code == kPlThumb && hit(32, 5).capture);
  CHECK(hit(32, 11).code == kPlThumb);
  CHECK(hit(32, 12).code == kPlPage && hit(32, 12).a == 1);
  CHECK(hit(32, 19).code == kPlPage && hit(32, 19).a == 1);
  m.ui.pl_scroll = 11;  // thumb at ty 4..10 -> rows 9..15
  CHECK(hit(32, 8).code == kPlPage && hit(32, 8).a == -1);
  CHECK(hit(32, 9).code == kPlThumb);
  CHECK(hit(32, 15).code == kPlThumb);
  CHECK(hit(32, 16).code == kPlPage && hit(32, 16).a == 1);
  m.ui.pl_scroll = 0;

  // Wheel.
  MouseEvent w;
  w.kind = MK::WheelDown;
  w.x = 10;
  w.y = 10;
  CHECK(p.hitTest(r, w, m).code == kPlScroll && p.hitTest(r, w, m).a == 2);
  w.kind = MK::WheelUp;
  CHECK(p.hitTest(r, w, m).a == -2);
  w.x = 40;
  CHECK(p.hitTest(r, w, m).none());

  // Undo link only while pending.
  CHECK(hit(2, 27).none());
  s->remove(3);
  const int u0 = 2 + static_cast<int>(std::string("removed 1 · ").size()) - 1;  // · is 2 bytes
  CHECK(hit(u0 - 1, 28).none());
  CHECK(hit(u0, 28).code == kPlUndo);
  CHECK(hit(u0 + 5, 28).code == kPlUndo);
  CHECK(hit(u0 + 6, 28).none());
  CellGrid g(96, 32);
  p.draw(g, r, m);
  CHECK(row(g, 28, 2, 24) == decode("removed 1 · [u]ndo     "));
  CHECK(g.get(u0, 28).fg == pal::acc);
  s->undo();

  // Hit cells follow the drawn cells for the entry glyphs.
  CellGrid g2(96, 32);
  p.draw(g2, r, m);
  CHECK(g2.get(26, 5).ch == U'*' && g2.get(28, 5).ch == U'x');
}

void noListTests() {
  // vis == 0: no list, no scrollbar, no list hit areas; tabs still work.
  auto s = seedSession();
  FrameModel m = makeModel(*s, 80, 14, 4);
  const Rect r{0, 1, 42, 10};
  CHECK_EQ(playlistVisibleLines(r.h, 4), 0);
  PlaylistPanel p;
  for (int y = r.y; y < r.y + r.h; ++y) {
    for (int x = r.x; x < r.x + r.w; ++x) {
      const Action a = p.hitTest(r, press(x, y), m);
      if (y == 2) continue;
      check::record(a.none(), "nothing hit-testable without a list", __FILE__, __LINE__,
                    std::to_string(x) + "," + std::to_string(y));
    }
  }
  CHECK(p.hitTest(r, press(3, 2), m).code == kPlTab);
  MouseEvent w;
  w.kind = MK::WheelDown;
  w.x = 5;
  w.y = 5;
  CHECK(p.hitTest(r, w, m).none());
  CellGrid g(80, 14);
  p.draw(g, r, m);
  CHECK(g.get(r.w - 2, 4).ch != U'▲');
  CHECK(g.get(2, 4).ch != U'X');
}

// --- keys, fav / delete / undo -----------------------------------------------------

void keyTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);
  const Rect r = plRect(m);
  SessionCommands cmd(*s);
  PlaylistPanel p;
  UiState& ui = m.ui;

  // Down / up; the selection starts on the first entry.
  CHECK(p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd));
  CHECK(ui.pl_sel && *ui.pl_sel == 1);
  p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 2);
  p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 1);
  p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 0);  // clamps

  // Groups: -> first MOD (id 2), -> first S3M (id 11), -> stays; <- back.
  p.onKey(KeyEvent::of(K::Right), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 2);
  p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  p.onKey(KeyEvent::of(K::Right), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 11);
  p.onKey(KeyEvent::of(K::Right), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 11);
}

void keyGroupTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);
  const Rect r = plRect(m);
  SessionCommands cmd(*s);
  PlaylistPanel p;
  UiState& ui = m.ui;
  ui.pl_sel = 12;  // inside S3M
  p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 2u);  // first MOD
  p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 0u);  // first XM
  p.onKey(KeyEvent::of(K::Left), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 0u);

  // Enter plays the selection.
  ui.pl_sel = 5;
  p.onKey(KeyEvent::of(K::Enter), r, m, ui, cmd);
  CHECK(cmd.played.size() == 1 && cmd.played[0] == 5);
  CHECK(!p.onKey(ch(U'z'), r, m, ui, cmd));
}

void keepInViewTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 64, 22, 4);  // vis 7
  const Rect r = plRect(m);
  SessionCommands cmd(*s);
  PlaylistPanel p;
  UiState& ui = m.ui;
  CHECK_EQ(playlistVisibleLines(r.h, 4), 7);
  // Lines: XM hdr 0, e0 1-2, e1 3-4, MOD hdr 5, e2 6-7, e3 8-9 ...
  auto bottom = [&] { return ui.pl_scroll + 7; };
  for (int i = 0; i < 6; ++i) p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 6u);
  // Entry id 6 starts at line 5 + 1 + 2*4 = 14; both lines must be inside the window.
  const int first = 14;
  CHECK(ui.pl_scroll <= first && first + 2 <= bottom());
  // Going down never leaves the window and the last entry shows both lines.
  for (int i = 0; i < 30; ++i) p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 17u);
  CHECK_EQ(ui.pl_scroll, 39 - 7);  // maxS
  // And back up to the top: the header of the first group is visible again.
  for (int i = 0; i < 30; ++i) p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  CHECK_EQ(ui.pl_scroll, 0);

  // One step past the last visible line scrolls by exactly enough.
  ui.pl_scroll = 0;
  ui.pl_sel = 2;  // line 3 starts entry 1.. entry id 1 lines 3-4; id 2 lines 6-7
  p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  CHECK(*ui.pl_sel == 1);
  CHECK_EQ(ui.pl_scroll, 0);
  ui.pl_sel = 2;
  ui.pl_scroll = 0;  // window 0..6: entry 2 lines 6-7 is half hidden
  p.onKey(KeyEvent::of(K::Up), r, m, ui, cmd);
  ui.pl_sel = 1;
  p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  CHECK_EQ(ui.pl_scroll, 1);  // 6 + 2 - 7
}

void favDeleteUndoTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);
  const Rect r = plRect(m);
  SessionCommands cmd(*s);
  PlaylistPanel p;
  UiState& ui = m.ui;

  // f toggles and keeps the selection on the All tab.
  ui.pl_sel = 4;
  CHECK(!s->is_fav(4));
  p.onKey(ch(U'f'), r, m, ui, cmd);
  CHECK(s->is_fav(4));
  CHECK(*ui.pl_sel == 4);
  CHECK_EQ(s->counts().favs, 4u);

  // d removes the entry, selects the next one; u restores it and selects it.
  p.onKey(ch(U'd'), r, m, ui, cmd);
  CHECK(s->is_removed(4));
  CHECK_EQ(*ui.pl_sel, 5u);
  CHECK_EQ(s->undo_depth(), 1u);
  CHECK_EQ(s->playlist().size(), 17u);
  p.onKey(ch(U'u'), r, m, ui, cmd);
  CHECK(!s->is_removed(4));
  CHECK_EQ(*ui.pl_sel, 4u);
  CHECK_EQ(s->playlist()[4], 4u);  // old position
  CHECK_EQ(s->undo_depth(), 0u);
  p.onKey(ch(U'u'), r, m, ui, cmd);  // nothing to undo
  CHECK_EQ(*ui.pl_sel, 4u);

  // Two removals undo in reverse order, each to its old position.
  ui.pl_sel = 7;
  p.onKey(ch(U'd'), r, m, ui, cmd);
  ui.pl_sel = 3;
  p.onKey(ch(U'd'), r, m, ui, cmd);
  CHECK_EQ(s->undo_depth(), 2u);
  CellGrid g(96, 32);
  p.draw(g, r, m);
  CHECK(row(g, 28, 2, 13) == decode("removed 2 · "));
  p.onKey(ch(U'u'), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 3u);
  p.onKey(ch(U'u'), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 7u);
  CHECK_EQ(s->playlist().size(), 18u);

  // Deleting the last entry selects the previous one.
  ui.pl_sel = 17;
  p.onKey(ch(U'd'), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 16u);
  p.onKey(ch(U'u'), r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 17u);

  // Deleting the playing entry: the marker disappears, nothing else changes.
  ui.pl_sel = 0;
  p.onKey(ch(U'd'), r, m, ui, cmd);
  CHECK(s->playing() == 0u);  // playback is not touched
  CellGrid g2(96, 32);
  p.draw(g2, r, m);
  CHECK(row(g2, 5, 2, 2) != decode(">"));
  CHECK_EQ(*ui.pl_sel, 1u);
  p.onKey(ch(U'u'), r, m, ui, cmd);

  // Favourites tab: an unfavourited entry drops out, the selection moves on.
  Action tab;
  tab.kind = Action::Kind::Panel;
  tab.owner = PanelId::Playlist;
  tab.code = kPlTab;
  tab.a = 1;
  ui.pl_scroll = 5;
  p.apply(tab, r, m, ui, cmd);
  CHECK(s->tab() == PlaylistTab::Favs);
  CHECK_EQ(ui.pl_scroll, 0);
  CHECK_EQ(s->visible().size(), 4u);  // 0, 3, 4 (just favourited), 11
  ui.pl_sel = 3;
  p.onKey(ch(U'f'), r, m, ui, cmd);
  CHECK(!s->is_fav(3));
  CHECK_EQ(s->visible().size(), 3u);
  CHECK_EQ(*ui.pl_sel, 4u);  // next visible
  // The selection follows the id across a tab switch when it stays visible.
  tab.a = 0;
  p.apply(tab, r, m, ui, cmd);
  CHECK_EQ(*ui.pl_sel, 4u);
  // And clamps to the nearest visible entry when it does not.
  tab.a = 1;
  p.apply(tab, r, m, ui, cmd);
  ui.pl_sel = 3;  // not a favourite any more, between 0 and 4 in playlist order
  CellGrid g3(96, 32);
  p.draw(g3, r, m);
  CHECK(g3.get(3, 5 + 2 + 2).bg == pal::sel || g3.get(3, 5 + 2 + 0).bg == pal::sel);

  // Empty favourites tab and an empty playlist.
  for (TrackId id : std::vector<TrackId>(s->visible())) s->toggle_fav(id);
  CellGrid g4(96, 32);
  p.draw(g4, r, m);
  CHECK(row(g4, 5, 4, 30).substr(0, 27) == decode("no favourites yet · press f"));
  tab.a = 0;
  p.apply(tab, r, m, ui, cmd);
  for (TrackId id : std::vector<TrackId>(s->visible())) s->remove(id);
  CellGrid g5(96, 32);
  p.draw(g5, r, m);
  CHECK(row(g5, 5, 4, 17) == decode("playlist empty"));
  CHECK(row(g5, 1, 20, 32).find(U'0') != std::u32string::npos);  // "0 modules"
  CHECK(p.hitTest(r, press(5, 5), m).none());
  p.onKey(KeyEvent::of(K::Down), r, m, ui, cmd);
  p.onKey(KeyEvent::of(K::Enter), r, m, ui, cmd);
  CHECK(cmd.played.empty());
}

// --- mouse through the dispatcher -----------------------------------------------------

struct Rig {
  std::unique_ptr<Session> s = seedSession();
  FrameModel m;
  SessionCommands cmd{*s};
  Panels panels;
  InputDispatcher d;
  FrameLayout L;
  CellGrid g;
  TimePoint t0 = PlayerClock::now();

  Rig(int cols, int rows, int nch) : g(cols, rows) {
    m = makeModel(*s, cols, rows, nch);
    redraw();
  }
  void redraw() { drawFrame(g, m, L, panels); }
  bool mouse(MouseEvent e, std::chrono::milliseconds at) {
    InputContext c{m, L, m.ui, cmd, panels};
    const bool r = d.mouse(e, t0 + at, c);
    redraw();
    return r;
  }
  bool key(KeyEvent e) {
    InputContext c{m, L, m.ui, cmd, panels};
    const bool r = d.key(e, c);
    redraw();
    return r;
  }
};

void mouseTests() {
  {  // Click selects and focuses; a second click on the same cell within 350 ms plays.
    Rig rig(96, 32, 4);
    rig.m.ui.focus = Focus::SongMap;
    rig.mouse(press(6, 7), 0ms);
    CHECK(rig.m.ui.focus == Focus::Playlist);
    CHECK(rig.m.ui.pl_sel && *rig.m.ui.pl_sel == 1);
    CHECK(rig.cmd.played.empty());
    rig.mouse(press(6, 7), 349ms);
    CHECK(rig.cmd.played.size() == 1 && rig.cmd.played[0] == 1);
  }
  {  // 351 ms: two selects.
    Rig rig(96, 32, 4);
    rig.mouse(press(6, 7), 0ms);
    rig.mouse(press(6, 7), 351ms);
    CHECK(rig.cmd.played.empty());
    CHECK(*rig.m.ui.pl_sel == 1);
  }
  {  // A different cell: select.
    Rig rig(96, 32, 4);
    rig.mouse(press(6, 7), 0ms);
    rig.mouse(press(7, 7), 100ms);
    CHECK(rig.cmd.played.empty());
  }
  {  // Star, x, tabs, scroll arrows, paging, undo.
    Rig rig(96, 32, 4);
    rig.mouse(press(26, 7), 0ms);  // star of entry 1 (id 1)
    CHECK(rig.s->is_fav(1));
    rig.mouse(press(28, 7), 1000ms);  // x
    CHECK(rig.s->is_removed(1));
    CHECK_EQ(*rig.m.ui.pl_sel, 0u);  // the selection (the first entry) is untouched
  }
  {
    Rig rig(96, 32, 4);
    rig.mouse(press(32, 20), 0ms);  // down arrow
    CHECK_EQ(rig.m.ui.pl_scroll, 2);
    rig.mouse(press(32, 4), 1000ms);  // up arrow
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
    rig.mouse(press(32, 19), 2000ms);  // track below the thumb: page
    CHECK_EQ(rig.m.ui.pl_scroll, 17);
    rig.mouse(press(32, 19), 3000ms);  // clamps at maxS
    CHECK_EQ(rig.m.ui.pl_scroll, 22);
    rig.mouse(press(32, 5), 4000ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 5);
    MouseEvent w;
    w.kind = MK::WheelDown;
    w.x = 8;
    w.y = 10;
    rig.mouse(w, 5000ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 7);
    w.kind = MK::WheelUp;
    rig.mouse(w, 5001ms);
    rig.mouse(w, 5002ms);
    rig.mouse(w, 5003ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 1);
    rig.mouse(w, 5004ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
  }
  {  // Thumb drag.
    Rig rig(96, 32, 4);
    rig.mouse(press(32, 6), 0ms);  // on the thumb (rows 5..11)
    CHECK(rig.m.ui.drag.owner == PanelId::Playlist && rig.m.ui.drag.kind == kPlThumb);
    MouseEvent d;
    d.kind = MK::Drag;
    d.x = 32;
    d.y = 6 + 10;
    rig.mouse(d, 10ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 22);  // thumb at the bottom of the track
    d.y = 6 + 4;
    rig.mouse(d, 20ms);
    CHECK(rig.m.ui.pl_scroll > 0 && rig.m.ui.pl_scroll < 22);
    d.y = 0;  // beyond the top clamps
    rig.mouse(d, 30ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
    d.y = 1;  // still above the track: absolute mapping, no drift
    rig.mouse(d, 35ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
    MouseEvent up;
    up.kind = MK::Release;
    up.x = 32;
    up.y = 0;
    rig.mouse(up, 40ms);
    CHECK(!rig.m.ui.drag.active());
  }
  {  // Thumb drag with no room for the thumb to travel (vis 3): pointer maps proportionally.
    Rig rig(44, 18, 4);
    const Rect pr = rig.L.layout.playlist;
    const int sx = pr.x + pr.w - 2, top = pr.y + 3;
    rig.mouse(press(sx, top + 1), 0ms);
    CHECK(rig.m.ui.drag.owner == PanelId::Playlist && rig.m.ui.drag.kind == kPlThumb);
    MouseEvent d;
    d.kind = MK::Drag;
    d.x = sx;
    d.y = top + 2;
    rig.mouse(d, 10ms);
    const int bottom = rig.m.ui.pl_scroll;
    CHECK(bottom > 0);
    d.y = top;
    rig.mouse(d, 20ms);
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
    d.y = top + 1;
    rig.mouse(d, 30ms);
    CHECK(rig.m.ui.pl_scroll > 0 && rig.m.ui.pl_scroll < bottom);
  }
  {  // Undo link and the search hint.
    Rig rig(96, 32, 4);
    rig.s->remove(5);
    rig.redraw();
    rig.mouse(press(14, 28), 0ms);
    CHECK(!rig.s->is_removed(5));
    CHECK_EQ(*rig.m.ui.pl_sel, 5u);
    Rig wide(44, 18, 4);
    wide.mouse(press(41, 2), 0ms);
    CHECK(wide.m.ui.search_editing);
    CHECK(wide.m.ui.focus == Focus::Playlist);
  }
  {  // Tab click.
    Rig rig(96, 32, 4);
    rig.m.ui.pl_scroll = 4;
    rig.mouse(press(12, 2), 0ms);
    CHECK(rig.s->tab() == PlaylistTab::Favs);
    CHECK_EQ(rig.m.ui.pl_scroll, 0);
    CellGrid& g = rig.g;
    CHECK(g.get(12, 2).bg == pal::acc);
  }
  {  // Keys through the dispatcher reach the playlist; Enter plays.
    Rig rig(96, 32, 4);
    rig.key(KeyEvent::of(K::Down));
    rig.key(KeyEvent::of(K::Enter));
    CHECK(rig.cmd.played.size() == 1 && rig.cmd.played[0] == 1);
  }
}

// --- search line --------------------------------------------------------------------

void searchTests() {
  auto s = seedSession();
  FrameModel m = makeModel(*s, 96, 32, 4);
  const Rect r = plRect(m);
  PlaylistPanel p;
  // Editing: "/" at x+2, the input from x+4, "N of T" right-aligned to w-3.
  s->set_filter([](const Track& t) { return t.title.find("Jester") != std::string::npos || t.artist == "Jester"; });
  m.ui.search_editing = true;
  m.ui.search.set("jes");
  m.ui.search_query = "jes";
  CellGrid g(96, 32);
  p.draw(g, r, m);
  CHECK(row(g, 2, 2, 5) == decode("/ je"));
  CHECK(row(g, 2, 4, 6) == decode("jes"));
  CHECK(row(g, 2, 25, 31) == decode("3 of 18"));
  CHECK(g.get(2, 2).fg == pal::acc);
  CHECK(row(g, 28, 2, 23) == decode("enter keep · esc clear"));
  // Kept filter: tab counts are filtered, the hint slot shows the query.
  m.ui.search_editing = false;
  CellGrid g2(96, 32);
  p.draw(g2, r, m);
  CHECK(row(g2, 2, 2, 9) == decode(" all 3  "));
  CHECK(utf8(row(g2, 2, 10, 21)).find("favs 1") != std::string::npos);
  // w = 34: tabs end at 21, free = 31 - 23 + 1 = 9 cells.
  CHECK(g2.get(31, 2).ch == U's');
  CHECK(g2.get(31, 2).fg == pal::acc);
  CHECK(row(g2, 2, 27, 31) == decode("/ jes"));
  m.ui.search_query = "a very long query indeed";
  CellGrid g3(96, 32);
  p.draw(g3, r, m);
  CHECK(g3.get(22, 2).ch == U'/');
  CHECK(g3.get(31, 2).ch == U'…');
  // Fewer than 3 free cells: just "/".
  FrameModel narrow = makeModel(*s, 64, 22, 4);  // w = 30: tabs end at 21, free = 27 - 23 + 1 = 5
  narrow.ui.search_query = "x";
  CHECK(p.hitTest(plRect(narrow), press(27, 2), narrow).code == kPlSearch);
  const Rect tiny{0, 1, 24, 15};
  CellGrid g4(30, 22);
  narrow.ui.search_query = "abc";
  p.draw(g4, tiny, narrow);
  CHECK(g4.get(21, 2).ch == U'/');
  CHECK(g4.get(20, 2).ch != U'/');
  // No matches.
  s->set_filter([](const Track&) { return false; });
  m.ui.search_query = "zzz";
  CellGrid g5(96, 32);
  p.draw(g5, r, m);
  CHECK(row(g5, 5, 4, 26) == decode("no matches · esc clears"));
  CHECK(row(g5, 2, 2, 9) == decode(" all 0  "));
  // Editing while empty text and no filter: counts equal totals.
  s->set_filter(nullptr);
  m.ui.search_editing = true;
  m.ui.search.set("");
  m.ui.search_query.clear();
  CellGrid g6(96, 32);
  p.draw(g6, r, m);
  CHECK(row(g6, 2, 24, 31) == decode("18 of 18"));
  // While editing nothing on the tabs row is clickable.
  CHECK(p.hitTest(r, press(3, 2), m).none());
  // With a pending undo the footer is the undo line even while editing.
  s->remove(2);
  CellGrid g7(96, 32);
  p.draw(g7, r, m);
  CHECK(row(g7, 28, 2, 8) == decode("removed"));
}

}  // namespace

int main() {
  flattenTests();
  formulaTests();
  snapshotTests();
  colourTests();
  hitTests();
  noListTests();
  keyTests();
  keyGroupTests();
  keepInViewTests();
  favDeleteUndoTests();
  mouseTests();
  searchTests();
  return check::report();
}
