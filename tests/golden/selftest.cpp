// Self test of the golden harness (1.5): masks, regions, the comparator, the
// transport check and the diff output, on synthetic grids and on the snapshot
// files. Needs no song, so it runs on CI.

#include <cstdio>
#include <filesystem>
#include <libopenmpt/libopenmpt.hpp>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "golden/compare.hpp"
#include "golden/masks.hpp"
#include "core/song_info.hpp"
#include "support/make_module.hpp"
#include "support/check.hpp"
#include "ui/frame.hpp"
#include "ui/layout.hpp"

using namespace modconductor;
using namespace modconductor::golden;
using ui::Rect;
namespace test = modconductor::test;

namespace {

std::string readFile(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

std::string snapshotText(const std::string& variant, const GoldenSize& sz) {
  return readFile(std::filesystem::path(MODCONDUCTOR_SNAPSHOT_DIR) / variant / (snapshotName(sz) + ".txt"));
}

Screen blank(int cols, int rows, char32_t c = U'.') {
  return Screen(static_cast<std::size_t>(rows), std::u32string(static_cast<std::size_t>(cols), c));
}

CaseSpec synthSpec(const std::string& variant, int cols, int rows, int nch = 18) {
  CaseSpec s;
  s.variant = variant;
  s.cols = cols;
  s.rows = rows;
  s.layout = ui::computeLayout(cols, rows, nch == 4 ? 4 : 7);
  s.nch = nch;
  return s;
}

const RegionResult* find(const CaseResult& r, Region id) {
  for (const RegionResult& x : r.regions)
    if (x.region == id) return &x;
  return nullptr;
}

// --- masks -------------------------------------------------------------------

void maskTests() {
  const Mask any{"T", Region::Chrome, "*", "*", 0, 0, 0, 0, ""};
  CHECK(maskApplies(any, Region::Chrome, "4ch", 44, 18));
  CHECK(maskApplies(any, Region::Chrome, "18ch", 180, 54));
  CHECK(!maskApplies(any, Region::Log, "18ch", 180, 54));

  const Mask v4{"T", Region::Chrome, "4ch", "*", 0, 0, 0, 0, ""};
  CHECK(maskApplies(v4, Region::Chrome, "4ch", 44, 18));
  CHECK(!maskApplies(v4, Region::Chrome, "18ch", 44, 18));

  const Mask sz{"T", Region::Chrome, "*", "64x22", 0, 0, 0, 0, ""};
  CHECK(maskApplies(sz, Region::Chrome, "18ch", 64, 22));
  CHECK(!maskApplies(sz, Region::Chrome, "18ch", 64, 23));
  CHECK(!maskApplies(sz, Region::Chrome, "18ch", 44, 22));

  const Rect b{10, 20, 30, 8};
  // w/h = 0: up to the edge.
  CHECK((resolveMask(Mask{"T", Region::Log, "*", "*", 0, 0, 0, 0, ""}, b) == Rect{10, 20, 30, 8}));
  CHECK((resolveMask(Mask{"T", Region::Log, "*", "*", 5, 2, 0, 0, ""}, b) == Rect{15, 22, 25, 6}));
  // Negative x/y count from the right/bottom edge.
  CHECK((resolveMask(Mask{"T", Region::Log, "*", "*", -4, -1, 0, 1, ""}, b) == Rect{36, 27, 4, 1}));
  CHECK((resolveMask(Mask{"T", Region::Log, "*", "*", -30, -8, 3, 2, ""}, b) == Rect{10, 20, 3, 2}));
  // Past the edge: empty.
  CHECK(resolveMask(Mask{"T", Region::Log, "*", "*", 40, 0, 0, 0, ""}, b).w == 0);
}

// --- regions ---------------------------------------------------------------------

void regionTests() {
  // The now_playing rect for the playlist heights of the snapshots: h = 15, 41, 51.
  struct Want {
    int h, nch, y, rect_h;
  };
  const Want wants[] = {
      {15, 4, 1 + 3 + 3, 6},   {15, 18, 1 + 3 + 3, 6},   // vis 3, no meter rows
      {41, 4, 1 + 3 + 25, 10}, {41, 18, 1 + 3 + 26, 9},  // vis 25 / 26, 4 / 3 meter rows
      {51, 4, 1 + 3 + 35, 10}, {51, 18, 1 + 3 + 36, 9},  // vis 35 / 36
  };
  for (const Want& w : wants) {
    const Rect card = nowPlayingCard(Rect{0, 1, 40, w.h}, w.nch);
    const std::string ctx = "h=" + std::to_string(w.h) + " nch=" + std::to_string(w.nch);
    check::record(card.y == w.y && card.h == w.rect_h && card.x == 0 && card.w == 40, "now_playing rect",
                  __FILE__, __LINE__, ctx);
  }

  // Region cells at 180x54: playlist = rect minus the card rows.
  const ui::Layout L = ui::computeLayout(180, 54, 7);
  const std::vector<RegionCells> rc = regionCells(L, 18);
  CHECK_EQ(rc.size(), std::size_t(kRegionCount));
  const RegionCells& chrome = rc[0];
  CHECK(chrome.contains(0, 0) && chrome.contains(179, 52) && chrome.contains(5, 53));
  CHECK(!chrome.contains(5, 1) && !chrome.contains(5, 51));
  const RegionCells& pl = rc[1];
  const RegionCells& card = rc[2];
  CHECK(pl.region == Region::Playlist && card.region == Region::NowPlaying);
  CHECK(pl.bounds == L.playlist);
  CHECK(card.bounds.y == 40 && card.bounds.h == 9);
  for (int y = L.playlist.y; y < L.playlist.bottom(); ++y) {
    const bool in_card = y >= card.bounds.y && y < card.bounds.bottom();
    CHECK_EQ(pl.contains(L.playlist.x, y), !in_card);
    CHECK_EQ(card.contains(L.playlist.x, y), in_card);
  }
  CHECK(!pl.contains(L.playlist.right(), 5));
  // Panel regions are the layout boxes, absent boxes are not present.
  CHECK(rc[3].present && rc[3].bounds == *L.box(ui::BoxId::Map));
  const std::vector<RegionCells> small = regionCells(ui::computeLayout(44, 18, 7), 18);
  CHECK(!small[3].present && !small[8].present);
  CHECK(small[1].present && small[2].present);

  // Frames.
  const RegionCells& map = rc[3];
  CHECK(onFrame(map, map.bounds.x, map.bounds.y + 3));
  CHECK(onFrame(map, map.bounds.x + 4, map.bounds.bottom() - 1));
  CHECK(!onFrame(map, map.bounds.x + 1, map.bounds.y + 1));
  CHECK(onFrame(card, card.bounds.x, card.bounds.y + 2));
  CHECK(onFrame(card, card.bounds.right() - 1, card.bounds.y));
  CHECK(!onFrame(card, card.bounds.x + 1, card.bounds.y));
}

// --- the comparator --------------------------------------------------------------

Status allReady(Region) { return Status::Ready; }
Status allStub(Region) { return Status::Stub; }

void comparatorTests() {
  const int W = 120, H = 30;
  const Screen want = blank(W, H);
  CaseSpec spec = synthSpec("18ch", W, H);
  spec.status_fn = &allReady;
  const std::vector<Mask> none;
  spec.mask_table = &none;

  {  // identical
    const CaseResult r = compareCase(want, want, spec);
    CHECK(r.ok());
    CHECK(find(r, Region::Chrome)->compared == W * 3);
    CHECK(find(r, Region::Log)->outcome == RegionResult::Outcome::Absent);  // T3 has no pulse, log is there
  }
  const ui::Layout& L = spec.layout;
  const Rect map = *L.box(ui::BoxId::Map);
  {  // a difference in a ready region fails that region only
    Screen got = want;
    got[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 5)] = U'X';
    const CaseResult r = compareCase(want, got, spec);
    CHECK(!r.ok());
    CHECK(find(r, Region::SongMap)->outcome == RegionResult::Outcome::Fail);
    CHECK_EQ(find(r, Region::SongMap)->mismatches, 1);
    CHECK(find(r, Region::Chrome)->outcome == RegionResult::Outcome::Pass);
    CHECK(find(r, Region::Playlist)->outcome == RegionResult::Outcome::Pass);
    CHECK_EQ(find(r, Region::SongMap)->details.size(), std::size_t(1));
    CHECK(find(r, Region::SongMap)->details[0].find(" row " + std::to_string(map.y + 2) +
                                                    " col " + std::to_string(map.x + 5) + ": expected '") !=
          std::string::npos);
  }
  {  // the same difference under a mask passes; one cell outside it fails
    const std::vector<Mask> masks = {
        {"M", Region::SongMap, "*", "120x30", 4, 2, 3, 1, "test"},
    };
    spec.mask_table = &masks;
    Screen got = want;
    got[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 5)] = U'X';
    CaseResult r = compareCase(want, got, spec);
    CHECK(r.ok());
    CHECK_EQ(find(r, Region::SongMap)->masked, 3);
    got[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 6)] = U'X';  // still inside
    CHECK(compareCase(want, got, spec).ok());
    got[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 7)] = U'X';  // outside
    CHECK(!compareCase(want, got, spec).ok());
    // A mask of another variant or size does not apply.
    const std::vector<Mask> other = {
        {"M", Region::SongMap, "4ch", "*", 4, 2, 3, 1, "test"},
        {"M", Region::SongMap, "*", "44x18", 4, 2, 3, 1, "test"},
    };
    spec.mask_table = &other;
    Screen one = want;
    one[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 5)] = U'X';
    CHECK(!compareCase(want, one, spec).ok());
    spec.mask_table = &none;
  }
  {  // stub: the frame (borders, left title) is compared; the interior and decorations are skipped
    spec.status_fn = &allStub;
    Screen boxed = want;
    const auto put = [&](int x, int y, std::u32string_view s) {
      for (char32_t c : s) boxed[static_cast<std::size_t>(y)][static_cast<std::size_t>(x++)] = c;
    };
    put(map.x, map.y, U"┌─ Song map ");
    for (int x = map.x + 12; x < map.right() - 1; ++x) put(x, map.y, U"─");
    put(map.right() - 1, map.y, U"┐");
    put(map.right() - 22, map.y, U" 4 ch · 16 orders ─");  // right-aligned title: decoration
    for (int y = map.y + 1; y < map.bottom() - 1; ++y) {
      put(map.x, y, U"│");
      put(map.right() - 1, y, U"│");
    }
    put(map.x, map.bottom() - 1, U"└");
    for (int x = map.x + 1; x < map.right() - 1; ++x) put(x, map.bottom() - 1, U"─");
    put(map.right() - 1, map.bottom() - 1, U"┘");
    put(map.x + 30, map.bottom() - 1, U"▲");  // scroll marker: decoration

    Screen got = boxed;
    got[static_cast<std::size_t>(map.y + 2)][static_cast<std::size_t>(map.x + 5)] = U'X';          // interior
    got[static_cast<std::size_t>(map.y)][static_cast<std::size_t>(map.right() - 15)] = U'X';       // right title
    got[static_cast<std::size_t>(map.bottom() - 1)][static_cast<std::size_t>(map.x + 30)] = U'-';  // marker
    const CaseResult r = compareCase(boxed, got, spec);
    CHECK(r.ok());
    const RegionResult* m = find(r, Region::SongMap);
    CHECK_EQ(m->mismatches, 0);
    CHECK(m->interior_skipped > (map.w - 2) * (map.h - 2));
    CHECK_EQ(m->compared + m->interior_skipped, map.w * map.h);
    CHECK(m->compared > 2 * (map.h - 2) + map.w);
    const std::vector<std::pair<int, int>> edits = {
        {map.y, map.x + 2},             {map.y, map.x + 8},  // title letters
        {map.y, map.x + 20},            {map.bottom() - 1, map.x + 5},  // top, bottom border
        {map.y + 3, map.x},             {map.y + 3, map.right() - 1},   // left, right border
    };
    for (const auto& edit : edits) {
      Screen bad = boxed;
      bad[static_cast<std::size_t>(edit.first)][static_cast<std::size_t>(edit.second)] = U'X';
      const CaseResult br = compareCase(boxed, bad, spec);
      check::record(!br.ok() && find(br, Region::SongMap)->mismatches == 1, "stub frame cell is compared", __FILE__,
                    __LINE__, "row " + std::to_string(edit.first) + " col " + std::to_string(edit.second));
    }
    spec.status_fn = &allReady;
  }
  {  // shape faults are reported, not crashed on
    const CaseResult r = compareCase(blank(W, H - 1), want, spec);
    CHECK(!r.ok());
    CHECK(!r.problems.empty());
  }
  {  // every mismatching cell gets its own line
    Screen got = blank(W, H, U'#');
    const CaseResult r = compareCase(want, got, spec);
    CHECK(find(r, Region::Chrome)->mismatches == W * 3);
    CHECK_EQ(find(r, Region::Chrome)->details.size(), std::size_t(W * 3));
  }
}

