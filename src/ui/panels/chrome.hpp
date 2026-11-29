#pragma once

// Conductor chrome: header (row 0), transport (row H-2) and key hints
// (row H-1). Port of drawChrome in docs/design/reference/engine.js, with the
// ` modconductor ` brand, focus-dependent hints and the loop marker as
// intentional deviations. No FTXUI and no libopenmpt here.

#include <span>
#include <string_view>
#include <vector>

#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// Chrome hit codes (Action::code with owner Chrome).
enum ChromeCode : int { kChromePause = 1, kChromeOrder = 2, kChromeSeek = 3 };

inline constexpr std::string_view kBrand = " modconductor ";
inline constexpr int kTitleX = 15;  // brand width + 1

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
