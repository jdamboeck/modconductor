// Instruments panel (plan 4.1). Port of `pInstruments` / `drawInstruments`.

#include "ui/panels/instruments.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "ui/live_tracker.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {

namespace {

std::string utf8(const std::u32string& s) {
  std::string out;
  for (char32_t c : s) appendUtf8(out, c);
  return out;
}

std::string trimmed(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  const auto b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

int cpLen(const std::string& s) {
  int n = 0;
  for (std::size_t i = 0; i < s.size(); ++n) decodeUtf8(s, i);
  return n;
}

float at(std::span<const float> v, int n) {
  return n >= 1 && static_cast<std::size_t>(n) <= v.size() ? v[static_cast<std::size_t>(n - 1)] : 0.0f;
}

// "(unnamed)" stands back from real names: halfway between dim and faint.
constexpr Rgb kUnnamedCol = mix(pal::dim, pal::faint, 0.5);

constexpr Rgb nameColor(const InstRow& I) { return I.unnamed ? kUnnamedCol : pal::fg; }

void drawNumber(CellGrid& g, int x, int y, int n, Rgb col, float lev) {
  const bool on = lev > 0.02f;
  g.text(x, y, hex2(n), on ? pal::bg : col, on ? OptRgb(fade(col, lev)) : OptRgb());
}

void drawMeter(CellGrid& g, int right, int y, int mw, Rgb col, float lev) {
  const int m = static_cast<int>(std::lround(std::clamp(lev, 0.0f, 1.0f) * static_cast<float>(mw)));
  for (int k = 0; k < mw; ++k)
    g.set(right - mw + 1 + k, y, k < m ? U'█' : U'░', k < m ? col : pal::line);
}

void drawWave(CellGrid& g, int x, int y, const InstRow& I, const std::string& glyphs, int n, Rgb col) {
  if (I.art && !I.wave_empty) {
    g.text(x, y, glyphs, mix(pal::bg, col, 0.8));
  } else {
    for (int k = 0; k < n; ++k) g.set(x + k, y, U'·', pal::faint);
  }
}

void drawCompactRow(CellGrid& g, const Rect& r, const InstRow& I, int y, float lev) {
  const Rgb col = insColor(I.n);
  const int R = r.x + r.w - 3;
  drawNumber(g, r.x + 2, y, I.n, col, lev);
  drawWave(g, r.x + 5, y, I, I.wave6, 6, col);
  g.text(r.x + 12, y, I.name, nameColor(I), {}, r.w - 22);
  drawMeter(g, R, y, 6, col, lev);
}

}  // namespace

InstData buildInstData(const SongInfo* song, const InstrumentArt* art) {
  InstData d;
  if (!song) return d;
  const std::size_t count = song->inst_names.size();
  d.rows.resize(count);
  bool b8 = false, b16 = false;
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < count; ++i) {
    InstRow& I = d.rows[i];
    I.n = static_cast<int>(i) + 1;
    const InstrumentArt::Entry* e =
        art && i < art->inst.size() && art->inst[i].has_art ? &art->inst[i] : nullptr;
    std::string name = trimmed(song->inst_names[i]);
    I.unnamed = name.empty();
    I.name = I.unnamed ? "(unnamed)" : std::move(name);
    const InstStats* st = i < song->inst.size() ? &song->inst[i] : nullptr;
    I.used = st && !st->chans.empty();
    I.chans = I.used ? "ch " + chanList(st->chans) : "not used";
    I.hits = std::to_string(st ? st->hits : 0) + "×";
    if (!e) continue;
    I.art = true;
    ++d.with_art;
    (e->bits == 16 ? b16 : b8) = true;
    bytes += e->bytes;
    I.wave_empty = e->loop ? e->wave.empty() : (e->peaks.empty() && e->wave.empty());
    I.wave14 = utf8(wave_glyphs(*e, 14));
    I.wave6 = utf8(wave_glyphs(*e, 6));
    I.env8 = utf8(env_glyphs(*e, 8));
    I.loop = e->loop ? "loop" : "1-shot";
    I.smp = std::to_string(e->frames) + " smp";
  }
  // Only art entries that have an instrument row count (libxmp may report more than the song).
  d.bits = b8 && b16 ? "mixed" : b16 ? "16-bit" : "8-bit";
  d.kb = kb_label(bytes);
  return d;
}

bool instFullMode(const InstData& d, int h) { return instAutoFull(d, h, false); }

bool instHidden(const InstRow& row, bool hide_empty) { return hide_empty && !row.art && row.unnamed; }

int instVisibleCount(const InstData& d, bool hide_empty) {
  int n = 0;
  for (const InstRow& I : d.rows) n += instHidden(I, hide_empty) ? 0 : 1;
  return n;
}