void diffFormatTests() {
  const std::string s = formatMismatch("4ch", 44, 18, 9, 1, U'l', U'x');
  CHECK_EQ(s, std::string("4ch/44x18 row 1 col 9: expected 'l' got 'x'\n"));

  // The report prints region -> outcome.
  CaseResult r;
  RegionResult a;
  a.region = Region::Chrome;
  a.status = Status::Ready;
  a.compared = 10;
  RegionResult b;
  b.region = Region::SongMap;
  b.status = Status::Stub;
  b.compared = 8;
  b.interior_skipped = 20;
  RegionResult c;
  c.region = Region::Log;
  c.outcome = RegionResult::Outcome::Fail;
  RegionResult d;
  d.region = Region::Pulse;
  d.outcome = RegionResult::Outcome::Absent;
  r.regions = {a, b, c, d};
  const std::string rep = formatReport(r);
  CHECK(rep.find("chrome       ready pass") != std::string::npos);
  CHECK(rep.find("song_map     stub  pass     frame only: 8 cells compared, interior skipped (20 cells)") !=
        std::string::npos);
  CHECK(rep.find("log          stub  FAIL") != std::string::npos);
  CHECK(rep.find("pulse        stub  skipped  not in this tier") != std::string::npos);
}

void maskGeometryTests() {
  const Rect box{10, 4, 40, 12};
  const auto at = [&](int x, int y, int w, int h) { return resolveMask(Mask{"T", Region::Log, "*", "*", x, y, w, h, "t"}, box); };
  CHECK(at(1, 1, -1, -1) == (Rect{11, 5, 38, 10}));  // the interior of the box
  CHECK(at(-8, 1, 6, -2) == (Rect{42, 5, 6, 9}));
  CHECK(at(2, -3, 5, 2) == (Rect{12, 13, 5, 2}));
  CHECK(at(0, 0, 0, 0) == box);

  // clamp_interior: a mask taller than the interior never reaches the border rows or columns.
  const auto clamped = [&](int x, int y, int w, int h) {
    return resolveMask(Mask{"T", Region::Instruments, "*", "*", x, y, w, h, "t", true}, box);
  };
  CHECK(clamped(-8, 1, 6, 8) == (Rect{42, 5, 6, 8}));    // fits: unchanged
  CHECK(clamped(-8, 1, 6, 30) == (Rect{42, 5, 6, 10}));  // stops above the bottom border (rows 5..14)
  CHECK(clamped(-8, 0, 6, 3) == (Rect{42, 5, 6, 2}));    // starts below the top border
  CHECK(clamped(0, 1, 60, 2) == (Rect{11, 5, 38, 2}));   // stays between the side borders
}

