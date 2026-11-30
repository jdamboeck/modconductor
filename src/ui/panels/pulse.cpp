// Pulse panel (plan 5.2). Port of `pPulse` in docs/design/reference/panels.js.

#include "ui/panels/pulse.hpp"

#include <algorithm>
#include <cmath>

#include "ui/live_tracker.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {

namespace pulse {

int beatOf(int row) { return (std::max(0, row) / kRowsPerBeat) % kBeatsPerBar; }

std::string rowText(int row, int pattern_rows) {
  row = std::max(0, row);
  if (pattern_rows <= 0) pattern_rows = 64;
  const int bars = std::max(1, (pattern_rows + kRowsPerBar - 1) / kRowsPerBar);
  return "bar " + std::to_string(row / kRowsPerBar + 1) + "/" + std::to_string(bars) + "  beat " +
         std::to_string(beatOf(row) + 1) + "/" + std::to_string(kBeatsPerBar) + "  row " + hex2(row);
}

int blockWidth(int w) { return std::max(3, (w - 4) / 4 - 1); }

std::string tickBar(int speed, int tick, int max_cells) {
  std::string s;
  const int n = std::min(speed, max_cells);
  for (int k = 0; k < n; ++k) s += k <= tick ? "█" : "░";
  return s;
}

std::string rightLabel(double tempo, int speed) {
  const long bpm = std::isfinite(tempo) ? std::lround(tempo) : 0;
  return std::to_string(bpm) + " bpm · spd " + std::to_string(speed);
}

bool showRightLabel(int w) { return w > 34; }

bool hasDrumRow(int h) { return h >= 12; }

int drumsThatFit(int w, int count) {
  // Drum i occupies columns x+i*8 .. x+i*8+4 with x = box.x+2; the last inner column is box.x+w-2.
  const int avail = w - 3;  // columns from x to the last inner column, inclusive
  if (avail < kDrumWidth) return 0;
  return std::min(count, (avail - kDrumWidth) / kDrumStride + 1);
}

}  // namespace pulse

void PulsePanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  const Frame& f = m.snap.frame;
  const bool have = m.snap.has_frame;
  const int row = have ? std::max(0, f.row) : 0;
  const int speed = have ? std::max(0, f.speed) : 0;

  g.box(r.x, r.y, r.w, r.h, "Pulse", pal::line, pal::acc,
        pulse::showRightLabel(r.w) ? pulse::rightLabel(have ? f.tempo : 0, speed) : std::string{});

  // Nothing below may touch the border or leave the box.
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});

  const int x = r.x + 2, y = r.y + 1;
  int pattern_rows = 0;
  if (m.song && have && f.pattern >= 0 && static_cast<std::size_t>(f.pattern) < m.song->patterns.size())
    pattern_rows = m.song->patterns[static_cast<std::size_t>(f.pattern)].rows;

  g.text(x, y + 1, pulse::rowText(row, pattern_rows), pal::fg, {}, r.w - 4);

  const int beat = pulse::beatOf(row);
  const int bw = pulse::blockWidth(r.w);
  for (int bb = 0; bb < pulse::kBeatsPerBar; ++bb)
    for (int k = 0; k < 3; ++k)
      g.fill(x + bb * (bw + 1), y + 3 + k, bw, 1, bb == beat ? U'█' : U'░', bb == beat ? pal::acc : pal::line);

  g.text(x, y + 7, "tick ", pal::dim);
  const int tick = m.live ? m.live->tick() : 0;
  g.text(x + 5, y + 7, pulse::tickBar(speed, tick, std::max(0, r.x + r.w - 2 - (x + 5) + 1)), pal::acc);

  if (pulse::hasDrumRow(r.h) && m.song) {
    const std::vector<int>& drums = m.song->drums;
    const int n = pulse::drumsThatFit(r.w, static_cast<int>(drums.size()));
    for (int i = 0; i < n; ++i) {
      const int ins = drums[static_cast<std::size_t>(i)];
      const float lev = m.live ? m.live->instLevel(ins) : 0.f;
      const bool on = lev > 0.05f;
      g.text(x + i * pulse::kDrumStride, y + 9, hex2(ins) + (on ? " ██" : " ··"), on ? insColor(ins) : pal::dim);
    }
  }
}

}  // namespace modconductor::ui