bool instAutoFull(const InstData& d, int h, bool hide_empty) {
  if (d.with_art == 0) return false;  // hidden rows never have art
  const int lines = 3 * d.with_art + (instVisibleCount(d, hide_empty) - d.with_art);
  return h >= 3 + lines;
}

bool instEffectiveFull(const InstData& d, int h, const InstOpts& o) {
  if (d.with_art == 0) return false;  // no cards to draw: always compact
  if (o.mode == kInstModeFull) return true;
  if (o.mode == kInstModeCompact) return false;
  return instAutoFull(d, h, o.hide_empty);
}

int instContentLines(const InstData& d, bool full, bool hide_empty) {
  const int n = instVisibleCount(d, hide_empty);
  return full ? 3 * d.with_art + (n - d.with_art) : n;
}

int instToggledMode(const InstData& d, int h, const InstOpts& o) {
  if (d.with_art == 0) return kInstModeAuto;  // the toggle has no effect without art
  const bool want_full = !instEffectiveFull(d, h, o);
  if (want_full == instAutoFull(d, h, o.hide_empty)) return kInstModeAuto;
  return want_full ? kInstModeFull : kInstModeCompact;
}

int instMaxScroll(int lines, int inner_h) { return std::max(0, lines - std::max(0, inner_h)); }

int instScrollStep(bool full) { return full ? 3 : 1; }

int instClampScroll(int scroll, int lines, int inner_h) {
  return std::clamp(scroll, 0, instMaxScroll(lines, inner_h));
}

InstBar instScrollbar(int lines, int inner_h, int scroll) {
  InstBar b;
  if (inner_h < 3 || lines <= inner_h) return b;
  b.shown = true;
  b.track_h = inner_h - 2;
  const int max_s = lines - inner_h;
  const int sc = std::clamp(scroll, 0, max_s);
  b.th = std::clamp(static_cast<int>(std::lround(static_cast<double>(b.track_h) * inner_h / lines)),
                         std::min(2, b.track_h), b.track_h);  // min 2 like the playlist bar
  const int range = b.track_h - b.th;
  b.ty = range > 0 ? static_cast<int>(std::lround(static_cast<double>(range) * sc / max_s)) : 0;
  return b;
}

std::string instLabel(const InstData& d, bool full, bool hide_empty) {
  const int n = instVisibleCount(d, hide_empty);
  if (n == 0) return {};
  return full ? std::to_string(n) + " · " + d.bits : "compact";
}

bool instLabelHit(const Rect& r, const std::string& label, int x, int y) {
  if (label.empty() || y != r.y) return false;
  const int right = r.x + r.w - 3;
  const int len = cpLen(label) + 2;  // the spaces around it
  return x > right - len && x <= right;
}

void drawInstruments(CellGrid& g, const Rect& r, const InstData& d, const InstLive& live, const InstOpts& opts) {
  if (!drawable(r)) return;
  std::vector<const InstRow*> rows;
  rows.reserve(d.rows.size());
  for (const InstRow& I : d.rows)
    if (!instHidden(I, opts.hide_empty)) rows.push_back(&I);
  const bool full = instEffectiveFull(d, r.h, opts);
  g.box(r.x, r.y, r.w, r.h, "Instruments", pal::line, pal::acc, instLabel(d, full, opts.hide_empty));
  const int inner = r.h - 2;
  const int lines = instContentLines(d, full, opts.hide_empty);
  const InstBar bar = instScrollbar(lines, inner, opts.scroll);
  const int scroll = instClampScroll(opts.scroll, lines, inner);
  // The scrollbar takes the rightmost inner column, which no row draws into.
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});
  if (rows.empty()) {
    g.text(r.x + 2, r.y + 1, "(no instruments)", pal::dim);
    return;
  }
  const int mw = std::max(4, std::min(8, r.w - 34));
  const int R = r.x + r.w - 3;
  int y = r.y + 1 - scroll;
  if (!full) {
    for (const InstRow* I : rows) {
      if (y >= r.y + 1 && y < r.y + r.h - 1) drawCompactRow(g, r, *I, y, at(live.level, I->n));
      ++y;
    }
  } else {
    for (const InstRow* p : rows) {
      const InstRow& I = *p;
      const Rgb col = insColor(I.n);
      const float lev = at(live.level, I.n), fl = at(live.flash, I.n);
      if (fl > 0.05f) g.bgfill(r.x + 1, y, r.w - (bar.shown ? 3 : 2), 1, mix(pal::bg, col, static_cast<double>(fl) * 0.22));
      // Line 1 of a card; a sample-less row (named or not) stops here.
      drawNumber(g, r.x + 2, y, I.n, col, lev);
      g.text(r.x + 5, y, I.name, nameColor(I), {}, r.w - mw - 9);
      drawMeter(g, R, y, mw, col, lev);
      if (!I.art) {
        y += 1;
        continue;
      }
      drawWave(g, r.x + 5, y + 1, I, I.wave14, 14, col);
      g.text(r.x + 20, y + 1, I.loop, pal::dim);
      g.rtext(R, y + 1, I.smp, pal::dim);
      g.text(r.x + 5, y + 2, I.env8, mix(pal::bg, col, 0.55));
      g.text(r.x + 14, y + 2, I.chans, I.used ? pal::dim : pal::faint, {}, r.w - 24);
      g.rtext(R, y + 2, I.hits, pal::dim);
      y += 3;
    }
  }
  if (bar.shown) {
    const int sx = r.x + r.w - 2, top = r.y + 1;
    const Rgb arrow = pal::dim;
    g.set(sx, top, U'▲', arrow);
    g.set(sx, top + inner - 1, U'▼', arrow);
    for (int i = 0; i < bar.track_h; ++i) {
      const bool thumb = i >= bar.ty && i < bar.ty + bar.th;
      g.set(sx, top + 1 + i, thumb ? U'█' : U'│', thumb ? pal::acc : pal::line);
    }
    return;  // no footer while the list scrolls
  }
  if (!full) return;  // compact never has a footer
  const int fy = r.y + r.h - 2;
  if (fy >= y) {
    g.text(r.x + 2, fy, "wave · env · channels · hits", pal::dim);
    g.rtext(R, fy, d.kb, pal::dim);
  }
}