void cardMetaTests() {
  const std::u32string want = U"dubmood · xm · 18 ch · 125 bpm       ";
  CHECK(checkCardMetaLine(want, U"xm · 18 ch · 125 bpm                ").empty());
  CHECK(!checkCardMetaLine(want, U"dubmood · xm · 18 ch · 125 bpm     ").empty());  // injected artist
  CHECK(!checkCardMetaLine(want, U"xm · 18 ch                         ").empty());   // bpm lost
  CHECK(!checkCardMetaLine(want, U"xm · 4 ch · 125 bpm                ").empty());
  // truncated in the snapshot (64x22): the render is the longer, untruncated text
  CHECK(checkCardMetaLine(U"dubmood · xm · 18 ch · 12…", U"xm · 18 ch · 125 bpm").empty());
  CHECK(!checkCardMetaLine(U"dubmood · xm · 18 ch · 12…", U"xm · 18 ch · 99 bpm").empty());
}

void maskTableTests() {
  int la1 = 0;
  for (const Mask& m : masks())
    if (std::string(m.id) == "LA1") {
      ++la1;
      CHECK(m.region == Region::NowPlaying && m.y == 3);
    }
  CHECK(la1 == 1);  // one entry for every size and variant
  for (const Mask& m : masks())
    if (std::string(m.id) == "LI1") CHECK(m.clamp_interior);
}

