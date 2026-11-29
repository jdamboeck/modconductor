// Now-playing card: title, meta line, progress, time and order, then one meter
// per channel (up to 6) or a 2-line channel strip. Reference: lines 77-96 of
// drawPlaylistX in docs/design/reference/playlist4.js. Reads only the FrameModel.

#include "ui/panels/now_playing.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "ui/live_tracker.hpp"
#include "ui/palette.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {

int nowPlayingMeterRows(int boxH, int nch) { return boxH >= 32 ? (nch > 6 ? 3 : nch) : 0; }

int nowPlayingCardHeight(int boxH, int nch) { return 8 + nowPlayingMeterRows(boxH, nch); }

namespace {

// Control characters become spaces so a tag cannot move the cursor.
std::string safe(const std::string& s) {
  std::string o = s;
  for (char& c : o) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
  }
  return o;
}

double clamp01(double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }

bool isDrum(const SongInfo& s, int ins) {
  return ins > 0 && std::find(s.drums.begin(), s.drums.end(), ins) != s.drums.end();
}

int bpmOf(const FrameModel& m) {
  double t = m.snap.has_frame ? m.snap.frame.tempo : 0;
  if (!(t > 0) && m.song && !m.song->timeline.empty()) t = m.song->timeline.front().tempo;
  return std::isfinite(t) && t > 0 ? static_cast<int>(std::lround(t)) : 0;
}

}  // namespace

void drawNowPlaying(CellGrid& g, const Rect& card, const FrameModel& m) {
  if (card.w < 3 || card.h <= 0) return;
  const int x = card.x, top = card.y, w = card.w;
  ClipScope clip(g, ClipRect{x + 1, top, w - 2, card.h});

  g.fill(x + 1, top, w - 2, 1, U'─', pal::line);
  if (card.h < 2) return;
  g.text(x + 2, top + 1, "NOW PLAYING", pal::faint);
  if (!m.song) return;
  const SongInfo& s = *m.song;
  const Frame& f = m.snap.frame;
  const bool live = m.snap.has_frame;

  g.text(x + 2, top + 2, safe(s.title), pal::hi, {}, w - 4);

  std::string meta;
  if (!s.artist.empty()) meta = safe(s.artist) + " · ";
  meta += safe(s.type) + " · " + std::to_string(s.nch) + " ch";
  if (const int bpm = bpmOf(m); bpm > 0) meta += " · " + std::to_string(bpm) + " bpm";
  g.text(x + 2, top + 3, meta, pal::dim, {}, w - 4);

  const double pos = live && std::isfinite(f.pos_s) ? std::max(0.0, f.pos_s) : 0.0;
  const int bw = w - 4;
  int p = 0;
  if (s.duration_s > 0) p = static_cast<int>(std::floor(pos / s.duration_s * bw));
  p = std::clamp(p, 0, std::max(bw, 0));
  for (int i = 0; i < bw; ++i) g.set(x + 2 + i, top + 4, i < p ? U'━' : U'─', i < p ? pal::acc : pal::faint);

  g.text(x + 2, top + 5, fmtTime(pos) + " / " + fmtTime(s.duration_s), pal::fg);
  g.rtext(x + w - 3, top + 5, "ord " + pad2(live ? f.order + 1 : 1) + "/" + pad2(s.norders), pal::dim);

  const int mrows = card.h - 6;
  if (mrows <= 0) return;
  const int nch = s.nch;
  const ChannelLive none{};
  auto chan = [&](int c) -> const ChannelLive& { return m.live ? m.live->channel(c) : none; };
  auto insOf = [&](int c) {
    const int ci = chan(c).ins;
    if (ci > 0) return ci;
    return c < static_cast<int>(s.ch_ins.size()) ? s.ch_ins[static_cast<std::size_t>(c)] : 0;
  };

  if (nch > 6) {
    const int cwid = std::max(1, std::min(3, (w - 4) / std::max(nch, 1)));
    static constexpr char32_t SB[9] = {U' ', U'▁', U'▂', U'▃', U'▄', U'▅', U'▆', U'▇', U'█'};
    const int xmax = x + w - 3;  // last inner column
    for (int c = 0; c < nch; ++c) {
      const int cx = x + 2 + c * cwid;
      if (cx > xmax) break;
      const double lev = clamp01(chan(c).level);
      const Rgb col = fade(insColor(insOf(c)), 0.5 + lev / 2);
      const int hp = static_cast<int>(std::lround(lev * 16));
      const int cols = cwid - (cwid > 1 ? 1 : 0);
      for (int q = 0; q < cols && cx + q <= xmax; ++q) {
        g.set(cx + q, top + 6, SB[std::clamp(hp - 8, 0, 8)], col);
        if (mrows > 1) g.set(cx + q, top + 7, hp > 0 ? SB[std::clamp(hp, 0, 8)] : U'▁', hp > 0 ? col : pal::line);
      }
      if (mrows > 2 && (c == 0 || (c + 1) % 5 == 0 || c == nch - 1))
        g.text(cx, top + 8, std::to_string(c + 1), pal::dim, {}, xmax + 1 - cx);
    }
    return;
  }

  const int rows = std::min(mrows, nch);
  const int barw = std::max(0, std::min(20, w - 16));
  for (int c = 0; c < rows; ++c) {
    const int y = top + 6 + c;
    const ChannelLive& cl = chan(c);
    const double lev = clamp01(cl.level);
    const int ins = insOf(c);
    const Rgb col = insColor(ins);
    const int mm = static_cast<int>(std::lround(lev * 20));
    g.text(x + 2, y, "ch" + pad2(c + 1), pal::dim);
    for (int k = 0; k < barw; ++k)
      g.set(x + 7 + k, y, k < mm ? U'█' : U'░', k < mm ? fade(col, 0.5 + lev / 2) : pal::line);
    if (cl.note > 0 && lev > 0.03)
      g.text(x + std::min(29, w - 7), y, isDrum(s, ins) ? std::string("hit") : noteName(cl.note), col);
  }
}

}  // namespace modconductor::ui
