#pragma once

// Conductor chrome: header (row 0), transport (row H-2) and key hints
// (row H-1). Port of drawChrome in docs/design/reference/engine.js, with the
// ` modconductor ` brand, focus-dependent hints and the loop marker as
// intentional deviations. No FTXUI and no libopenmpt here.

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/snapshot.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// Chrome hit codes (Action::code with owner Chrome).
enum ChromeCode : int { kChromePause = 1, kChromeOrder = 2, kChromeSeek = 3 };

inline constexpr std::string_view kBrand = " modconductor ";
inline constexpr int kTitleX = 15;  // brand width + 1

// --- Pure placement, for tests -------------------------------------------------
// Every width is in display cells (cell_grid's displayWidth), never bytes.

// Header text fields. Empty fields are skipped, so the line never shows "·  ·".
struct HeaderFields {
  std::string_view title, artist, tracker, type;
  int nch = 0, nins = 0, npat = 0;
};
// The live right-side block, shown from 150 columns on: `ord 07/16  pat 00  ...`.
struct HeaderPos {
  int order = 1;  // 1-based, as shown
  int norders = 0;
  int pattern = 0, row = 0, speed = 0;
  double tempo = 0;
};
struct HeaderSpec {
  std::string_view brand = kBrand;
  bool any = true;  // false: nothing but the brand (and the chip) is drawn
  HeaderFields fields;
  std::optional<HeaderPos> pos;
  bool paused = false, loop = false;
  PlaybackError error = PlaybackError::none;
};

// "· artist · tracker · type · N ch · N ins · N pat" without the empty fields.
std::string headerInfoText(const HeaderFields& f);
// Draws row 0 of g: brand, title, info, chip, right block, button, loop marker.
// Title plus info end at W-12 (W-76 from 150 columns); the right-side items are
// never overwritten.
void drawHeaderRow(CellGrid& g, const HeaderSpec& spec);

// Key-hint row placement: the reference loop, which skips a pair that does not fit
// and keeps going. `label` is the tier label; it is drawn right-aligned at W-2 when
// it fits and always wins over the hints.
struct PlacedHint {
  int x = 0;  // column of the key; the action follows after one space
  KeyHint hint;
};
struct HintPlan {
  std::vector<PlacedHint> hints;
  int labelX = -1;  // -1: the label is not drawn
};
void hintLayout(int W, std::string_view label, std::span<const KeyHint> pairs, HintPlan& out);
// Draws the plan of hintLayout into row y.
void drawHintRow(CellGrid& g, int y, std::string_view label, std::span<const KeyHint> pairs);

// Song length for the transport: SongInfo duration, else the scanned track's;
// 0 when unknown.
double songTotal(const FrameModel& m);
// Order start seconds: m.order_start_s when set, else SongInfo's.
std::span<const double> orderStarts(const FrameModel& m);
// Column of an order tick for start time t.
int transportTickX(const TransportGeom& t, double start_s);

// Global hint pairs around the focused panel's pairs (search mode has its own).
void collectHints(const FrameModel& m, const Panel& focused, std::vector<KeyHint>& out);

void drawHeader(CellGrid& g, const FrameModel& m, std::vector<Hit>& hits);
TransportGeom drawTransport(CellGrid& g, const FrameModel& m, std::vector<Hit>& hits);
void drawHints(CellGrid& g, const FrameModel& m, std::span<const KeyHint> hints);

}  // namespace modconductor::ui
