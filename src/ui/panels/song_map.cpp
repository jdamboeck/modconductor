// Song map panel (issue 3.1). Port of pSongMap in docs/design/reference/panels.js,
// with the plan's additions: focus border, order cursor, selected row, mute and
// solo markers. draw() reads only the FrameModel; Player calls go through Commands.

#include "ui/panels/song_map.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "ui/live_tracker.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {

namespace {

constexpr int kLabelW = 6;  // label column: lx = X+2, text max width 5
constexpr int kGapX = 7;    // marker column (gap between label and cells)
constexpr int kToggleX = 13;

int roundHalfUp(double v) { return static_cast<int>(std::floor(v + 0.5)); }

int numOrders(const SongInfo& s) { return s.norders; }

Action mapAction(int code, int a = 0, int b = 0) {
  Action r;
  r.kind = Action::Kind::Panel;
  r.owner = PanelId::SongMap;
  r.code = code;
  r.a = a;
  r.b = b;
  return r;
}

struct CurPos {
  int order = 0, row = 0, pattern_rows = 64;
};

CurPos curPos(const FrameModel& m, const SongInfo& s) {
  CurPos c;
  const int no = std::max(1, numOrders(s));
  if (m.snap.has_frame) {
    c.order = clamp(m.snap.frame.order, 0, no - 1);
    c.row = std::max(0, m.snap.frame.row);
  }
  int pat = m.snap.has_frame ? m.snap.frame.pattern : -1;
  if (pat < 0 || pat >= static_cast<int>(s.patterns.size())) {
    pat = c.order < static_cast<int>(s.order_pattern.size()) ? s.order_pattern[static_cast<std::size_t>(c.order)] : -1;
  }
  if (pat >= 0 && pat < static_cast<int>(s.patterns.size()) && s.patterns[static_cast<std::size_t>(pat)].rows > 0) {
    c.pattern_rows = s.patterns[static_cast<std::size_t>(pat)].rows;
  }
  c.row = std::min(c.row, c.pattern_rows - 1);
  return c;
}

bool isMuted(const FrameModel& m, int ch) {
  return ch >= 0 && ch < kMaxChannels && m.snap.mute[static_cast<std::size_t>(ch)];
}

}  // namespace

// --- pure helpers --------------------------------------------------------------

namespace {
// The selected row re-expressed for `to` when the mode changed without `g` (for example a resize).
int remapSel(const SongInfo& s, int sel, int from, MapMode to) {
  sel = std::max(0, sel);
  if (from < 0 || from == static_cast<int>(to)) return sel;
  const MapMode f = static_cast<MapMode>(from);
  if (f == MapMode::Groups && to == MapMode::Channels)
    return sel < static_cast<int>(s.groups.size()) ? s.groups[static_cast<std::size_t>(sel)].from : 0;
  if (f == MapMode::Channels && to == MapMode::Groups) {
    int gi = 0;
    for (int i = 0; i < static_cast<int>(s.groups.size()); ++i) {
      const Group& gr = s.groups[static_cast<std::size_t>(i)];
      if (sel >= gr.from && sel <= gr.to) gi = i;
    }
    return gi;
  }
  return 0;  // to or from the summary
}
}  // namespace

MapGeometry mapGeometry(int w, int h, int nch, int nGroups, int nOrders, int cur, int cursor, bool expand) {
  MapGeometry g;
  const int avail = h - 3;
  g.mode = (nch <= 8 || expand) ? MapMode::Channels : MapMode::Groups;
  int rows = g.mode == MapMode::Channels ? nch : nGroups;
  if (g.mode == MapMode::Channels && rows > avail && nGroups > 0 && nGroups <= avail) {
    g.mode = MapMode::Groups;
    rows = nGroups;
  }
  if (rows > avail || rows <= 0) {
    g.mode = MapMode::Summary;
    rows = 1;
  }
  g.rows = rows;
  g.rowH = clamp(std::max(0, avail) / rows, 1, 6);

  const int availW = std::max(0, w - kLabelW - 4);
  if (nOrders <= 0) {
    g.cw = 4;
    return g;
  }
  g.cw = std::min(9, availW / nOrders);
  g.n = nOrders;
  g.o0 = 0;
  if (g.cw < 4) {
    g.cw = 4;
    g.n = std::max(1, availW / 4);
    g.o0 = clamp(cur - g.n / 2, 0, std::max(0, nOrders - g.n));
    if (cursor < g.o0) g.o0 = std::max(0, cursor);
    else if (cursor >= g.o0 + g.n) g.o0 = std::min(cursor - g.n + 1, std::max(0, nOrders - g.n));
  }
  g.showLeft = g.o0 > 0;
  g.showRight = g.o0 + g.n < nOrders;
  return g;
}

