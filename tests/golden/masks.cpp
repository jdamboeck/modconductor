#include "golden/masks.hpp"

#include <algorithm>
#include <string_view>

#include "ui/panels/now_playing.hpp"

namespace modconductor::golden {

const char* regionName(Region r) {
  switch (r) {
    case Region::Chrome: return "chrome";
    case Region::Playlist: return "playlist";
    case Region::NowPlaying: return "now_playing";
    case Region::SongMap: return "song_map";
    case Region::Instruments: return "instruments";
    case Region::Stage: return "stage";
    case Region::Harmony: return "harmony";
    case Region::Pulse: return "pulse";
    case Region::Log: return "log";
  }
  return "?";
}

const char* statusName(Status s) { return s == Status::Ready ? "ready" : "stub"; }

// --- status table -----------------------------------------------------------
// Every region is compared in full (6.2); the masks below are the only exceptions.
Status regionStatus(Region) { return Status::Ready; }

// --- mask table -------------------------------------------------------------
// MD1 (brand shift): row 0, columns [0, W-12) when W < 150, [0, W-76) when W >= 150.
// MD2 (focus hints): row H-1, columns [0, W-1-len(tierLabel)); the tier label stays
//     compared. The widths are 16, 44, 75, 106, 124, 142, 170 for T6..T0 (the selftest
//     checks them against the snapshots).
// L1 (transport, live): row H-2, replaced by a structural check (compare.cpp).
// Live masks (Lxx) cover only values that libopenmpt or the clock decide, never static text. A
// negative x or y counts from the right or bottom edge; a negative w or h stops that many cells
// before the right or bottom edge (so {1, 1, -1, -1} is the interior of a box).
//   LP1  playlist: the playing entry's length (the seed says 3:00, the song is longer)
//   LA1  now playing: the meta line (no artist for XM, D29; the line is checked structurally)
//   LC1  now playing: the progress bar; LC2: elapsed / total; LC3: meters and channel strip
//   LI1  instruments: the meter fill column
//   LS1  stage: bars; LS2: the labels below the axis (position and stacking follow the pan)
//   LH2  harmony: the pitch-class bars (the chord glyph and name are compared: the timeline replay
//        makes them deterministic)
//   LP3  pulse: the drum cells `..`/`██` (instLevel)
//   LL1  event log: the entries (the timeline replay differs from the reference simulation in
//        times and in which effects fire)
// The pitch-class row, the axis row, the tick bar, bar/beat/row text and all titles stay compared.
const std::vector<Mask>& masks() {
  static const char* const kMd1 = "brand shift: ` modconductor ` replaces the reference brand";
  static const char* const kMd2 = "focus-dependent key hints";
  static const char* const kSizes[] = {"44x18", "64x22", "96x32", "120x30", "140x44", "160x48", "180x54"};
  static const int kMd1Width[] = {44 - 12, 64 - 12, 96 - 12, 120 - 12, 140 - 12, 160 - 76, 180 - 76};
  static const int kInstRows = 8;  // the song has 8 instruments: one compact row each, nothing below
  static const int kMd2Width[] = {16, 44, 75, 106, 124, 142, 170};
  static const std::vector<Mask> table = [] {
    std::vector<Mask> t;
    for (int i = 0; i < 7; ++i) {
      t.push_back({"MD1", Region::Chrome, "*", kSizes[i], 0, 0, kMd1Width[i], 1, kMd1});
      t.push_back({"MD2", Region::Chrome, "*", kSizes[i], 0, -1, kMd2Width[i], 1, kMd2});
    }
    t.push_back({"L1", Region::Chrome, "*", "*", 0, -2, 0, 1, "live transport: structural check instead"});

    t.push_back({"LP1", Region::Playlist, "*", "*", -8, 5, 4, 1, "playing entry length (seed 3:00, real song length)"});
    // The real app shows no artist for XM (D29): the card meta line reads `xm · 18 ch · 125 bpm`, so
    // everything after the artist shifts left. A prefix mask cannot keep the rest aligned, hence the
    // whole line is masked and checked by checkCardMetaLine (golden_tests) instead.
    t.push_back({"LA1", Region::NowPlaying, "*", "*", 2, 3, -2, 1,
                 "meta line without the XM artist (D29): shifted text, checked by checkCardMetaLine"});
    t.push_back({"LC1", Region::NowPlaying, "*", "*", 1, 4, -1, 1, "progress bar fill (live position, real length)"});
    t.push_back({"LC2", Region::NowPlaying, "*", "*", 2, 5, 11, 1, "elapsed / total time (live)"});
    for (const char* sz : {"140x44", "160x48", "180x54"}) {  // the meters exist from 32 playlist rows
      t.push_back({"LC3", Region::NowPlaying, "4ch", sz, 7, 6, 20, 4, "channel meter bars (live levels)"});
      t.push_back({"LC3", Region::NowPlaying, "4ch", sz, 29, 6, 3, 4, "channel meter notes (live)"});
      t.push_back({"LC3", Region::NowPlaying, "18ch", sz, 1, 6, -1, 2, "channel strip peaks and bars (live levels)"});
    }
    // Full cards are 3 rows (name + meter, sparkline + `N smp`, channels + hits): only the meter on
    // the name row is live. Compact rows (one per instrument) all end in a meter.
    for (const char* var : {"4ch", "18ch"})
      for (int i = 0; i < 7; ++i) {
        const std::string_view sz = kSizes[i];
        const bool full = sz == "180x54" || (sz == "160x48" && std::string_view(var) == "18ch");
        if (full) {
          for (int card = 0; card < 8; ++card)
            t.push_back({"LI1", Region::Instruments, var, kSizes[i], -8, 1 + 3 * card, 6, 1,
                         "instrument meter fill (live levels)", true});
        } else {
          t.push_back({"LI1", Region::Instruments, var, kSizes[i], -8, 1, 6, kInstRows,
                       "instrument meter fill (live levels)", true});
        }
      }
    t.push_back({"LS1", Region::Stage, "4ch", "*", 1, 1, -1, -4, "stage bars (live pan and level)"});
    t.push_back({"LS1", Region::Stage, "18ch", "*", 1, 1, -1, -5, "stage bars (live pan and level)"});
    t.push_back({"LS2", Region::Stage, "4ch", "*", 1, -3, -1, 2, "stage labels (live pan)"});
    t.push_back({"LS2", Region::Stage, "18ch", "*", 1, -4, -1, 3, "stage labels (live pan)"});
    t.push_back({"LH2", Region::Harmony, "*", "*", 1, -5, -1, 3, "pitch-class bars (live notes)"});
    // The drum label row (box row 10) exists from T1 up; at T2 row 10 is the bottom border.
    for (const char* sz : {"160x48", "180x54"})
      for (int d = 0; d < 4; ++d)  // 05 06 07 08 (18ch) or 05 06 07 (4ch), 8 columns apart
        t.push_back({"LP3", Region::Pulse, d < 3 ? "*" : "18ch", sz, 5 + 8 * d, 10, 2, 1, "drum cell (live instLevel)"});
    t.push_back({"LL1", Region::Log, "*", "*", 1, 1, -1, -1, "event log entries (live)"});
    return t;
  }();
  return table;
}

namespace {

int resolveStart(int v, int extent) { return v < 0 ? extent + v : v; }

}  // namespace

bool maskApplies(const Mask& m, Region region, std::string_view variant, int cols, int rows) {
  if (m.region != region) return false;
  if (std::string_view(m.variant) != "*" && std::string_view(m.variant) != variant) return false;
  if (std::string_view(m.size) != "*" && std::string_view(m.size) != sizeName(cols, rows)) return false;
  return true;
}

ui::Rect resolveMask(const Mask& m, const ui::Rect& b) {
  const int x = resolveStart(m.x, b.w), y = resolveStart(m.y, b.h);
  const int w = m.w == 0 ? b.w - x : m.w < 0 ? b.w + m.w - x : m.w;
  const int h = m.h == 0 ? b.h - y : m.h < 0 ? b.h + m.h - y : m.h;
  ui::Rect r{b.x + x, b.y + y, std::max(0, w), std::max(0, h)};
  if (m.clamp_interior) {  // keep inside the box border: columns and rows 1 .. extent-2
    const int x0 = std::max(r.x, b.x + 1), y0 = std::max(r.y, b.y + 1);
    const int x1 = std::min(r.x + r.w, b.x + b.w - 1), y1 = std::min(r.y + r.h, b.y + b.h - 1);
    r = ui::Rect{x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
  }
  return r;
}

// --- regions ----------------------------------------------------------------

bool RegionCells::contains(int x, int y) const {
  for (const ui::Rect& r : parts)
    if (r.contains(x, y)) return true;
  return false;
}

ui::Rect nowPlayingCard(const ui::Rect& pl, int nch) {
  const int meters = ui::nowPlayingMeterRows(pl.h, nch);
  int vis = pl.h - 4 - ui::nowPlayingCardHeight(pl.h, nch);
  if (vis < 3) vis = 0;
  return ui::Rect{pl.x, pl.y + 3 + vis, pl.w, 6 + meters};
}

std::vector<RegionCells> regionCells(const ui::Layout& L, int nch) {
  std::vector<RegionCells> out;
  const int W = L.cols, H = L.rows;

  RegionCells chrome;
  chrome.region = Region::Chrome;
  chrome.present = true;
  chrome.bounds = ui::Rect{0, 0, W, H};
  chrome.parts.push_back(ui::Rect{0, 0, W, 1});
  if (H >= 3) chrome.parts.push_back(ui::Rect{0, H - 2, W, 2});
  out.push_back(chrome);

  const ui::Rect& pl = L.playlist;
  RegionCells list;
  list.region = Region::Playlist;
  list.present = pl.w > 0 && pl.h > 0;
  list.bounds = pl;
  RegionCells card;
  card.region = Region::NowPlaying;
  card.present = list.present;
  if (list.present) {
    card.bounds = nowPlayingCard(pl, nch);
    card.parts.push_back(card.bounds);
    list.parts.push_back(ui::Rect{pl.x, pl.y, pl.w, card.bounds.y - pl.y});
    const int below = card.bounds.bottom();
    list.parts.push_back(ui::Rect{pl.x, below, pl.w, pl.bottom() - below});
  }
  out.push_back(list);
  out.push_back(card);

  struct Box {
    ui::BoxId id;
    Region region;
  };
  for (const Box& b : {Box{ui::BoxId::Map, Region::SongMap}, Box{ui::BoxId::Inst, Region::Instruments},
                       Box{ui::BoxId::Stage, Region::Stage}, Box{ui::BoxId::Harm, Region::Harmony},
                       Box{ui::BoxId::Pulse, Region::Pulse}, Box{ui::BoxId::Log, Region::Log}}) {
    RegionCells rc;
    rc.region = b.region;
    if (const auto& r = L.box(b.id)) {
      rc.present = true;
      rc.bounds = *r;
      rc.parts.push_back(*r);
    }
    out.push_back(rc);
  }
  return out;
}

bool onFrame(const RegionCells& rc, int x, int y) {
  if (!rc.present || !rc.contains(x, y)) return false;
  const ui::Rect& b = rc.bounds;
  if (rc.region == Region::NowPlaying) return x == b.x || x == b.right() - 1;
  return x == b.x || x == b.right() - 1 || y == b.y || y == b.bottom() - 1;
}

const std::vector<GoldenSize>& goldenSizes() {
  static const std::vector<GoldenSize> sizes = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                                                {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};
  return sizes;
}

std::string sizeName(int cols, int rows) { return std::to_string(cols) + "x" + std::to_string(rows); }

std::string snapshotName(const GoldenSize& s) { return sizeName(s.cols, s.rows) + "_" + s.tier; }

}  // namespace modconductor::golden