namespace {
InstOpts optsOf(const UiState& ui) { return {ui.inst_mode, ui.inst_scroll, ui.inst_hide_empty}; }
}  // namespace

const InstData& InstrumentsPanel::dataFor(const FrameModel& m) const {
  const SongInfo* song = m.song.get();
  const InstrumentArt* art = m.art.get();
  if (!have_ || gen_ != m.snap.song_generation || song_key_ != song || art_key_ != art) {
    data_ = buildInstData(song, art);
    gen_ = m.snap.song_generation;
    song_key_ = song;
    art_key_ = art;
    have_ = true;
  }
  return data_;
}

Action InstrumentsPanel::hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const {
  using MK = MouseEvent::Kind;
  if (!drawable(r) || !r.contains(e.x, e.y)) return {};
  const InstData& d = dataFor(m);
  const InstOpts o = optsOf(m.ui);
  const bool full = instEffectiveFull(d, r.h, o);
  auto act = [](int code, int a = 0) {
    Action x;
    x.kind = Action::Kind::Panel;
    x.owner = PanelId::Instruments;
    x.code = code;
    x.a = a;
    return x;
  };
  if (e.kind == MK::Press && e.button == MouseEvent::Button::Left &&
      instLabelHit(r, instLabel(d, full, o.hide_empty), e.x, e.y))
    return act(kToggleMode);
  if (e.kind == MK::WheelUp || e.kind == MK::WheelDown) {
    if (instMaxScroll(instContentLines(d, full, o.hide_empty), r.h - 2) == 0) return {};
    return act(kScroll, e.kind == MK::WheelUp ? -1 : 1);
  }
  return {};
}

void InstrumentsPanel::toggleMode(const Rect& r, const FrameModel& m, UiState& ui) const {
  if (!drawable(r)) return;
  ui.inst_mode = instToggledMode(dataFor(m), r.h, optsOf(ui));
  ui.inst_scroll = 0;
}

bool InstrumentsPanel::onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands&) {
  if (e.key != KeyEvent::Key::Char || e.ch != U'i') return false;
  toggleMode(r, m, ui);
  return true;
}

void InstrumentsPanel::apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands&) {
  if (a.owner != PanelId::Instruments || !drawable(r)) return;
  if (a.code == kToggleMode) {
    toggleMode(r, m, ui);
  } else if (a.code == kScroll) {
    const InstData& d = dataFor(m);
    const InstOpts o = optsOf(ui);
    const bool full = instEffectiveFull(d, r.h, o);
    const int lines = instContentLines(d, full, o.hide_empty);
    const int cur = instClampScroll(ui.inst_scroll, lines, r.h - 2);
    ui.inst_scroll = instClampScroll(cur + a.a * instScrollStep(full), lines, r.h - 2);
  }
}

void InstrumentsPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  const InstData& data = dataFor(m);
  std::array<float, kLiveMaxInstruments> level{}, flash{};
  const int n = std::min(static_cast<int>(data.rows.size()), kLiveMaxInstruments);
  if (m.live) {
    for (int i = 1; i <= n; ++i) {
      level[static_cast<std::size_t>(i - 1)] = m.live->instLevel(i);
      flash[static_cast<std::size_t>(i - 1)] = m.live->instFlash(i);
    }
  }
  drawInstruments(g, r, data,
                  InstLive{{level.data(), static_cast<std::size_t>(n)},
                           {flash.data(), static_cast<std::size_t>(n)}},
                  optsOf(m.ui));
}

}  // namespace modconductor::ui