std::string mapRightLabel(MapMode mode, int nch, int nGroups, int nOrders, int w) {
  if (w <= 70) return {};
  std::string s;
  switch (mode) {
    case MapMode::Groups: s = std::to_string(nch) + " ch in " + std::to_string(nGroups) + " groups"; break;
    case MapMode::Summary: s = "all " + std::to_string(nch) + " ch combined"; break;
    case MapMode::Channels: s = std::to_string(nch) + " ch"; break;
  }
  return s + " · " + std::to_string(nOrders) + " orders";
}

char32_t mapShadeGlyph(double v) {
  if (v <= 0) return U'·';
  if (v < 0.25) return U'░';
  if (v < 0.5) return U'▒';
  if (v < 0.75) return U'▓';
  return U'█';
}

char32_t mapBarGlyph(double v, int rowH, int line) {
  static constexpr char32_t kGl4[9] = {U' ', U'▁', U'▂', U'▃', U'▄', U'▅', U'▆', U'▇', U'█'};
  if (v <= 0 && line == rowH - 1) return U'·';
  const int hpx = std::max(1, roundHalfUp(v * (rowH - 0.5) * 8));
  return kGl4[clamp(hpx - (rowH - 1 - line) * 8, 0, 8)];
}

RowMark mapRowMark(const std::array<bool, kMaxChannels>& mute, int nch, int from, int to) {
  nch = std::min(nch, kMaxChannels);
  from = std::max(0, from);
  to = std::min(to, nch - 1);
  if (from > to) return RowMark::None;
  const int inCount = to - from + 1, outCount = nch - inCount;
  int inMuted = 0, outMuted = 0;
  for (int c = 0; c < nch; ++c) {
    if (!mute[static_cast<std::size_t>(c)]) continue;
    if (c >= from && c <= to) ++inMuted;
    else ++outMuted;
  }
  if (inMuted == inCount) return RowMark::Muted;
  if (inMuted == 0 && outCount > 0 && outMuted == outCount) return RowMark::Soloed;
  if (inMuted > 0) return RowMark::Partial;
  return RowMark::None;
}

// --- cache and cursor ----------------------------------------------------------

const SongMapPanel::Cache& SongMapPanel::cacheFor(const FrameModel& m, MapMode mode) const {
  if (cache_.song == m.song && cache_.mode == mode && !cache_.rows.empty()) return cache_;
  const SongInfo& s = *m.song;
  Cache c;
  c.song = m.song;
  c.mode = mode;
  switch (mode) {
    case MapMode::Channels:
      for (int ch = 0; ch < s.nch; ++ch) {
        const int ins = ch < static_cast<int>(s.ch_ins.size()) ? s.ch_ins[static_cast<std::size_t>(ch)] : 0;
        c.rows.push_back({ch, ch, ins, "ch" + pad2(ch + 1)});
      }
      break;
    case MapMode::Groups:
      for (const Group& gr : s.groups) c.rows.push_back({gr.from, gr.to, gr.ins, gr.label});
      break;
    case MapMode::Summary: c.rows.push_back({0, s.nch - 1, 0, "all"}); break;
  }
  const int no = numOrders(s);
  const int nfine = static_cast<int>(s.fine.size());
  c.agg.assign(c.rows.size(), std::vector<std::array<int, 16>>(static_cast<std::size_t>(std::max(0, no))));
  c.max_f.assign(c.rows.size(), 1);
  for (std::size_t r = 0; r < c.rows.size(); ++r) {
    for (int o = 0; o < no; ++o) {
      auto& dst = c.agg[r][static_cast<std::size_t>(o)];
      dst.fill(0);
      if (o >= nfine) continue;
      const auto& fo = s.fine[static_cast<std::size_t>(o)];
      for (int ch = c.rows[r].from; ch <= c.rows[r].to; ++ch) {
        if (ch < 0 || ch >= static_cast<int>(fo.size())) continue;
        for (std::size_t k = 0; k < 16; ++k) dst[k] += fo[static_cast<std::size_t>(ch)][k];
      }
      for (int v : dst) c.max_f[r] = std::max(c.max_f[r], v);
    }
  }
  cache_ = std::move(c);
  return cache_;
}

