// Stereo stage panel (plan 5.1): geometry, bars, labels and clipping on synthetic
// models. Needs no song.

#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/panels/stage.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

constexpr char32_t kTop = U'▄', kBody = U'█', kAxis = U'─', kCross = U'┼';

std::vector<Group> groups18() {
  return {{0, 2, 1, "1-3"}, {3, 3, 2, "04"},  {4, 11, 3, "5-12"}, {12, 13, 4, "13-14"},
          {14, 15, 5, "15-16"}, {16, 16, 6, "17"}, {17, 17, 7, "18"}};
}

std::vector<stage::Channel> channels(int n, float pan = 0.5f, float lev = 0.f) {
  std::vector<stage::Channel> v(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) v[static_cast<std::size_t>(i)] = {pan, lev, i % 8 + 1};
  return v;
}

// The 4ch / 18ch stage rects of the issue (tiers T0..T3).
struct Case {
  int nch;
  Rect r;
  bool right_label;
};
const Case kCases[] = {
    {4, {82, 20, 54, 18}, true},  {4, {82, 20, 34, 14}, false}, {4, {82, 20, 58, 11}, true},
    {4, {82, 17, 38, 11}, false}, {18, {82, 18, 54, 19}, true}, {18, {82, 18, 34, 15}, false},
    {18, {82, 18, 58, 13}, true}, {18, {82, 17, 38, 11}, false},
};

std::string rowText(const CellGrid& g, int y, int x0, int x1) {
  std::string s;
  for (int x = x0; x < x1; ++x) appendUtf8(s, g.get(x, y).ch);
  return s;
}

}  // namespace

