// Pulse panel (plan 5.2): helpers and drawing on synthetic models. Needs no song.

#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/panels/pulse.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

std::string rowStr(const CellGrid& g, int y, int x0, int x1) {
  std::string s;
  for (int x = x0; x < x1; ++x) appendUtf8(s, g.get(x, y).ch);
  return s;
}

FrameModel model(int row, int speed, double tempo, int pat_rows, std::vector<int> drums) {
  FrameModel m;
  m.snap.has_song = true;
  m.snap.has_frame = true;
  m.snap.frame.row = row;
  m.snap.frame.speed = speed;
  m.snap.frame.tempo = tempo;
  m.snap.frame.pattern = 0;
  auto s = std::make_shared<SongInfo>();
  s->patterns.resize(1);
  s->patterns[0].rows = pat_rows;
  s->drums = std::move(drums);
  m.song = s;
  return m;
}

// Draws into a grid with a sentinel everywhere and checks nothing outside r changed.
CellGrid drawIn(const FrameModel& m, const Rect& r, int gw = 200, int gh = 60) {
  CellGrid g(gw, gh);
  g.fill(0, 0, gw, gh, U'#');
  g.fill(r.x, r.y, r.w, r.h, U' ');
  PulsePanel{}.draw(g, r, m);
  for (int y = 0; y < gh; ++y)
    for (int x = 0; x < gw; ++x) {
      const bool inside = x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
      if (!inside) CHECK(g.get(x, y).ch == U'#');
    }
  return g;
}

}  // namespace

int main() {
  CHECK_EQ(pulse::rowText(0x0B, 64), std::string("bar 1/4  beat 3/4  row 0B"));
  CHECK_EQ(pulse::rowText(0x10, 64), std::string("bar 2/4  beat 1/4  row 10"));
  CHECK_EQ(pulse::rowText(0x3F, 64), std::string("bar 4/4  beat 4/4  row 3F"));
  CHECK_EQ(pulse::rowText(0x50, 128), std::string("bar 6/8  beat 1/4  row 50"));
  CHECK_EQ(pulse::rowText(0, 8), std::string("bar 1/1  beat 1/4  row 00"));

  CHECK_EQ(pulse::blockWidth(40), 8);
  CHECK_EQ(pulse::blockWidth(58), 12);
  CHECK_EQ(pulse::blockWidth(78), 17);
  CHECK_EQ(pulse::blockWidth(10), 3);

  CHECK_EQ(pulse::tickBar(10, 0, 100), std::string("█░░░░░░░░░"));
  CHECK_EQ(pulse::tickBar(10, 9, 100), std::string("██████████"));
  CHECK_EQ(pulse::tickBar(0, 0, 100), std::string());
  CHECK_EQ(pulse::tickBar(40, 3, 32).size(), std::size_t(32 * 3));  // clipped to the 32 cells of a w40 box

  CHECK(pulse::showRightLabel(35));
  CHECK(!pulse::showRightLabel(34));
  CHECK_EQ(pulse::rightLabel(125.0, 10), std::string("125 bpm · spd 10"));
  CHECK_EQ(pulse::rightLabel(124.6, 6), std::string("125 bpm · spd 6"));
  CHECK(pulse::hasDrumRow(12));
  CHECK(!pulse::hasDrumRow(11));
  CHECK_EQ(pulse::drumsThatFit(40, 4), 4);
  CHECK_EQ(pulse::drumsThatFit(40, 5), 5);
  CHECK_EQ(pulse::drumsThatFit(39, 5), 4);
  CHECK_EQ(pulse::drumsThatFit(16, 4), 2);
  CHECK_EQ(pulse::drumsThatFit(20, 4), 2);
  CHECK_EQ(pulse::drumsThatFit(8, 4), 1);
  CHECK_EQ(pulse::drumsThatFit(7, 4), 0);

  // T0 4ch: (82,38,40,14).
  {
    const Rect r{82, 38, 40, 14};
    const FrameModel m = model(0x0B, 10, 125, 64, {5, 6, 7});
    const CellGrid g = drawIn(m, r);
    CHECK_EQ(rowStr(g, 38, 82, 122), std::string("┌─ Pulse ─────────── 125 bpm · spd 10 ─┐"));
    CHECK_EQ(rowStr(g, 40, 84, 109), std::string("bar 1/4  beat 3/4  row 0B"));
    CHECK_EQ(rowStr(g, 42, 84, 121), std::string("░░░░░░░░ ░░░░░░░░ ████████ ░░░░░░░░  "));
    CHECK_EQ(rowStr(g, 46, 84, 99), std::string("tick █░░░░░░░░░"));
    CHECK_EQ(rowStr(g, 48, 84, 112), std::string("05 ··   06 ··   07 ··       "));
  }
  // Tick bar clipped at the border: speed 31 in a 30-wide box (22 cells fit).
  {
    const Rect r{82, 38, 30, 14};
    const CellGrid g = drawIn(model(0, 31, 125, 64, {}), r);
    CHECK_EQ(rowStr(g, 46, 82 + 7, 82 + 29), pulse::tickBar(31, 0, 22));
    CHECK(g.get(82 + 30 - 1, 46).ch == U'│');
  }
  // No right label at w=34; label at w=35.
  {
    const CellGrid g = drawIn(model(0, 6, 125, 64, {}), Rect{0, 0, 34, 14});
    CHECK(rowStr(g, 0, 0, 34).find("bpm") == std::string::npos);
    const CellGrid g2 = drawIn(model(0, 6, 125, 64, {}), Rect{0, 0, 35, 14});
    CHECK(rowStr(g2, 0, 0, 35).find("125 bpm") != std::string::npos);
  }
  // Drum row: present at h=12, absent at h=11.
  {
    const FrameModel m = model(0, 6, 125, 64, {5});
    CHECK_EQ(rowStr(drawIn(m, Rect{0, 0, 40, 12}), 10, 2, 7), std::string("05 ··"));
    CHECK_EQ(rowStr(drawIn(m, Rect{0, 0, 40, 11}), 10, 2, 7), std::string("─────"));
  }
  // Drums that do not fit are dropped, never drawn over the border.
  {
    const FrameModel m = model(0, 6, 125, 64, {1, 2, 3, 4, 5, 6});
    const CellGrid g = drawIn(m, Rect{5, 3, 22, 14});  // 22 wide: inner width 18 -> 2 drums
    CHECK_EQ(rowStr(g, 13, 7, 12), std::string("01 ··"));
    CHECK_EQ(rowStr(g, 13, 15, 20), std::string("02 ··"));
    CHECK(g.get(5 + 22 - 1, 13).ch == U'│');
    CHECK(g.get(5 + 22 - 2, 13).ch == U' ');
  }
  // Every speed stays inside the border.
  for (int sp = 1; sp <= 31; ++sp) {
    const CellGrid g = drawIn(model(5, sp, 125, 64, {5, 6, 7, 8, 9}), Rect{82, 31, 58, 11}, 160, 50);
    CHECK(g.get(82 + 58 - 1, 31 + 8).ch == U'│');
  }
  // Without a frame or a song: no crash, still a box.
  {
    FrameModel m;
    const CellGrid g = drawIn(m, Rect{0, 0, 40, 14});
    CHECK(g.get(0, 0).ch == U'┌');
  }
  return check::report();
}