// --- colour spot checks ----------------------------------------------------------

void colourTests() {
  const ui::Layout L = ui::computeLayout(120, 30, 7);
  ui::CellGrid g(120, 30);
  g.fill(0, 0, 120, 1, U' ', ui::pal::fg, ui::pal::head);
  g.text(0, 0, " brand ", ui::pal::bg, ui::pal::acc);
  g.box(L.playlist.x, L.playlist.y, L.playlist.w, L.playlist.h, "Playlist", ui::pal::acc, ui::pal::acc, "18 modules");
  for (const auto& b : L.boxes)
    if (b) g.box(b->x, b->y, b->w, b->h, "Panel", ui::pal::line, ui::pal::acc, "label");
  const Screen want = screenOf(g);
  CHECK(checkColours("18ch", g, want, L, true).empty());

  const Rect& pl = L.playlist;
  const Rect& map = *L.box(ui::BoxId::Map);
  const auto fails = [&](int x, int y, ui::Rgb fg, const char* what) {
    ui::CellGrid h = g;
    h.set(x, y, h.get(x, y).ch, fg);
    const std::vector<std::string> bad = checkColours("18ch", h, want, L, true);
    CHECK_EQ(bad.size(), std::size_t(1));
    CHECK(!bad.empty() && bad[0].find(what) != std::string::npos);
  };
  fails(map.x, map.y + 3, ui::pal::dim, "border");
  fails(map.x + 3, map.y, ui::pal::fg, "title");
  fails(map.right() - 4, map.y, ui::pal::fg, "right label");
  fails(pl.x, pl.y + 2, ui::pal::line, "border");  // the focused Playlist box is acc
  {
    ui::CellGrid h = g;
    h.set(60, 0, U' ', ui::pal::fg, ui::pal::bg);
    CHECK_EQ(checkColours("18ch", h, want, L, true).size(), std::size_t(1));
  }
  CHECK(!checkColours("18ch", g, want, L, false).empty());  // unfocused Playlist would be `line`
}

