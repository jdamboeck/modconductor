// Event log panel (plan 5.3). Port of `pLog` in docs/design/reference/panels.js.

#include "ui/panels/log.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "ui/live_tracker.hpp"
#include "ui/palette.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {

std::string formatLogTime(double seconds) {
  if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
  const double frac = seconds - std::floor(seconds);
  const int tenth = std::clamp(static_cast<int>(frac * 10.0), 0, 9);
  return fmtTime(seconds) + "." + std::to_string(tenth);
}

namespace {

std::string labelFor(int first, int last, std::size_t count) {
  if (count == 1) return "ch" + pad2(first + 1);
  if (count == static_cast<std::size_t>(last - first + 1)) return pad2(first + 1) + "–" + pad2(last + 1);
  return "ch×" + std::to_string(count);
}

}  // namespace

std::string channelLabel(std::span<const int> chs) {
  if (chs.empty()) return {};
  const auto [lo, hi] = std::minmax_element(chs.begin(), chs.end());
  return labelFor(*lo, *hi, chs.size());
}

void drawEventLog(CellGrid& g, const Rect& r, std::span<const EventLog::Entry> entries) {
  if (!drawable(r)) return;
  g.box(r.x, r.y, r.w, r.h, "Event log", pal::line, pal::acc, r.w > 50 ? "effects as they fire" : "");
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});
  const int x = r.x + 2;
  const int lines = std::min<int>(r.h - 2, static_cast<int>(entries.size()));
  for (int i = 0; i < lines; ++i) {
    const EventLog::Entry& e = entries[static_cast<std::size_t>(i)];
    const int y = r.y + 1 + i;
    const Rgb tone = i == 0 ? pal::hi : mix(pal::bg, pal::fg, 1.0 - i * 0.07);
    g.text(x, y, formatLogTime(e.t), pal::dim);

    // The channel list is stored ascending, so first/last/count need no sort or copy.
    const std::size_t stored = e.chs.size();
    const std::size_t total = std::max(e.chs.total(), stored);
    std::string label;
    if (stored > 0) {
      label = stored < total ? "ch×" + std::to_string(total)  // not all numbers stored: scattered
                             : labelFor(e.chs[0], e.chs[stored - 1], total);
    }
    g.text(x + 8, y, label, mix(pal::bg, insColor(e.ins), 1.0 - i * 0.06));

    g.text(x + 15, y, e.code.view(), tone);
    std::string desc(e.desc.view());
    if (total > 1) desc += "  ×" + std::to_string(total);
    g.text(x + 20, y, desc, tone, {}, r.w - 23);
  }
}

void LogPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (m.live) {
    drawEventLog(g, r, m.live->log().entries());
  } else {
    drawEventLog(g, r, {});
  }
}

}  // namespace modconductor::ui
