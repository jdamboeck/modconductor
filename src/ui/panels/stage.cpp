// Stereo stage panel (plan 5.1). Port of `pStage` in docs/design/reference/panels.js.

#include "ui/panels/stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "ui/live_tracker.hpp"

namespace modconductor::ui {

namespace stage {

int roundHalfUp(double v) { return static_cast<int>(std::floor(v + 0.5)); }

Geometry geometry(const Rect& r, int nch) {
  Geometry s;
  s.many = nch > 8;
  s.bar_w = s.many ? 1 : 2;
  s.sx0 = r.x + 3;
  s.sw = r.w - 6;
  s.base = r.y + r.h - (s.many ? 6 : 5);
  s.axis = s.base + 1;
  s.maxH = std::max(2, s.base - r.y - 1);
  s.first_label = s.base + 2;
  // Label rows stay above the bottom border (row r.y + r.h - 1).
  s.label_rows = std::clamp(r.y + r.h - 1 - s.first_label, 0, LabelRows::kRows);
  s.centre = s.sx0 + 1 + ((s.sw - 2) >> 1);
  return s;
}

int panToX(float pan01, int sx0, int sw) {
  const double p = std::isnan(pan01) ? 0.5 : std::clamp<double>(pan01, 0.0, 1.0);
  return sx0 + 1 + roundHalfUp(p * (sw - 4));
}

int barHeight(float level, int maxH) {
  const double l = std::isnan(level) ? 0.0 : std::clamp<double>(level, 0.0, 1.0);
  return roundHalfUp(l * maxH);
}

int labelX(int x, int len, bool centred, int sx0, int sw) {
  if (centred) x -= len / 2;
  return std::max(sx0, std::min(x, sx0 + sw - len));
}

bool LabelRows::taken(int row, int col) const {
  return col >= 0 && col < kCols && occ_[static_cast<std::size_t>(row)].test(static_cast<std::size_t>(col));
}

int LabelRows::place(int x, int len, int max_rows) {
  max_rows = std::min(max_rows, kRows);
  for (int row = 0; row < max_rows; ++row) {
    bool free = true;
    for (int q = x - 1; q <= x + len && free; ++q) free = !taken(row, q);
    if (!free) continue;
    for (int q = x; q < x + len; ++q)
      if (q >= 0 && q < kCols) occ_[static_cast<std::size_t>(row)].set(static_cast<std::size_t>(q));
    return row;
  }
  return -1;
}

}  // namespace stage

void drawStage(CellGrid& g, const Rect& r, std::span<const stage::Channel> channels,
               std::span<const Group> groups) {
  if (!drawable(r)) return;
  const int nch = static_cast<int>(channels.size());
  const stage::Geometry s = stage::geometry(r, nch);
  g.box(r.x, r.y, r.w, r.h, "Stereo stage", pal::line, pal::acc,
        r.w > 44 ? (s.many ? "pan × level · by group" : "pan × level") : std::string_view{});

  // Nothing below may touch the border or leave the box.
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});

  g.text(r.x + 2, s.axis, "L", pal::dim);
  g.text(r.x + r.w - 3, s.axis, "R", pal::dim);
  for (int k = 0; k < s.sw - 2; ++k)
    g.set(s.sx0 + 1 + k, s.axis, k == ((s.sw - 2) >> 1) ? U'┼' : U'─', pal::line);

  auto px = [&](const stage::Channel& c) { return stage::panToX(c.pan01, s.sx0, s.sw); };

  for (const stage::Channel& c : channels) {
    const int x = px(c);
    const int hgt = stage::barHeight(c.level, s.maxH);
    const double lev = std::clamp<double>(std::isnan(c.level) ? 0.0 : c.level, 0.0, 1.0);
    const Rgb col = mix(pal::bg, insColor(c.ins), 0.4 + 0.6 * lev);
    for (int j = 0; j < hgt; ++j) {
      const bool top = j == hgt - 1;
      for (int q = 0; q < s.bar_w; ++q) {
        if (!top && g.get(x + q, s.base - j).ch == U'█') continue;
        g.set(x + q, s.base - j, top ? U'▄' : U'█', col);
      }
    }
  }

  stage::LabelRows rows;
  auto label = [&](int x, std::string_view t, Rgb col, float lev) {
    const int len = static_cast<int>(t.size());  // ASCII labels
    const int lx = stage::labelX(x, len, s.many, s.sx0, s.sw);
    const int row = rows.place(lx - r.x, len, s.label_rows);
    if (row < 0) return;
    g.text(lx, s.first_label + row, t, lev > 0.05f ? col : pal::dim);
  };

  if (!s.many) {
    for (int c = 0; c < nch; ++c) {
      char buf[16];
      std::snprintf(buf, sizeof buf, "%02d", c + 1);
      const stage::Channel& ch = channels[static_cast<std::size_t>(c)];
      label(px(ch), buf, insColor(ch.ins), ch.level);
    }
  } else {
    for (const Group& grp : groups) {
      const int lo = std::max(0, grp.from), hi = std::min(nch - 1, grp.to);
      if (hi < lo) continue;
      int sum = 0;
      float lev = 0;
      for (int c = lo; c <= hi; ++c) {
        sum += px(channels[static_cast<std::size_t>(c)]);
        lev = std::max(lev, channels[static_cast<std::size_t>(c)].level);
      }
      const int n = hi - lo + 1;
      label((2 * sum + n) / (2 * n), grp.label, insColor(grp.ins), lev);
    }
  }
}

void StagePanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  std::array<stage::Channel, kMaxChannels> chs;
  std::size_t n = 0;
  if (m.live) {
    for (const ChannelLive& c : m.live->channels()) {
      if (n >= chs.size()) break;
      int ins = c.ins;
      if (ins == 0 && m.song && n < m.song->ch_ins.size()) ins = m.song->ch_ins[n];
      chs[n++] = {c.pan01, c.level, ins};
    }
  } else if (m.song) {
    n = std::min<std::size_t>(chs.size(), static_cast<std::size_t>(std::max(0, m.song->nch)));
    for (std::size_t i = 0; i < n; ++i)
      chs[i] = {0.5f, 0.f, i < m.song->ch_ins.size() ? m.song->ch_ins[i] : 0};
  }
  const std::span<const Group> groups =
      m.song ? std::span<const Group>(m.song->groups) : std::span<const Group>();
  drawStage(g, r, std::span<const stage::Channel>(chs.data(), n), groups);
}

}  // namespace modconductor::ui
