#pragma once

// Event log panel (plan 5.3): effects as they fire, newest first. A port of
// `pLog` in docs/design/reference/panels.js. LiveTracker/EventLog (1.4) build and
// merge the entries; this file only draws them. No FTXUI and no libopenmpt here.

#include <span>
#include <string>

#include "ui/event_log.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// "M:SS.t": fmtTime(t) + "." + floor((t mod 1) * 10). Negative times give "0:00.0".
std::string formatLogTime(double seconds);

// "ch04" for one channel, "05" + EN DASH + "08" for a contiguous run, "ch" + MULTIPLICATION
// SIGN + "3" for scattered channels. Channels are 0-based, shown 1-based; the order of
// `chs` does not matter.
std::string channelLabel(std::span<const int> chs);

// Draws the log box and the entries (newest first, at most h-2) into `r`.
void drawEventLog(CellGrid& g, const Rect& r, std::span<const EventLog::Entry> entries);

class LogPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Log; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  Action hitTest(const Rect&, const MouseEvent&, const FrameModel&) const override { return {}; }
};

}  // namespace modconductor::ui