int main() {
  // --- pure helpers
  {
    const int sx0 = 85, sw = 48;
    CHECK_EQ(stage::panToX(0.f, sx0, sw), sx0 + 1);
    CHECK_EQ(stage::panToX(1.f, sx0, sw), sx0 + 1 + (sw - 4));
    CHECK_EQ(stage::panToX(0.5f, sx0, sw), sx0 + 1 + (sw - 4) / 2);
    CHECK_EQ(stage::panToX(-3.f, sx0, sw), sx0 + 1);
    CHECK_EQ(stage::panToX(9.f, sx0, sw), sx0 + 1 + (sw - 4));
    CHECK_EQ(stage::barHeight(0.f, 10), 0);
    CHECK_EQ(stage::barHeight(1.f, 10), 10);
    CHECK_EQ(stage::barHeight(2.f, 10), 10);
    CHECK_EQ(stage::barHeight(0.25f, 10), 3);  // round(2.5) goes up
    CHECK_EQ(stage::labelX(100, 4, true, 85, 48), 98);
    CHECK_EQ(stage::labelX(100, 2, false, 85, 48), 100);
    CHECK_EQ(stage::labelX(0, 2, false, 85, 48), 85);
    CHECK_EQ(stage::labelX(500, 2, false, 85, 48), 85 + 48 - 2);

    // Four labels at the same x take rows 0, 1, 2; the fourth is dropped.
    stage::LabelRows rows;
    CHECK_EQ(rows.place(10, 2, 3), 0);
    CHECK_EQ(rows.place(10, 2, 3), 1);
    CHECK_EQ(rows.place(10, 2, 3), 2);
    CHECK_EQ(rows.place(10, 2, 3), -1);
    // Adjacent labels keep a gap of 1: x=12 touches (10..11 + gap 12), x=13 fits.
    stage::LabelRows adj;
    CHECK_EQ(adj.place(10, 2, 3), 0);
    CHECK_EQ(adj.place(12, 2, 3), 1);
    CHECK_EQ(adj.place(13, 2, 3), 0);
    // Row cap.
    stage::LabelRows cap;
    CHECK_EQ(cap.place(5, 2, 2), 0);
    CHECK_EQ(cap.place(5, 2, 2), 1);
    CHECK_EQ(cap.place(5, 2, 2), -1);
  }

  // --- geometry, axis and right label for the T0-T3 rects
  for (const Case& c : kCases) {
    CellGrid g(180, 60);
    drawStage(g, c.r, channels(c.nch), groups18());
    const Rect& r = c.r;
    const stage::Geometry s = stage::geometry(r, c.nch);
    CHECK_EQ(s.axis, c.nch > 8 ? r.y + r.h - 5 : r.y + r.h - 4);
    CHECK_EQ(s.centre, r.x + 4 + ((r.w - 8) >> 1));
    CHECK_EQ(g.get(r.x, s.axis).ch, U'│');
    CHECK_EQ(g.get(r.x + 2, s.axis).ch, U'L');
    CHECK_EQ(g.get(r.x + r.w - 3, s.axis).ch, U'R');
    CHECK_EQ(g.get(s.centre, s.axis).ch, kCross);
    CHECK_EQ(g.get(s.centre - 1, s.axis).ch, kAxis);
    CHECK_EQ(g.get(s.centre + 1, s.axis).ch, kAxis);
    CHECK_EQ(g.get(r.x + 3, s.axis).ch, U' ');
    CHECK_EQ(g.get(r.x + 4, s.axis).ch, kAxis);
    CHECK_EQ(g.get(r.x + r.w - 5, s.axis).ch, kAxis);
    const std::string top = rowText(g, r.y, r.x, r.x + r.w);
    CHECK(top.find("Stereo stage") != std::string::npos);
    const bool has_right = top.find("pan × level") != std::string::npos;
    CHECK_EQ(has_right, c.right_label);
    CHECK_EQ(top.find("by group") != std::string::npos, c.right_label && c.nch > 8);
  }

  // --- bars: 2 columns for 4 channels, 1 for 18; round(lev * maxH) cells, top is a half block
  {
    const Rect r{0, 0, 54, 18};
    CellGrid g(60, 24);
    auto ch = channels(4, 0.5f, 0.f);
    ch[0] = {0.f, 1.f, 1};
    ch[1] = {1.f, 0.5f, 2};
    drawStage(g, r, ch, {});
    const stage::Geometry s = stage::geometry(r, 4);
    CHECK_EQ(s.maxH, 12);
    const int x0 = stage::panToX(0.f, s.sx0, s.sw);
    for (int j = 0; j < s.maxH; ++j) {
      const char32_t want = j == s.maxH - 1 ? kTop : kBody;
      CHECK_EQ(g.get(x0, s.base - j).ch, want);
      CHECK_EQ(g.get(x0 + 1, s.base - j).ch, want);
    }
    CHECK_EQ(g.get(x0 + 2, s.base).ch, U' ');
    CHECK(g.get(x0, r.y + 1).ch != U'─');  // below the border
    CHECK(g.get(x0, r.y).ch != kBody && g.get(x0, r.y).ch != kTop);  // border untouched
    const int x1 = stage::panToX(1.f, s.sx0, s.sw);
    CHECK_EQ(g.get(x1, s.base - 5).ch, kTop);  // round(0.5*12) = 6 cells
    CHECK_EQ(g.get(x1, s.base - 4).ch, kBody);
    CHECK_EQ(g.get(x1, s.base - 6).ch, U' ');
    CHECK(g.get(x0, s.base).fg == mix(pal::bg, insColor(1), 1.0));
    CHECK(g.get(x1, s.base).fg == mix(pal::bg, insColor(2), 0.4 + 0.6 * 0.5));
  }
  {
    const Rect r{0, 0, 54, 19};
    CellGrid g(60, 24);
    auto ch = channels(18, 0.5f, 0.f);
    ch[3] = {0.25f, 0.5f, 4};
    drawStage(g, r, ch, groups18());
    const stage::Geometry s = stage::geometry(r, 18);
    CHECK_EQ(s.maxH, 12);
    const int x = stage::panToX(0.25f, s.sx0, s.sw);
    CHECK_EQ(g.get(x, s.base - 5).ch, kTop);
    CHECK_EQ(g.get(x, s.base - 4).ch, kBody);
    CHECK_EQ(g.get(x + 1, s.base - 5).ch, U' ');
    CHECK_EQ(g.get(x - 1, s.base - 5).ch, U' ');
  }

  // --- overlap rule: a body cell never overwrites an existing full block
  {
    const Rect r{0, 0, 54, 18};
    CellGrid g(60, 24);
    const stage::Geometry s = stage::geometry(r, 4);
    const int x = stage::panToX(0.5f, s.sx0, s.sw);
    const Rgb marker = rgb(0x123456);
    g.set(x, s.base - 1, kBody, marker);
    g.set(x, s.base - 2, kBody, marker);
    auto ch = channels(4, 0.5f, 0.f);
    ch[0] = {0.5f, 0.5f, 1};  // 6 cells at the same x
    drawStage(g, r, ch, {});
    CHECK(g.get(x, s.base - 1).fg == marker);
    CHECK(g.get(x, s.base - 2).fg == marker);
    CHECK(g.get(x, s.base).fg != marker);
    CHECK_EQ(g.get(x, s.base - 5).ch, kTop);  // the top is always written
    // A top cell over a block is written.
    CellGrid g2(60, 24);
    g2.set(x, s.base - 5, kBody, marker);
    drawStage(g2, r, ch, {});
    CHECK_EQ(g2.get(x, s.base - 5).ch, kTop);
  }

  // --- labels
  {
    const Rect r{0, 0, 54, 18};
    CellGrid g(60, 24);
    auto ch = channels(4, 0.5f, 0.f);
    ch[0].pan01 = 0.f;
    ch[1].pan01 = 0.3f;
    ch[2].pan01 = 0.7f;
    ch[3].pan01 = 1.f;
    drawStage(g, r, ch, {});
    const stage::Geometry s = stage::geometry(r, 4);
    CHECK_EQ(s.label_rows, 2);
    for (int c = 0; c < 4; ++c) {
      const int x = stage::panToX(ch[static_cast<std::size_t>(c)].pan01, s.sx0, s.sw);
      char want[3] = {static_cast<char>('0'), static_cast<char>('1' + c), 0};
      CHECK_EQ(rowText(g, s.first_label, x, x + 2), std::string(want));
      CHECK(g.get(x, s.first_label).fg == pal::dim);  // silent -> dim
    }
    // Nothing on the bottom border row.
    for (int x = r.x + 1; x < r.x + r.w - 1; ++x) CHECK_EQ(g.get(x, r.y + r.h - 1).ch, U'─');
  }
  {
    // Four channels at one spot: rows 0 and 1 only (bottom border is off limits), the rest are dropped.
    const Rect r{0, 0, 54, 18};
    CellGrid g(60, 24);
    drawStage(g, r, channels(4, 0.5f, 0.f), {});
    const stage::Geometry s = stage::geometry(r, 4);
    int labelled_rows = 0;
    for (int row = s.first_label; row < r.y + r.h; ++row) {
      for (int x = r.x + 1; x < r.x + r.w - 1; ++x)
        if (g.get(x, row).ch >= U'0' && g.get(x, row).ch <= U'9') {
          ++labelled_rows;
          break;
        }
    }
    CHECK_EQ(labelled_rows, 2);
    for (int x = r.x + 1; x < r.x + r.w - 1; ++x) CHECK_EQ(g.get(x, r.y + r.h - 1).ch, U'─');
  }
  {
    // 18 channels: group labels stacked on 3 rows, with a lit label coloured by its instrument.
    const Rect r{82, 18, 54, 19};
    CellGrid g(180, 40);
    auto ch = channels(18, 0.5f, 0.f);
    for (int c = 0; c < 18; ++c) ch[static_cast<std::size_t>(c)].pan01 = c < 3 ? 0.f : 0.5f;
    ch[16].level = 0.9f;
    ch[16].pan01 = 1.f;
    drawStage(g, r, ch, groups18());
    const stage::Geometry s = stage::geometry(r, 18);
    CHECK_EQ(s.label_rows, 3);
    CHECK_EQ(s.first_label, r.y + r.h - 4);
    std::string all;
    for (int row = 0; row < 3; ++row) all += rowText(g, s.first_label + row, s.sx0, s.sx0 + s.sw) + "|";
    CHECK(all.find("1-3") != std::string::npos);
    CHECK(all.find("5-12") != std::string::npos);
    CHECK(all.find("04") != std::string::npos);
    bool lit = false;
    for (int row = 0; row < 3; ++row)
      for (int x = s.sx0; x < s.sx0 + s.sw; ++x)
        if (g.get(x, s.first_label + row).ch == U'7' && g.get(x - 1, s.first_label + row).ch == U'1')
          lit = g.get(x, s.first_label + row).fg == insColor(6);
    CHECK(lit);
    for (int x = r.x + 1; x < r.x + r.w - 1; ++x) CHECK_EQ(g.get(x, r.y + r.h - 1).ch, U'─');
  }

  // --- nothing outside the rect or on the border, at any level or pan, for every case
  for (const Case& c : kCases) {
    for (float lev : {0.f, 0.5f, 1.f}) {
      for (float pan : {0.f, 0.5f, 1.f}) {
        CellGrid g(180, 60);
        // Fill everything with a marker, draw, and compare.
        for (int y = 0; y < 60; ++y)
          for (int x = 0; x < 180; ++x) g.set(x, y, U'.');
        CellGrid before = g;
        drawStage(g, c.r, channels(c.nch, pan, lev), groups18());
        for (int y = 0; y < 60; ++y)
          for (int x = 0; x < 180; ++x) {
            const bool inside = c.r.contains(x, y);
            const bool border = inside && (x == c.r.x || x == c.r.x + c.r.w - 1 || y == c.r.y ||
                                           y == c.r.y + c.r.h - 1);
            if (!inside) CHECK(g.get(x, y).ch == before.get(x, y).ch);
            if (border) CHECK(g.get(x, y).ch != kTop && g.get(x, y).ch != kBody &&
                              !(g.get(x, y).ch >= U'0' && g.get(x, y).ch <= U'9'));
          }
      }
    }
  }

  // --- the panel
  {
    StagePanel p;
    CHECK(p.id() == PanelId::Stage);
    CHECK(p.hitTest(Rect{0, 0, 54, 18}, MouseEvent{}, FrameModel{}).none());
    CellGrid g(60, 24);
    p.draw(g, Rect{0, 0, 54, 18}, FrameModel{});  // no song, no tracker: an empty stage
    CHECK_EQ(g.get(0, 0).ch, U'┌');
    p.draw(g, Rect{0, 0, 1, 1}, FrameModel{});
  }
  return check::report();
}
