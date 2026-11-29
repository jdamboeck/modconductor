#include "golden/masks.hpp"

#include <algorithm>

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
// Issue 6.2 flips every panel region to Ready. Stage C issues do not edit this.
Status regionStatus(Region r) {
  switch (r) {
    case Region::Chrome: return Status::Ready;
    case Region::Playlist:
    case Region::NowPlaying:
    case Region::SongMap:
    case Region::Instruments:
    case Region::Stage:
    case Region::Harmony:
    case Region::Pulse:
    case Region::Log: return Status::Stub;
  }
  return Status::Stub;
}

// --- mask table -------------------------------------------------------------
// MD1 (brand shift): row 0, columns [0, W-12) when W < 150, [0, W-76) when W >= 150.
// MD2 (focus hints): row H-1, columns [0, W-1-len(tierLabel)); the tier label stays
//     compared. The widths are 16, 44, 75, 106, 124, 142, 170 for T6..T0 (the selftest
//     checks them against the snapshots).
// L1 (transport, live): row H-2, replaced by a structural check (compare.cpp).
const std::vector<Mask>& masks() {
  static const char* const kMd1 = "brand shift: ` modconductor ` replaces the reference brand";
  static const char* const kMd2 = "focus-dependent key hints";
  static const std::vector<Mask> table = {
      {"MD1", Region::Chrome, "*", "44x18", 0, 0, 44 - 12, 1, kMd1},
      {"MD1", Region::Chrome, "*", "64x22", 0, 0, 64 - 12, 1, kMd1},
      {"MD1", Region::Chrome, "*", "96x32", 0, 0, 96 - 12, 1, kMd1},
      {"MD1", Region::Chrome, "*", "120x30", 0, 0, 120 - 12, 1, kMd1},
      {"MD1", Region::Chrome, "*", "140x44", 0, 0, 140 - 12, 1, kMd1},
      {"MD1", Region::Chrome, "*", "160x48", 0, 0, 160 - 76, 1, kMd1},
      {"MD1", Region::Chrome, "*", "180x54", 0, 0, 180 - 76, 1, kMd1},

      {"MD2", Region::Chrome, "*", "44x18", 0, -1, 16, 1, kMd2},
      {"MD2", Region::Chrome, "*", "64x22", 0, -1, 44, 1, kMd2},
      {"MD2", Region::Chrome, "*", "96x32", 0, -1, 75, 1, kMd2},
      {"MD2", Region::Chrome, "*", "120x30", 0, -1, 106, 1, kMd2},
      {"MD2", Region::Chrome, "*", "140x44", 0, -1, 124, 1, kMd2},
      {"MD2", Region::Chrome, "*", "160x48", 0, -1, 142, 1, kMd2},
      {"MD2", Region::Chrome, "*", "180x54", 0, -1, 170, 1, kMd2},

      {"L1", Region::Chrome, "*", "*", 0, -2, 0, 1, "live transport: structural check instead"},
  };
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
  const int w = m.w == 0 ? b.w - x : m.w, h = m.h == 0 ? b.h - y : m.h;
  return ui::Rect{b.x + x, b.y + y, std::max(0, w), std::max(0, h)};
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