int SongMapPanel::cursorFor(const FrameModel& m, int cur, int nOrders) const {
  if (m.snap.song_generation != gen_seen_) {
    gen_seen_ = m.snap.song_generation;
    cursor_stale_ = true;
  }
  if (m.ui.focus != Focus::SongMap) cursor_stale_ = true;
  if (cursor_stale_ || m.ui.map_cursor < 0) return cur;
  return clamp(m.ui.map_cursor, 0, std::max(0, nOrders - 1));
}

void SongMapPanel::claimCursor(const FrameModel& m, UiState& ui) const {
  if (m.snap.song_generation != gen_seen_) {
    gen_seen_ = m.snap.song_generation;
    cursor_stale_ = true;
  }
  if (cursor_stale_) {
    ui.map_cursor = -1;
    cursor_stale_ = false;
  }
}

// --- draw ----------------------------------------------------------------------

void SongMapPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  const bool focused = m.ui.focus == Focus::SongMap;
  const SongInfo* sp = m.song.get();
  if (!sp || sp->nch <= 0 || numOrders(*sp) <= 0) {
    drawPanelBox(g, r, "Song map", focused);
    return;
  }
  const SongInfo& s = *sp;
  const int no = numOrders(s);
  const int ngroups = static_cast<int>(s.groups.size());
  const CurPos cp = curPos(m, s);
  const int cursor = cursorFor(m, cp.order, no);
  const MapGeometry geo = mapGeometry(r.w, r.h, s.nch, ngroups, no, cp.order, cursor, m.ui.map_expand);
  const Cache& cache = cacheFor(m, geo.mode);
  const int X = r.x, Y = r.y;

  ClipScope clip(g, ClipRect{r.x, r.y, r.w, r.h});
  g.box(X, Y, r.w, r.h, "Song map", focused ? pal::acc : pal::line, pal::acc,
        mapRightLabel(geo.mode, s.nch, ngroups, no, r.w));
  if (s.nch > 8) {
    const std::string tg = geo.mode == MapMode::Channels ? "[g] group" : "[g] expand";
    g.text(X + kToggleX, Y, " " + tg + " ", pal::dim, {}, std::max(0, r.w - kToggleX - 1));
  }

  const int cx0 = X + 2 + kLabelW;
  const int cw = geo.cw;

  // Header row: order numbers (1-based), pattern from cw >= 7.
  for (int o = geo.o0; o < geo.o0 + geo.n; ++o) {
    const int Xo = cx0 + (o - geo.o0) * cw;
    const bool isCur = o == cp.order;
    int pat = o < static_cast<int>(s.order_pattern.size()) ? s.order_pattern[static_cast<std::size_t>(o)] : -1;
    if (pat < 0 || pat >= static_cast<int>(s.patterns.size())) pat = -1;
    const std::string txt = (cw >= 7 && pat >= 0) ? pad2(o + 1) + "·p" + hex2(pat) : pad2(o + 1);
    if (isCur) g.text(Xo, Y + 1, txt, pal::hi, pal::sel, cw - 1);
    else g.text(Xo, Y + 1, txt, focused && o == cursor ? pal::acc : pal::dim, {}, cw - 1);
  }
  if (geo.showLeft) g.text(cx0 - 2, Y + 1, "‹", pal::dim);
  if (geo.showRight) g.text(cx0 + geo.n * cw - 1, Y + 1, "›", pal::dim);

  const int curSlice = slice_of(cp.row, cp.pattern_rows);
  const int sel = clamp(remapSel(s, m.ui.map_sel_row, m.ui.map_sel_mode, geo.mode), 0, static_cast<int>(cache.rows.size()) - 1);
  const Rgb hereBg = mix(pal::bg, pal::hi, 0.25);

  for (int gi = 0; gi < static_cast<int>(cache.rows.size()); ++gi) {
    const RowDef& row = cache.rows[static_cast<std::size_t>(gi)];
    const int y0 = Y + 2 + gi * geo.rowH;
    const Rgb col = geo.mode == MapMode::Summary ? pal::acc : insColor(row.ins);
    float lev = 0;
    if (m.live) {
      for (int c = row.from; c <= row.to; ++c) lev = std::max(lev, m.live->level(c));
    }
    const RowMark mark = mapRowMark(m.snap.mute, s.nch, row.from, row.to);
    const bool muted = mark == RowMark::Muted;
    const int ly = y0 + (geo.rowH - 1) / 2;

    Rgb lc = lev > 0.05f ? fade(col, 0.6 + lev * 0.4) : mix(pal::bg, col, 0.75);
    if (muted) lc = pal::faint;
    if (focused && gi == sel) {
      std::string padded = row.label;
      while (static_cast<int>(padded.size()) < kLabelW - 1) padded += ' ';
      g.text(X + 2, ly, padded, pal::bg, col, kLabelW - 1);
    } else {
      g.text(X + 2, ly, row.label, lc, {}, kLabelW - 1);
    }
    const int nchRow = row.to - row.from + 1;
    if (geo.mode == MapMode::Groups && geo.rowH >= 2 && nchRow > 1) {
      g.text(X + 2, ly + 1, std::to_string(nchRow) + "ch", pal::faint);
    }
    if (mark == RowMark::Muted) g.set(X + kGapX, ly, U'M', pal::fg);
    else if (mark == RowMark::Soloed) g.set(X + kGapX, ly, U'S', pal::acc);
    else if (mark == RowMark::Partial) g.set(X + kGapX, ly, U'M', pal::dim);

    const double maxF = cache.max_f[static_cast<std::size_t>(gi)];
    for (int o = geo.o0; o < geo.o0 + geo.n; ++o) {
      const int X2 = cx0 + (o - geo.o0) * cw;
      const bool isC = o == cp.order, past = o < cp.order;
      Rgb oc = col;
      if (geo.mode == MapMode::Channels && o < static_cast<int>(s.dom_ins.size()) &&
          row.from < static_cast<int>(s.dom_ins[static_cast<std::size_t>(o)].size())) {
        oc = insColor(s.dom_ins[static_cast<std::size_t>(o)][static_cast<std::size_t>(row.from)]);
      }
      const double t = isC ? 1.0 : past ? 0.7 : 0.88;
      const Rgb filled = muted ? pal::faint : mix(pal::bg, oc, t);
      const auto& A = cache.agg[static_cast<std::size_t>(gi)][static_cast<std::size_t>(o)];
      for (int k = 0; k < cw - 1; ++k) {
        const int sl = k * 16 / (cw - 1);
        const double v = A[static_cast<std::size_t>(sl)] / maxF;
        const bool here = isC && sl == curSlice;
        const Rgb cc = v == 0 ? pal::line : filled;
        const OptRgb bgc = here ? OptRgb(hereBg) : isC ? OptRgb(pal::sel) : OptRgb();
        if (geo.rowH == 1) {
          g.set(X2 + k, y0, mapShadeGlyph(v), cc, bgc);
          continue;
        }
        for (int line = 0; line < geo.rowH; ++line) g.set(X2 + k, y0 + line, mapBarGlyph(v, geo.rowH, line), cc, bgc);
      }
    }
  }

  // Playhead on the bottom border.
  if (cp.order >= geo.o0 && cp.order < geo.o0 + geo.n) {
    g.set(cx0 + (cp.order - geo.o0) * cw + cp.row * (cw - 1) / cp.pattern_rows, Y + r.h - 1, U'▲', pal::acc);
  }
}

