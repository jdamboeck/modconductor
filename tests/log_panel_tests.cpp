// Event log panel (5.3): the pure helpers, the column layout, fades, truncation,
// the static box rows against the 180x54 snapshots, and containment. Needs no song.

#include <array>
#include <fstream>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/event_log.hpp"
#include "ui/layout.hpp"
#include "ui/palette.hpp"
#include "ui/panels/log.hpp"

using namespace modconductor::ui;

namespace {

std::u32string decode(const std::string& s) {
  std::u32string out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(decodeUtf8(s, i));
  return out;
}

std::u32string rowText(const CellGrid& g, int y, int x0, int x1) {
  std::u32string s;
  for (int x = x0; x <= x1; ++x) s.push_back(g.get(x, y).ch);
  return s;
}

std::vector<std::u32string> loadSnapshot(const std::string& dir) {
  std::ifstream f(std::string(MODCONDUCTOR_SNAPSHOT_DIR) + "/" + dir + "/180x54_T0.txt");
  REQUIRE(f.good());
  std::vector<std::u32string> lines;
  std::string line;
  while (std::getline(f, line)) lines.push_back(decode(line));
  return lines;
}

EventLog::Entry makeEntry(double t, std::initializer_list<int> chs, std::string_view code, std::string_view desc,
                          int ins) {
  EventLog::Entry e;
  e.t = t;
  for (int c : chs) e.chs.add(c);
  e.code.assign(code);
  e.desc.assign(desc);
  e.ins = ins;
  return e;
}

}  // namespace