// --- snapshots ---------------------------------------------------------------------

void snapshotTests() {
  for (const char* variant : {"4ch", "18ch"}) {
    for (const GoldenSize& sz : goldenSizes()) {
      const std::string text = snapshotText(variant, sz);
      const std::string ctx = std::string(variant) + " " + snapshotName(sz);
      const std::string err = checkSnapshotShape(text, sz.cols, sz.rows);
      check::record(err.empty(), "snapshot has rows x cols code points", __FILE__, __LINE__, ctx + ": " + err);
      if (!err.empty()) continue;
      const Screen s = decodeScreen(text);
      check::record(encodeScreen(s) == text, "decode/encode round trip", __FILE__, __LINE__, ctx);

      // The now_playing region starts on the separator row of the playlist box.
      const ui::Layout L = ui::computeLayout(sz.cols, sz.rows, std::string(variant) == "4ch" ? 4 : 7);
      check::record(L.tier && std::string(L.tier->id) == sz.tier, "tier id", __FILE__, __LINE__, ctx);
      const Rect card = nowPlayingCard(L.playlist, std::string(variant) == "4ch" ? 4 : 18);
      const std::u32string& line = s[static_cast<std::size_t>(card.y)];
      std::u32string sep = U"│" + std::u32string(static_cast<std::size_t>(card.w - 2), U'─') + U"│";
      check::record(line.substr(static_cast<std::size_t>(card.x), static_cast<std::size_t>(card.w)) == sep,
                    "card rect starts on the separator row", __FILE__, __LINE__, ctx);
      const std::u32string& now = s[static_cast<std::size_t>(card.y + 1)];
      check::record(now.find(U"NOW PLAYING") == static_cast<std::size_t>(card.x + 2), "NOW PLAYING below it",
                    __FILE__, __LINE__, ctx);
      // MD2: the table's width ends where the tier label starts; the label and the
      // trailing space stay compared.
      const std::string label = std::string(L.tier->id) + " · " + L.tier->name;
      const std::u32string want_label = decodeLine(label);
      const std::u32string& hints = s[static_cast<std::size_t>(sz.rows - 1)];
      const ui::Rect md2 = [&] {
        for (const Mask& m : masks())
          if (std::string(m.id) == "MD2" && maskApplies(m, Region::Chrome, variant, sz.cols, sz.rows))
            return resolveMask(m, Rect{0, 0, sz.cols, sz.rows});
        return Rect{};
      }();
      check::record(md2.y == sz.rows - 1 && md2.x == 0 && md2.h == 1 &&
                        hints.substr(static_cast<std::size_t>(md2.w), want_label.size()) == want_label &&
                        md2.w + static_cast<int>(want_label.size()) == sz.cols - 1,
                    "MD2 ends where the tier label starts", __FILE__, __LINE__, ctx);

      // MD1: the right block and [ || ] stay compared.
      const ui::Rect md1 = [&] {
        for (const Mask& m : masks())
          if (std::string(m.id) == "MD1" && maskApplies(m, Region::Chrome, variant, sz.cols, sz.rows))
            return resolveMask(m, Rect{0, 0, sz.cols, sz.rows});
        return Rect{};
      }();
      const int want_w = sz.cols < 150 ? sz.cols - 12 : sz.cols - 76;
      check::record(md1.y == 0 && md1.x == 0 && md1.h == 1 && md1.w == want_w, "MD1 width", __FILE__, __LINE__, ctx);
      check::record(s[0].substr(static_cast<std::size_t>(sz.cols - 10), 6) == U"[ || ]", "[ || ] at W-10",
                    __FILE__, __LINE__, ctx);
    }
  }
}