// --- mouse ---------------------------------------------------------------------

Action SongMapPanel::hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const {
  using MK = MouseEvent::Kind;
  if (!drawable(r) || !m.song) return {};
  const SongInfo& s = *m.song;
  if (s.nch <= 0 || numOrders(s) <= 0) return {};
  if (e.kind == MK::Drag || e.kind == MK::Release) return {};
  if (!r.contains(e.x, e.y)) return {};
  if (e.kind == MK::WheelUp) return mapAction(kMapCursor, -1);
  if (e.kind == MK::WheelDown) return mapAction(kMapCursor, 1);
  if (e.kind == MK::Press && e.button != MouseEvent::Button::Left) return {};

  const int no = numOrders(s);
  const CurPos cp = curPos(m, s);
  const int cursor = cursorFor(m, cp.order, no);
  const MapGeometry geo =
      mapGeometry(r.w, r.h, s.nch, static_cast<int>(s.groups.size()), no, cp.order, cursor, m.ui.map_expand);
  const int X = r.x, Y = r.y, cx0 = X + 2 + kLabelW;

  if (e.y == Y) {
    if (s.nch > 8) {
      const int len = (geo.mode == MapMode::Channels ? 9 : 10) + 2;  // "[g] group" / "[g] expand"
      if (e.x >= X + kToggleX && e.x < X + kToggleX + len) return mapAction(kMapToggleExpand);
    }
    return {};
  }
  const int rel = e.x - cx0;
  const int slot = rel >= 0 ? rel / geo.cw : -1;
  const bool inCol = slot >= 0 && slot < geo.n && rel % geo.cw < geo.cw - 1;
  const int order = geo.o0 + slot;
  if (e.y == Y + 1) {
    if (!inCol) return {};
    Action a;
    a.kind = Action::Kind::SeekOrder;
    a.a = order;
    return a;
  }
  const int line = e.y - (Y + 2);
  if (line < 0 || line >= geo.rows * geo.rowH) return {};
  const int row = line / geo.rowH;
  if (inCol) return mapAction(kMapCell, row, order);
  if (e.x >= X + 1 && e.x < cx0) return mapAction(kMapSelect, row);
  return {};
}

