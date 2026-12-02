#pragma once

// Golden harness (1.5): text decoding and the region-by-region comparator.
// There is no update mode: the snapshots are never written.

#include <string>
#include <utility>
#include <string_view>
#include <vector>

#include "golden/masks.hpp"
#include "ui/cell_grid.hpp"
#include "ui/layout.hpp"

namespace modconductor::golden {

using Screen = std::vector<std::u32string>;  // one entry per row, one code point per column

std::u32string decodeLine(std::string_view utf8);
std::string encodeLine(std::u32string_view line);
// Splits at '\n'. A final line without '\n' is kept (shape checks catch it).
Screen decodeScreen(std::string_view text);
// Every line followed by '\n'.
std::string encodeScreen(const Screen& s);
Screen screenOf(const ui::CellGrid& g);

// Empty when text is a valid snapshot of cols x rows (ends with '\n', `rows`
// lines of exactly `cols` code points); else a description of the first fault.
std::string checkSnapshotShape(std::string_view text, int cols, int rows);

// L1: what the transport row (H-2) must look like instead of a character diff.
// Built from the frame that was drawn.
struct TransportExpect {
  std::vector<int> tick_x;  // column of each order's tick (16 for the snapshots' song)
  int cur = 0;              // current order
  int head_x = -1;          // column of the playhead block
  int norders = 16;
};

// Empty when `row` is a valid transport row: elapsed at x=1, total at x=W-6,
// the playhead block at head_x, a tick glyph on every tick column (later
// orders overwrite earlier ones sharing a column) and exactly one heavy tick
// unless it is covered.
std::vector<std::string> checkTransportRow(const std::u32string& row, const TransportExpect& e);

// L1 cross-check against the snapshot's own transport row, independent of the renderer's tick
// function. The snapshot's order starts come from the handoff's simulated timeline (total 3:00,
// the real song is longer), so columns drift towards the right end; they must still agree within
// 10% of the bar, and the first tick must sit on the same column. The playhead block can cover a
// tick in either row. Empty when they agree.
std::vector<std::string> checkTransportTicksAgainstSnapshot(const std::u32string& want_row, const TransportExpect& e);

// Static colour spot checks on the rendered grid, against palette tokens (never the .ans files):
//   box border cells (corners, top and bottom runs, left edge, right edge unless the box is the
//   Playlist, whose right edge carries the scrollbar) are `line`, the focused Playlist box `acc`;
//   panel titles are `acc`; top-border right labels are `dim`; row 0 has bg `head` (after the brand chip).
// `want` (the snapshot) locates the titles and labels. One message per failing cell, formatted
// like formatMismatch ("<set>/<size> row R col C: ...").
std::vector<std::string> checkColours(const std::string& variant, const ui::CellGrid& got, const Screen& want,
                                      const ui::Layout& layout, bool playlist_focused);

// LA1: the now-playing card's meta line is masked in the character diff, because the real app shows
// no artist for XM (D29), which shifts the whole line. This checks it instead. `want` and `got` are the
// card's inner cells of that row (snapshot and render). The snapshot line minus its `dubmood · ` prefix
// must equal the render (spaces trimmed); when the snapshot ends in `…` (truncated) the render must
// start with the text before it. Empty when it holds, else a description.
std::string checkCardMetaLine(std::u32string_view want, std::u32string_view got);

struct CaseSpec {
  std::string variant;  // "4ch" or "18ch"
  int cols = 0, rows = 0;
  ui::Layout layout;
  int nch = 0;
  const TransportExpect* transport = nullptr;  // L1; null = skip the structural check
  // Test hooks: null = the real tables of masks.cpp.
  const std::vector<Mask>* mask_table = nullptr;
  Status (*status_fn)(Region) = nullptr;
};

struct RegionResult {
  enum class Outcome { Pass, Fail, Absent };
  Region region = Region::Chrome;
  Status status = Status::Stub;
  Outcome outcome = Outcome::Pass;
  ui::Rect bounds;           // the region's bounds (what masks are relative to)
  int compared = 0;          // cells compared
  int masked = 0;            // cells skipped by a mask
  int interior_skipped = 0;  // stub regions: cells not compared
  int mismatches = 0;
  std::vector<std::string> details;  // one line per mismatching cell (see formatMismatch)
};

struct CaseResult {
  std::string variant;
  int cols = 0, rows = 0;
  std::vector<RegionResult> regions;
  std::vector<std::string> problems;  // shape faults, L1 faults
  std::vector<std::pair<int, int>> masked_cells;  // (x, y) of every cell a mask skipped
  bool ok() const;
};

CaseResult compareCase(const Screen& want, const Screen& got, const CaseSpec& spec);

// One line per mismatching cell: "18ch/180x54 row 0 col 152: expected 'x' got 'y'\n".
std::string formatMismatch(const std::string& variant, int cols, int rows, int x, int y, char32_t want, char32_t got);

// The render with every masked cell shown as '?' (what golden_out/<set>/<size>.txt holds).
Screen annotateMasks(const Screen& got, const CaseResult& r);

// One line per region: "  chrome       ready  pass  ...".
std::string formatReport(const CaseResult& r);

}  // namespace modconductor::golden