// --- table coverage -----------------------------------------------------------------

void tableTests() {
  // Every snapshot size has exactly one MD1 and one MD2 entry per variant, and L1 covers all sizes.
  for (const char* variant : {"4ch", "18ch"}) {
    for (const GoldenSize& sz : goldenSizes()) {
      int md1 = 0, md2 = 0, l1 = 0;
      for (const Mask& m : masks()) {
        if (!maskApplies(m, Region::Chrome, variant, sz.cols, sz.rows)) continue;
        const std::string id = m.id;
        md1 += id == "MD1";
        md2 += id == "MD2";
        l1 += id == "L1";
      }
      check::record(md1 == 1 && md2 == 1 && l1 == 1, "one MD1, MD2 and L1 per size", __FILE__, __LINE__,
                    std::string(variant) + " " + snapshotName(sz));
    }
  }
  // Invariants that survive 6.2 flipping panel regions to ready and editing the mask table:
  // chrome is ready, every mask names a valid region.
  CHECK(regionStatus(Region::Chrome) == Status::Ready);
  for (const Mask& m : masks()) CHECK(static_cast<int>(m.region) >= 0 && static_cast<int>(m.region) < kRegionCount);
  for (const Mask& m : masks()) CHECK(m.reason && *m.reason);
}

// --- L1 ------------------------------------------------------------------------------