// --- keys and actions ----------------------------------------------------------

void SongMapPanel::toggleExpand(const Rect& r, const FrameModel& m, UiState& ui) const {
  if (!m.song || m.song->nch <= 8) return;
  const SongInfo& s = *m.song;
  const CurPos cp = curPos(m, s);
  const MapGeometry old = mapGeometry(r.w, r.h, s.nch, static_cast<int>(s.groups.size()), numOrders(s), cp.order,
                                      cp.order, ui.map_expand);
  const bool expand = !ui.map_expand;
  // The layout grows or shrinks the box with the flag, so the new mode is judged on the new box.
  Rect nr = r;
  if (m.layout.cols > 0) {
    const Layout nl = computeLayout(m.layout.cols, m.layout.rows, frameMapRows(&s, expand));
    if (const auto& b = nl.box(BoxId::Map)) nr = *b;
  }
  const MapGeometry now = mapGeometry(nr.w, nr.h, s.nch, static_cast<int>(s.groups.size()), numOrders(s), cp.order,
                                      cp.order, expand);
  const int sel = remapSel(s, ui.map_sel_row, ui.map_sel_mode, old.mode);
  if (old.mode == MapMode::Groups && now.mode == MapMode::Channels) {
    ui.map_sel_row = sel < static_cast<int>(s.groups.size()) ? s.groups[static_cast<std::size_t>(sel)].from : 0;
  } else if (old.mode == MapMode::Channels && now.mode == MapMode::Groups) {
    int gi = 0;
    for (int i = 0; i < static_cast<int>(s.groups.size()); ++i) {
      const Group& gr = s.groups[static_cast<std::size_t>(i)];
      if (sel >= gr.from && sel <= gr.to) gi = i;
    }
    ui.map_sel_row = gi;
  } else if (old.mode == MapMode::Summary || now.mode == MapMode::Summary) {
    ui.map_sel_row = 0;
  }
  ui.map_sel_mode = static_cast<int>(now.mode);
  ui.map_expand = expand;
}

void SongMapPanel::setMuteRow(const FrameModel& m, const Cache& c, int row, Commands& cmd) const {
  const RowDef& d = c.rows[static_cast<std::size_t>(row)];
  bool all = true;
  for (int ch = d.from; ch <= d.to; ++ch) all = all && isMuted(m, ch);
  for (int ch = d.from; ch <= d.to; ++ch) cmd.setMute(ch, !all);
}

