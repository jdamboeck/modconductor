#pragma once

// Song map panel (issue 3.1): orders x map rows of note density, in three modes
// (channels / groups / one summary row), the playhead, the order cursor, row
// selection and mute / solo with markers. Port of pSongMap in
// docs/design/reference/panels.js. No FTXUI and no libopenmpt here: draw reads
// only the FrameModel (one Snapshot, the immutable SongInfo, the LiveTracker).

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/snapshot.hpp"
#include "core/song_info.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

enum class MapMode { Channels, Groups, Summary };

// Everything that places the map's cells; depends only on the box size, the
// song shape, the current order, the order cursor and the expand flag.
struct MapGeometry {
  MapMode mode = MapMode::Groups;
  int rows = 0;   // drawn rows (1 for the summary)
  int rowH = 1;   // lines per row, 1..6
  int cw = 4;     // columns per order (glyph columns + one gap)
  int o0 = 0;     // first visible order
  int n = 0;      // visible orders
  bool showLeft = false;   // '‹' (orders before o0)
  bool showRight = false;  // '›' (orders after the window)
};

// `cursor` shifts the window by the smallest amount that brings it in; pass
// `cur` when there is no separate cursor.
MapGeometry mapGeometry(int w, int h, int nch, int nGroups, int nOrders, int cur, int cursor, bool expand);

// "18 ch in 7 groups · 16 orders", "4 ch · 16 orders", "all 18 ch combined · 16 orders";
// empty when w <= 70.
std::string mapRightLabel(MapMode mode, int nch, int nGroups, int nOrders, int w);

// rowH == 1: '·' for 0, then '░' '▒' '▓' '█' at .25 / .5 / .75.
char32_t mapShadeGlyph(double v);
// rowH > 1: glyph of `line` (0 = top) of a bar for v in 0..1; '·' on the bottom line when v == 0.
char32_t mapBarGlyph(double v, int rowH, int line);

// Marker of a map row, derived from the mute flags alone.
enum class RowMark { None, Muted, Soloed, Partial };
// The row's channels are `from..to` (0-based, inclusive) of `nch`.
RowMark mapRowMark(const std::array<bool, kMaxChannels>& mute, int nch, int from, int to);

// Panel action codes (Action::Kind::Panel, owner SongMap).
enum MapCode : int {
  kMapSelect = 1,        // a = row
  kMapToggleExpand = 2,  // the `[g] ...` label
  kMapCell = 3,          // a = row, b = order: selects the row and jumps to the order
  kMapCursor = 4,        // a = +-1: the mouse wheel moves the order cursor
};

class SongMapPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::SongMap; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  Action hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const override;
  bool onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;
  void apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;
  void hints(const FrameModel& m, std::vector<KeyHint>& out) const override;

 private:
  struct RowDef {
    int from = 0, to = 0, ins = 0;  // channels from..to, 0-based
    std::string label;
  };
  // Static per (song, mode): the rows and the summed density per row.
  struct Cache {
    std::shared_ptr<const SongInfo> song;
    MapMode mode = MapMode::Groups;
    std::vector<RowDef> rows;
    std::vector<std::vector<std::array<int, 16>>> agg;  // [row][order][slice]
    std::vector<int> max_f;                             // [row], at least 1
  };

  const Cache& cacheFor(const FrameModel& m, MapMode mode) const;
  // The order cursor the frame shows: the current order unless the map has
  // focus and the user moved it. `claim` also drops a stale cursor from UiState.
  int cursorFor(const FrameModel& m, int cur, int nOrders) const;
  void claimCursor(const FrameModel& m, UiState& ui) const;
  void toggleExpand(const Rect& r, const FrameModel& m, UiState& ui) const;
  void setMuteRow(const FrameModel& m, const Cache& c, int row, Commands& cmd) const;

  mutable Cache cache_;
  mutable std::uint64_t gen_seen_ = 0;
  mutable bool cursor_stale_ = false;
};

}  // namespace modconductor::ui