void transportTests() {
  // 44 columns: bar x0=7, bw=29; 16 ticks.
  const int W = 44;
  TransportExpect e;
  e.cur = 6;
  e.head_x = 15;
  for (int o = 0; o < 16; ++o) e.tick_x.push_back(7 + o * 29 / 16);
  std::u32string row(static_cast<std::size_t>(W), U' ');
  const auto put = [&](int x, std::u32string_view s) {
    for (char32_t c : s) row[static_cast<std::size_t>(x++)] = c;
  };
  put(1, U"1:07");
  put(W - 6, U"3:00");
  for (int x = 7; x < W - 8; ++x) row[static_cast<std::size_t>(x)] = x < e.head_x ? U'━' : U'─';
  for (int o = 0; o < 16; ++o) row[static_cast<std::size_t>(e.tick_x[static_cast<std::size_t>(o)])] = o == e.cur ? U'┃' : U'╵';
  row[static_cast<std::size_t>(e.head_x)] = U'█';
  // Later orders overwrite earlier ones sharing a column: redraw in order like the chrome does.
  const auto bad0 = checkTransportRow(row, e);
  CHECK(bad0.empty());
  for (const std::string& b : bad0) std::fprintf(stderr, "  %s\n", b.c_str());

  {  // snapshot cross-check: same tick columns pass, a shifted tick fails
    CHECK(checkTransportTicksAgainstSnapshot(row, e).empty());
    auto r = row;
    for (int x : e.tick_x) r[static_cast<std::size_t>(x)] = U'─';  // no ticks at all
    CHECK(!checkTransportTicksAgainstSnapshot(r, e).empty());
    auto r2 = row;  // first tick moved
    r2[static_cast<std::size_t>(e.tick_x[0])] = U'━';
    r2[static_cast<std::size_t>(e.tick_x[0] + 1)] = U'╵';
    CHECK(!checkTransportTicksAgainstSnapshot(r2, e).empty());
  }

  {  // no heavy tick
    auto r = row;
    r[static_cast<std::size_t>(e.tick_x[6])] = U'╵';
    CHECK(!checkTransportRow(r, e).empty());
  }
  {  // two heavy ticks
    auto r = row;
    r[static_cast<std::size_t>(e.tick_x[2])] = U'┃';
    CHECK(!checkTransportRow(r, e).empty());
  }
  {  // missing tick
    auto r = row;
    r[static_cast<std::size_t>(e.tick_x[9])] = U'─';
    CHECK(!checkTransportRow(r, e).empty());
  }
  {  // elapsed misplaced / total misplaced / playhead misplaced
    auto r = row;
    r[1] = U' ';
    r[2] = U'1';
    CHECK(!checkTransportRow(r, e).empty());
    r = row;
    r[static_cast<std::size_t>(W - 6)] = U' ';
    CHECK(!checkTransportRow(r, e).empty());
    r = row;
    r[static_cast<std::size_t>(e.head_x)] = U'─';
    r[static_cast<std::size_t>(e.head_x + 1)] = U'█';
    CHECK(!checkTransportRow(r, e).empty());
  }
  {  // 15 orders is not 16 ticks
    TransportExpect f = e;
    f.tick_x.pop_back();
    CHECK(!checkTransportRow(row, f).empty());
  }
  {  // the playhead covers the current tick: no heavy tick expected
    TransportExpect f = e;
    f.head_x = f.tick_x[6];
    auto r = row;
    r[static_cast<std::size_t>(f.tick_x[6])] = U'█';
    r[static_cast<std::size_t>(e.head_x)] = U'━';
    CHECK(checkTransportRow(r, f).empty());
  }
}