bool SongMapPanel::onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
  using K = KeyEvent::Key;
  if (!m.song || m.song->nch <= 0 || numOrders(*m.song) <= 0 || !drawable(r)) return false;
  const SongInfo& s = *m.song;
  const int no = numOrders(s);
  const CurPos cp = curPos(m, s);
  claimCursor(m, ui);
  const int cursor = ui.map_cursor < 0 ? cp.order : clamp(ui.map_cursor, 0, no - 1);
  const MapGeometry geo =
      mapGeometry(r.w, r.h, s.nch, static_cast<int>(s.groups.size()), no, cp.order, cursor, ui.map_expand);
  const Cache& cache = cacheFor(m, geo.mode);
  const int rows = static_cast<int>(cache.rows.size());
  const int sel = clamp(remapSel(s, ui.map_sel_row, ui.map_sel_mode, geo.mode), 0, std::max(0, rows - 1));
  ui.map_sel_row = sel;
  ui.map_sel_mode = static_cast<int>(geo.mode);

  switch (e.key) {
    case K::Up: ui.map_sel_row = std::max(0, sel - 1); return true;
    case K::Down: ui.map_sel_row = std::min(rows - 1, sel + 1); return true;
    case K::Left: ui.map_cursor = std::max(0, cursor - 1); return true;
    case K::Right: ui.map_cursor = std::min(no - 1, cursor + 1); return true;
    case K::Enter: cmd.seekOrder(cursor); return true;
    case K::Char:
      if (e.is(U'g')) {
        if (s.nch <= 8) return false;
        ui.map_sel_row = sel;
        toggleExpand(r, m, ui);
        return true;
      }
      if (e.is(U'm')) {
        setMuteRow(m, cache, sel, cmd);
        return true;
      }
      if (e.is(U's')) {
        if (geo.mode == MapMode::Summary) return true;
        const RowDef& d = cache.rows[static_cast<std::size_t>(sel)];
        if (mapRowMark(m.snap.mute, s.nch, d.from, d.to) == RowMark::Soloed) {
          cmd.solo({});
        } else {
          std::vector<int> chs;
          for (int ch = d.from; ch <= d.to; ++ch) chs.push_back(ch);
          cmd.solo(chs);
        }
        return true;
      }
      return false;
    default: return false;
  }
}

void SongMapPanel::apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
  // A clicked row index is in the mode the box is drawn in now.
  const auto selectRow = [&](int row) {
    ui.map_sel_row = row;
    ui.map_sel_mode = -1;
    if (m.song && m.song->nch > 0 && numOrders(*m.song) > 0) {
      const CurPos cp = curPos(m, *m.song);
      ui.map_sel_mode = static_cast<int>(mapGeometry(r.w, r.h, m.song->nch, static_cast<int>(m.song->groups.size()),
                                                     numOrders(*m.song), cp.order, cp.order, ui.map_expand)
                                             .mode);
    }
  };
  switch (a.code) {
    case kMapSelect:
      ui.focus = Focus::SongMap;
      selectRow(a.a);
      break;
    case kMapCell:
      ui.focus = Focus::SongMap;
      selectRow(a.a);
      cmd.seekOrder(a.b);
      break;
    case kMapToggleExpand:
      ui.focus = Focus::SongMap;
      toggleExpand(r, m, ui);
      break;
    case kMapCursor: {
      if (!m.song || numOrders(*m.song) <= 0) break;
      const int no = numOrders(*m.song);
      const CurPos cp = curPos(m, *m.song);
      ui.focus = Focus::SongMap;
      claimCursor(m, ui);
      const int cursor = ui.map_cursor < 0 ? cp.order : clamp(ui.map_cursor, 0, no - 1);
      ui.map_cursor = clamp(cursor + a.a, 0, no - 1);
      break;
    }
    default: break;
  }
}

void SongMapPanel::hints(const FrameModel& m, std::vector<KeyHint>& out) const {
  out.push_back({"↑/↓", "row"});
  out.push_back({"←/→", "order"});
  out.push_back({"enter", "jump"});
  out.push_back({"m", "mute"});
  out.push_back({"s", "solo"});
  if (m.song && m.song->nch > 8) out.push_back({"g", m.ui.map_expand ? "group" : "expand"});
}

}  // namespace modconductor::ui