int main() {
  // --- helpers
  CHECK_EQ(formatLogTime(78.75), "1:18.7");
  CHECK_EQ(formatLogTime(0), "0:00.0");
  CHECK_EQ(formatLogTime(605.99), "10:05.9");
  CHECK_EQ(formatLogTime(-1), "0:00.0");

  CHECK_EQ(channelLabel(std::vector<int>{3}), "ch04");
  CHECK_EQ(channelLabel(std::vector<int>{4, 5, 6, 7}), "05–08");
  CHECK_EQ(channelLabel(std::vector<int>{7, 4, 6, 5}), "05–08");
  CHECK_EQ(channelLabel(std::vector<int>{0, 4, 9}), "ch×3");
  CHECK_EQ(channelLabel(std::vector<int>{9, 0, 4}), "ch×3");

  // --- 30 synthetic entries into the 4ch T0 rect
  const Rect r{122, 38, 58, 14};
  std::array<EventLog::Entry, 30> many;
  for (std::size_t i = 0; i < many.size(); ++i)
    many[i] = makeEntry(100.0 - static_cast<double>(i) * 0.2, {static_cast<int>(i % 4)}, "A00", "vol slide down 6", 2);
  many[1] = makeEntry(99.8, {4, 5, 6, 7}, "860", "pan L 25%", 3);
  many[2] = makeEntry(99.6, {0, 4, 9}, "A00", "vol slide down 6", 0);

  CellGrid g(180, 54);
  drawEventLog(g, r, many);
  // Exactly 12 entry lines: the 13th row of the box is the bottom border.
  for (int i = 0; i < 12; ++i) {
    const int y = r.y + 1 + i;
    CHECK(g.get(r.x + 2, y).ch != U' ');   // time column
    CHECK(g.get(r.x + 17, y).ch != U' ');  // code column
    CHECK_EQ(g.get(r.x + 9, y).ch, U' ');
    CHECK_EQ(g.get(r.x + 16, y).ch, U' ');
  }
  CHECK_EQ(g.get(r.x, r.y + 13).ch, U'└');
  CHECK_EQ(rowText(g, r.y + 1, r.x + 2, r.x + 7), std::u32string(U"1:40.0"));
  CHECK_EQ(rowText(g, r.y + 1, r.x + 10, r.x + 13), std::u32string(U"ch01"));
  CHECK_EQ(rowText(g, r.y + 1, r.x + 17, r.x + 19), std::u32string(U"A00"));
  CHECK_EQ(rowText(g, r.y + 1, r.x + 22, r.x + 37), std::u32string(U"vol slide down 6"));

  // Merged entry: range label and "  ×4" suffix; scattered label.
  CHECK_EQ(rowText(g, r.y + 2, r.x + 10, r.x + 14), std::u32string(U"05–08"));
  CHECK_EQ(rowText(g, r.y + 2, r.x + 22, r.x + 34), std::u32string(U"pan L 25%  ×4"));
  CHECK_EQ(rowText(g, r.y + 3, r.x + 10, r.x + 13), std::u32string(U"ch×3"));

  // Right label ends at x+w-3 (3 cells before the right border column).
  CHECK_EQ(g.get(r.x + r.w - 3, r.y).ch, U' ');
  CHECK_EQ(g.get(r.x + r.w - 4, r.y).ch, U'e');

  // Fades: line 0 hi, line 1 mix(bg, fg, 0.93); labels use the instrument colour.
  CHECK(g.get(r.x + 17, r.y + 1).fg == pal::hi);
  CHECK(g.get(r.x + 22, r.y + 1).fg == pal::hi);
  CHECK(g.get(r.x + 17, r.y + 2).fg == mix(pal::bg, pal::fg, 0.93));
  CHECK(g.get(r.x + 22, r.y + 2).fg == mix(pal::bg, pal::fg, 0.93));
  CHECK(g.get(r.x + 2, r.y + 2).fg == pal::dim);
  CHECK(g.get(r.x + 10, r.y + 1).fg == mix(pal::bg, insColor(2), 1.0));
  CHECK(g.get(r.x + 10, r.y + 2).fg == mix(pal::bg, insColor(3), 0.94));
  CHECK(g.get(r.x + 10, r.y + 3).fg == mix(pal::bg, ICOL[0], 0.88));

  // --- narrow box (w = 40): no right label, description cut to 17 cells with an ellipsis
  {
    CellGrid gn(80, 20);
    const Rect rn{10, 2, 40, 8};
    std::array<EventLog::Entry, 1> one{
        makeEntry(5.0, {1}, "E8x", "a description that is far too long for the box", 1)};
    drawEventLog(gn, rn, one);
    CHECK_EQ(gn.get(rn.x + 37, rn.y).ch, U'─');
    for (int x = rn.x + 13; x < rn.x + rn.w - 1; ++x) CHECK_EQ(gn.get(x, rn.y).ch, U'─');
    CHECK_EQ(rowText(gn, rn.y + 1, rn.x + 22, rn.x + 38), std::u32string(U"a description th…"));
    CHECK_EQ(gn.get(rn.x + rn.w - 1, rn.y + 1).ch, U'│');
    CHECK_EQ(gn.get(rn.x + rn.w - 2, rn.y + 1).ch, U'…');
  }

  // --- nothing outside the rect changes
  {
    CellGrid go(180, 54);
    CellGrid before = go;
    drawEventLog(go, r, many);
    for (int y = 0; y < 54; ++y)
      for (int x = 0; x < 180; ++x)
        if (!r.contains(x, y)) CHECK(go.get(x, y).ch == before.get(x, y).ch && go.get(x, y).fg == before.get(x, y).fg);
  }

  // --- empty log and non-drawable rect
  {
    CellGrid ge(180, 54);
    drawEventLog(ge, r, {});
    CHECK_EQ(ge.get(r.x + 2, r.y + 1).ch, U' ');
    CHECK_EQ(ge.get(r.x, r.y).ch, U'┌');
    CellGrid gz(10, 10);
    drawEventLog(gz, Rect{0, 0, 0, 0}, many);
    CHECK_EQ(gz.get(0, 0).ch, U' ');
  }

  // --- static rows against the 180x54 snapshots (entry lines are live)
  struct Case { const char* dir; Rect rect; };
  for (const Case& c : {Case{"4ch", Rect{122, 38, 58, 14}}, Case{"18ch", Rect{122, 37, 58, 15}}}) {
    const auto snap = loadSnapshot(c.dir);
    CellGrid gs(180, 54);
    drawEventLog(gs, c.rect, many);
    const int x0 = c.rect.x, x1 = c.rect.x + c.rect.w - 1;
    CHECK(rowText(gs, c.rect.y, x0, x1) == snap[c.rect.y].substr(x0, c.rect.w));
    CHECK(rowText(gs, c.rect.y + c.rect.h - 1, x0, x1) == snap[c.rect.y + c.rect.h - 1].substr(x0, c.rect.w));
    for (int y = c.rect.y + 1; y < c.rect.y + c.rect.h - 1; ++y) {
      CHECK_EQ(gs.get(x0, y).ch, snap[y][x0]);
      CHECK_EQ(gs.get(x1, y).ch, snap[y][x1]);
    }
  }
  // Entry line 0 of 4ch reproduces the snapshot row.
  {
    const auto snap = loadSnapshot("4ch");
    CellGrid gs(180, 54);
    std::array<EventLog::Entry, 1> one{makeEntry(78.75, {1}, "A00", "vol slide down 6", 0)};
    drawEventLog(gs, r, one);
    CHECK(rowText(gs, 39, 122, 179) == snap[39].substr(122, 58));
  }

  return check::report();
}