// --- the channel-pick hook (0.4 overload) ------------------------------------------------

void hookTests() {
  test::ModuleSpec spec;
  spec.title = "pick";
  spec.channels = 8;
  test::ModSample smp;
  smp.name = "lead";
  smp.data.assign(64, 20);
  spec.samples.push_back(smp);
  spec.orders = {0};
  spec.patterns.resize(1);
  spec.patterns[0].at(0, 0) = {49, 1, 0, 0};
  spec.patterns[0].at(0, 3) = {50, 1, 0, 0};
  spec.patterns[0].at(0, 5) = {51, 1, 0, 0};
  spec.patterns[0].at(2, 7) = {52, 1, 'F', 0x06};
  const auto bytes = test::make_module(spec);
  const auto build = [&](const SongInfoOptions* opt) {
    openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    return opt ? build_song_info(mod, nullptr, *opt) : build_song_info(mod, nullptr);
  };

  const auto plain = build(nullptr);
  CHECK_EQ(plain->nch, 8);

  // An empty pick leaves the build unchanged.
  const SongInfoOptions none;
  const auto same = build(&none);
  CHECK_EQ(same->nch, 8);
  CHECK_EQ(same->patterns[0].cells.size(), plain->patterns[0].cells.size());
  CHECK_EQ(same->timeline.size(), plain->timeline.size());
  CHECK_EQ(same->notes.size(), plain->notes.size());
  CHECK_EQ(same->groups.size(), plain->groups.size());
  bool cells_equal = true;
  for (std::size_t i = 0; i < plain->patterns[0].cells.size(); ++i) {
    const Cell& a = plain->patterns[0].cells[i];
    const Cell& b = same->patterns[0].cells[i];
    cells_equal = cells_equal && a.note == b.note && a.ins == b.ins && a.fx == b.fx && a.param == b.param;
  }
  CHECK(cells_equal);

  // A pick keeps the chosen channels in order, before timeline, notes and analysis.
  SongInfoOptions pick;
  pick.channel_pick = {3, 5, 0, 7};
  const auto four = build(&pick);
  CHECK_EQ(four->nch, 4);
  CHECK_EQ(four->patterns[0].cells.size(), std::size_t(64 * 4));
  CHECK_EQ(four->cell(0, 0, 0).note, 50);
  CHECK_EQ(four->cell(0, 0, 1).note, 51);
  CHECK_EQ(four->cell(0, 0, 2).note, 49);
  CHECK_EQ(four->cell(0, 2, 3).note, 52);
  CHECK_EQ(four->notes.size(), std::size_t(4));
  CHECK_EQ(four->fine.empty() ? 0 : static_cast<int>(four->fine[0].size()), 4);
  CHECK_EQ(four->ch_ins.size(), std::size_t(4));
  CHECK_EQ(four->nch, static_cast<int>(four->ch_ins.size()));
  // The speed effect of the picked channel 7 reaches the timeline; with channel 7 dropped it does not.
  CHECK_EQ(four->timeline[3].speed, 6);
  SongInfoOptions drop;
  drop.channel_pick = {0, 3, 4};
  const auto three = build(&drop);
  CHECK_EQ(three->nch, 3);
  CHECK_EQ(three->notes.size(), std::size_t(2));

  bool threw = false;
  SongInfoOptions bad;
  bad.channel_pick = {0, 8};
  try {
    build(&bad);
  } catch (const std::out_of_range&) {
    threw = true;
  }
  CHECK(threw);
}

}  // namespace

int main() {
  hookTests();
  maskTests();
  regionTests();
  comparatorTests();
  diffFormatTests();
  colourTests();
  maskGeometryTests();
  cardMetaTests();
  maskTableTests();
  snapshotTests();
  tableTests();
  transportTests();
  return check::report();
}
