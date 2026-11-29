// Now-playing card (2.2): size helpers, the static rows against the snapshots at
// all seven sizes for 4ch and 18ch, meter bars, strip glyphs and labels, the
// note and drum text. Needs no song: SongInfo is built by hand and LiveTracker
// is driven through update() with synthetic snapshots.

#include <cmath>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"
#include "ui/live_tracker.hpp"
#include "ui/palette.hpp"
#include "ui/panels/now_playing.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

using Screen = std::vector<std::u32string>;

std::u32string decode(const std::string& s) {
  std::u32string out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(decodeUtf8(s, i));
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

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

std::string snapName(const Size& sz) {
  return std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
}

std::u32string row(const CellGrid& g, int y, int x0, int x1) {
  std::u32string s;
  for (int x = x0; x <= x1; ++x) s.push_back(g.get(x, y).ch);
  return s;
}

std::u32string sub(const Screen& s, int y, int x0, int x1) { return s[y].substr(x0, x1 - x0 + 1); }

std::shared_ptr<SongInfo> makeSong(int nch, double duration, const std::string& artist = "dubmood") {
  auto s = std::make_shared<SongInfo>();
  s->title = "Cydonian Sky";
  s->artist = artist;
  s->type = "xm";
  s->nch = nch;
  s->nins = 8;
  s->npat = 1;
  s->norders = 16;
  s->duration_s = duration;
  s->family = FxFamily::ModXm;
  s->ch_ins.assign(static_cast<std::size_t>(nch), 0);
  return s;
}

// Frame model with a LiveTracker whose levels/notes/instruments are set through
// update(): one pattern row with the given notes, vu_mono = the given levels.
struct Rig {
  std::shared_ptr<SongInfo> song;
  LiveTracker live;
  FrameModel m;

  Rig(int nch, double duration, double pos, const std::vector<float>& lev = {}, const std::vector<int>& note = {},
      const std::vector<int>& ins = {}) {
    song = makeSong(nch, duration);
    Pattern pat;
    pat.rows = 1;
    pat.cells.resize(static_cast<std::size_t>(nch));
    for (int c = 0; c < nch; ++c) {
      auto& cell = pat.cells[static_cast<std::size_t>(c)];
      if (c < static_cast<int>(note.size())) cell.note = static_cast<std::uint8_t>(note[static_cast<std::size_t>(c)]);
      if (c < static_cast<int>(ins.size())) cell.ins = static_cast<std::uint8_t>(ins[static_cast<std::size_t>(c)]);
    }
    song->patterns.push_back(std::move(pat));

    Snapshot& s = m.snap;
    s.has_song = true;
    s.has_frame = true;
    s.song_generation = 1;
    s.nch = nch;
    s.frame.generation = 1;
    s.frame.nch = nch;
    s.frame.order = 6;
    s.frame.tempo = 125;
    s.frame.speed = 10;
    s.frame.pos_s = pos;
    for (int c = 0; c < nch && c < static_cast<int>(lev.size()); ++c) s.frame.vu_mono[static_cast<std::size_t>(c)] = lev[static_cast<std::size_t>(c)];
    RowEvent ev;
    ev.generation = 1;
    ev.pattern = 0;
    ev.row = 0;
    s.rows.push_back(ev);
    m.song = song;
    live.update(s, m.song, TimePoint{});
    m.live = &live;
  }
};

CellGrid draw(const Rig& r, int w, int meterRows, int y = 0) {
  CellGrid g(w, y + 6 + meterRows + 2);
  drawNowPlaying(g, Rect{0, y, w, 6 + meterRows}, r.m);
  return g;
}

int countCh(const CellGrid& g, int y, int x0, int x1, char32_t ch) {
  int n = 0;
  for (int x = x0; x <= x1; ++x) n += g.get(x, y).ch == ch;
  return n;
}

void sizeTests() {
  const int nchs[] = {4, 6, 7, 18};
  const int want31[] = {0, 0, 0, 0}, want32[] = {4, 6, 3, 3};
  for (int i = 0; i < 4; ++i) {
    CHECK_EQ(nowPlayingMeterRows(31, nchs[i]), want31[i]);
    CHECK_EQ(nowPlayingMeterRows(32, nchs[i]), want32[i]);
    CHECK_EQ(nowPlayingCardHeight(31, nchs[i]), 8);
    CHECK_EQ(nowPlayingCardHeight(32, nchs[i]), 8 + want32[i]);
  }
}

void snapshotTests() {
  for (const char* dir : {"4ch", "18ch"}) {
    const int nch = std::string(dir) == "4ch" ? 4 : 18;
    const bool four = nch == 4;
    const double dur = four ? 204 : 180, tpos = four ? 78 : 67;
    for (const Size& sz : kSizes) {
      const std::string ctx = std::string(dir) + " " + snapName(sz);
      const Screen file = loadSnapshot(dir, snapName(sz));
      const Layout lay = computeLayout(sz.cols, sz.rows, four ? 4 : 7);
      const int w = lay.playlist.w;
      const int mrows = nowPlayingMeterRows(lay.playlist.h, nch);

      // The divider is the row above "NOW PLAYING".
      int top = -1;
      for (int y = 1; y < static_cast<int>(file.size()); ++y)
        if (sub(file, y, 2, 12) == decode("NOW PLAYING")) top = y - 1;
      check::record(top > 0, "NOW PLAYING found", __FILE__, __LINE__, ctx);
      if (top <= 0) continue;
      check::record(mrows == (sz.rows >= 32 && lay.playlist.h >= 32 ? (four ? 4 : 3) : 0), "meter rows", __FILE__,
                    __LINE__, ctx);

      const int bw = w - 4;
      int filled = 0;
      for (int x = 2; x < 2 + bw; ++x) filled += file[top + 4][x] == U'━';

      // Progress row: position chosen to give the snapshot's filled count.
      const Rig ra(nch, dur, (filled + 0.5) / bw * dur);
      CellGrid ga = draw(ra, w, mrows);
      for (int y : {0, 1, 2, 3, 4}) {
        check::record(row(ga, y, 1, w - 2) == sub(file, top + y, 1, w - 2), "card row", __FILE__, __LINE__,
                      ctx + " row " + std::to_string(y));
      }
      CHECK_EQ(countCh(ga, 4, 2, 1 + bw, U'━'), filled);
      CHECK(ga.get(2, 4).fg == (filled > 0 ? pal::acc : pal::faint));
      CHECK(ga.get(1 + bw, 4).fg == pal::faint);
      CHECK(ga.get(1, 4).ch == U' ');
      CHECK(ga.get(2 + bw, 4).ch == U' ');

      // Time and order row.
      const Rig rb(nch, dur, tpos);
      CellGrid gb = draw(rb, w, mrows);
      check::record(row(gb, 5, 1, w - 2) == sub(file, top + 5, 1, w - 2), "time row", __FILE__, __LINE__, ctx);
      CHECK(gb.get(2, 5).fg == pal::fg);
      CHECK(gb.get(w - 3, 5).fg == pal::dim);

      // Meters (structure only: levels are live values).
      if (four) {
        for (int c = 0; c < mrows; ++c) {
          const int y = top + 6 + c;
          check::record(row(gb, 6 + c, 1, 6) == sub(file, y, 1, 6), "chNN label", __FILE__, __LINE__, ctx);
          for (int x = 7; x <= 26; ++x) {
            const char32_t f = file[y][x];
            check::record(f == U'█' || f == U'░', "snapshot bar glyph", __FILE__, __LINE__, ctx);
          }
          CHECK_EQ(countCh(gb, 6 + c, 7, 26, U'░'), 20);
          CHECK(row(gb, 6 + c, 27, 28) == decode("  "));
        }
      } else if (mrows == 3) {
        check::record(row(gb, 8, 1, w - 2) == sub(file, top + 8, 1, w - 2), "strip labels", __FILE__, __LINE__, ctx);
        for (int x = 1; x <= w - 2; ++x) {
          check::record((gb.get(x, 7).ch == U' ') == (file[top + 7][x] == U' '), "strip lower gaps", __FILE__,
                        __LINE__, ctx);
          check::record(gb.get(x, 6).ch == U' ', "strip upper blank at lev 0", __FILE__, __LINE__, ctx);
        }
      } else {
        // No meter rows: nothing below the time row.
        CHECK_EQ(gb.height(), 8);
        CHECK(row(gb, 6, 0, w - 1) == std::u32string(static_cast<std::size_t>(w), U' '));
      }
    }
  }
}

void metaTests() {
  for (int w : {30, 34, 42, 44}) {
    for (int nch : {4, 18}) {
      Rig r(nch, 180, 10);
      CellGrid g = draw(r, w, 0);
      std::string full = "dubmood · xm · " + std::to_string(nch) + " ch · 125 bpm";
      std::u32string want = decode(full);
      if (static_cast<int>(want.size()) > w - 4) {
        want.resize(static_cast<std::size_t>(w - 4));
        want.back() = U'…';
      }
      CHECK(row(g, 3, 2, 1 + static_cast<int>(want.size())) == want);
      CHECK(g.get(2 + static_cast<int>(want.size()), 3).ch == U' ');
    }
  }
  {
    Rig r(4, 180, 10);
    CellGrid g = draw(r, 30, 0);
    CHECK(row(g, 3, 2, 27) == decode("dubmood · xm · 4 ch · 125…"));
    Rig r2(18, 180, 10);
    CHECK(row(draw(r2, 30, 0), 3, 2, 27) == decode("dubmood · xm · 18 ch · 12…"));
  }
  {  // Empty artist: the leading "artist · " is dropped.
    Rig r(4, 180, 10);
    r.song->artist.clear();
    CellGrid g = draw(r, 44, 0);
    CHECK(row(g, 3, 2, 20) == decode("xm · 4 ch · 125 bpm"));
    CHECK(g.get(21, 3).ch == U' ');
  }
}

void guardTests() {
  {  // No song: only the divider and NOW PLAYING.
    FrameModel m;
    CellGrid g(30, 10);
    drawNowPlaying(g, Rect{0, 1, 30, 6}, m);
    CHECK(row(g, 1, 1, 28) == std::u32string(28, U'─'));
    CHECK(row(g, 2, 2, 12) == decode("NOW PLAYING"));
    for (int y = 3; y < 10; ++y) CHECK(row(g, y, 0, 29) == std::u32string(30, U' '));
  }
  {  // Zero duration: p = 0, no crash.
    Rig r(4, 0, 50);
    CellGrid g = draw(r, 30, 0);
    CHECK_EQ(countCh(g, 4, 2, 27, U'━'), 0);
    CHECK_EQ(countCh(g, 4, 2, 27, U'─'), 26);
  }
  {  // Position beyond the end: clamped to the bar.
    Rig r(4, 10, 500);
    CellGrid g = draw(r, 30, 0);
    CHECK_EQ(countCh(g, 4, 2, 27, U'━'), 26);
  }
  {  // More channels than columns, strip mode: nothing beyond the inner edge.
    std::vector<float> lev(40, 1.0f);
    Rig r(40, 180, 10, lev, {}, {});
    CellGrid g = draw(r, 30, 3);
    for (int y = 6; y <= 8; ++y) {
      CHECK(g.get(0, y).ch == U' ');
      CHECK(g.get(28, y).ch == U' ');
      CHECK(g.get(29, y).ch == U' ');
    }
    CHECK(g.get(27, 6).ch == U'█');  // channel 26 (cwid 1)
    CHECK(row(g, 8, 2, 2) == decode("1"));
    CHECK(row(g, 8, 26, 27) == decode("25"));
  }
  {  // Tiny width: no crash, no write outside.
    Rig r(18, 180, 10, std::vector<float>(18, 1.0f));
    CellGrid g = draw(r, 5, 3);
    CHECK(g.get(0, 6).ch == U' ');
    CHECK(g.get(4, 6).ch == U' ');
  }
}

void meterTests() {
  const Rgb c1 = insColor(1);
  {  // Bars: lev 0, 0.25, 1.0 give 0, 5, 20 filled cells.
    Rig r(4, 180, 10, {0.0f, 0.25f, 1.0f, 0.5f}, {}, {1, 2, 3, 4});
    CellGrid g = draw(r, 40, 4);
    CHECK_EQ(countCh(g, 6, 7, 26, U'█'), 0);
    CHECK_EQ(countCh(g, 6, 7, 26, U'░'), 20);
    CHECK_EQ(countCh(g, 7, 7, 26, U'█'), 5);
    CHECK_EQ(countCh(g, 8, 7, 26, U'█'), 20);
    CHECK_EQ(countCh(g, 9, 7, 26, U'█'), 10);
    CHECK(g.get(7, 7).fg == fade(c1 == insColor(2) ? c1 : insColor(2), 0.5 + 0.25 / 2));
    CHECK(g.get(12, 7).fg == pal::line);
    CHECK(g.get(7, 8).fg == fade(insColor(3), 1.0));
    CHECK(row(g, 7, 2, 5) == decode("ch02"));
    CHECK(g.get(2, 7).fg == pal::dim);
  }
  {  // Bar width is min(20, w-16).
    Rig r(4, 180, 10, {1.0f, 0, 0, 0}, {}, {1, 1, 1, 1});
    CellGrid g = draw(r, 30, 4);
    CHECK_EQ(countCh(g, 6, 7, 29, U'█'), 14);
    CHECK(g.get(21, 6).ch == U' ');
  }
  {  // Instrument colour falls back to the analysis' channel instrument.
    Rig r(4, 180, 10, {1.0f, 0, 0, 0});
    r.song->ch_ins = {3, 0, 0, 0};
    CellGrid g = draw(r, 40, 4);
    CHECK(g.get(7, 6).fg == fade(insColor(3), 1.0));
  }
  {  // Notes: shown only for lev > 0.03, drums as "hit".
    Rig r(4, 180, 10, {0.5f, 0.5f, 0.02f, 0.0f}, {58, 1, 58, 58}, {1, 2, 1, 1});
    r.song->drums = {2};
    CellGrid g = draw(r, 40, 4);
    CHECK(row(g, 6, 29, 31) == decode("A-4"));
    CHECK(g.get(29, 6).fg == insColor(1));
    CHECK(row(g, 7, 29, 31) == decode("hit"));
    CHECK(row(g, 8, 29, 31) == decode("   "));
    CHECK(row(g, 9, 29, 31) == decode("   "));
    CellGrid g2 = draw(r, 34, 4);  // note column is min(29, w-7)
    CHECK(row(g2, 6, 27, 29) == decode("A-4"));
  }
}

void stripTests() {
  // hp = round(lev*16): upper row SB[clamp(hp-8,0,8)], lower row SB[clamp(hp,0,8)] or the line-coloured floor.
  const std::u32string sb = U" ▁▂▃▄▅▆▇█";
  struct Case {
    int hp;
    char32_t up, lo;
  };
  const Case cases[] = {{0, U' ', U'▁'}, {4, U' ', U'▄'}, {8, U' ', U'█'}, {12, U'▄', U'█'}, {16, U'█', U'█'}};
  for (const Case& cs : cases) {
    Rig r(7, 180, 10, std::vector<float>(7, static_cast<float>(cs.hp) / 16.0f), {}, std::vector<int>(7, 2));
    CellGrid g = draw(r, 42, 3);
    // nch 7, w 42: cwid 3 -> two columns per channel.
    CHECK(g.get(2, 6).ch == cs.up);
    CHECK(g.get(3, 6).ch == cs.up);
    CHECK(g.get(4, 6).ch == U' ');
    CHECK(g.get(2, 7).ch == cs.lo);
    CHECK(g.get(3, 7).ch == cs.lo);
    CHECK(g.get(4, 7).ch == U' ');
    CHECK(g.get(2, 7).fg == (cs.hp > 0 ? fade(insColor(2), 0.5 + (cs.hp / 16.0) / 2) : pal::line));
    if (cs.up != U' ') CHECK(g.get(2, 6).fg == fade(insColor(2), 0.5 + (cs.hp / 16.0) / 2));
    CHECK(sb.find(cs.up) != std::u32string::npos);
  }
  {  // cwid for nch 7/18/40 at w 42/34/30.
    Rig r7(7, 180, 10, std::vector<float>(7, 1.0f));
    CellGrid g7 = draw(r7, 42, 3);  // cwid 3: channel 2 starts at x = 5
    CHECK(g7.get(5, 7).ch == U'█' && g7.get(6, 7).ch == U'█' && g7.get(7, 7).ch == U' ');
    CHECK(row(g7, 8, 2, 2) == decode("1"));
    CHECK(row(g7, 8, 14, 14) == decode("5"));
    CHECK(row(g7, 8, 20, 20) == decode("7"));

    Rig r18(18, 180, 10, std::vector<float>(18, 1.0f));
    CellGrid g18 = draw(r18, 34, 3);  // (34-4)/18 = 1: no gaps
    CHECK(row(g18, 7, 2, 19) == std::u32string(18, U'█'));
    CellGrid g18b = draw(r18, 42, 3);  // 38/18 = 2: one gap column
    CHECK(g18b.get(2, 7).ch == U'█' && g18b.get(3, 7).ch == U' ' && g18b.get(4, 7).ch == U'█');

    Rig r40(40, 180, 10, std::vector<float>(40, 1.0f));
    CellGrid g40 = draw(r40, 30, 3);  // clamped to 1: cells x = 2..27
    CHECK(row(g40, 7, 2, 27) == std::u32string(26, U'█'));
  }
  {  // Label positions.
    Rig r18(18, 180, 10);
    CHECK(row(draw(r18, 42, 3), 8, 2, 37) == decode("1       5         10        15    18"));
    CHECK(row(draw(r18, 42, 3), 8, 1, 1) == decode(" "));
    Rig r16(16, 180, 10);
    // 16 channels: the last label sits right after "15" (labels may touch).
    CHECK(row(draw(r16, 42, 3), 8, 2, 33) == decode("1       5         10        1516"));
  }
}

void noteNameTests() {
  Rig r(4, 180, 10, {1, 1, 1, 1}, {1, 58, 120, 13}, {1, 1, 1, 1});
  CellGrid g = draw(r, 40, 4);
  CHECK(row(g, 6, 29, 31) == decode("C-0"));
  CHECK(row(g, 7, 29, 31) == decode("A-4"));
  CHECK(row(g, 8, 29, 31) == decode("B-9"));
  CHECK(row(g, 9, 29, 31) == decode("C-1"));
}

}  // namespace

int main() {
  sizeTests();
  snapshotTests();
  metaTests();
  guardTests();
  meterTests();
  stripTests();
  noteNameTests();
  return check::report();
}
