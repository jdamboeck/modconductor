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

float at(std::span<const float> v, int n) {
  return n >= 1 && static_cast<std::size_t>(n) <= v.size() ? v[static_cast<std::size_t>(n - 1)] : 0.0f;
}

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
  g.text(r.x + 12, y, I.name, I.unnamed ? pal::dim : pal::fg, {}, r.w - 22);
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

bool instFullMode(const InstData& d, int h) {
  if (d.with_art == 0) return false;
  const int lines = 3 * d.with_art + (static_cast<int>(d.rows.size()) - d.with_art);
  return h >= 3 + lines;
}

void drawInstruments(CellGrid& g, const Rect& r, const InstData& d, const InstLive& live) {
  if (!drawable(r)) return;
  const bool full = instFullMode(d, r.h);
  std::string label;
  if (!d.rows.empty()) label = full ? std::to_string(d.rows.size()) + " · " + d.bits : "compact";
  g.box(r.x, r.y, r.w, r.h, "Instruments", pal::line, pal::acc, label);
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});
  if (d.rows.empty()) {
    g.text(r.x + 2, r.y + 1, "(no instruments)", pal::dim);
    return;
  }
  if (!full) {
    const int n = std::min(static_cast<int>(d.rows.size()), r.h - 2);
    for (int i = 0; i < n; ++i)
      drawCompactRow(g, r, d.rows[static_cast<std::size_t>(i)], r.y + 1 + i, at(live.level, i + 1));
    return;
  }

  const int R = r.x + r.w - 3;
  const int mw = std::max(4, std::min(8, r.w - 34));
  int y = r.y + 1;
  for (const InstRow& I : d.rows) {
    const Rgb col = insColor(I.n);
    const float lev = at(live.level, I.n), fl = at(live.flash, I.n);
    if (fl > 0.05f) g.bgfill(r.x + 1, y, r.w - 2, 1, mix(pal::bg, col, static_cast<double>(fl) * 0.22));
    if (!I.art) {
      drawCompactRow(g, r, I, y, lev);
      y += 1;
      continue;
    }
    drawNumber(g, r.x + 2, y, I.n, col, lev);
    g.text(r.x + 5, y, I.name, I.unnamed ? pal::dim : pal::fg, {}, r.w - mw - 9);
    drawMeter(g, R, y, mw, col, lev);
    drawWave(g, r.x + 5, y + 1, I, I.wave14, 14, col);
    g.text(r.x + 20, y + 1, I.loop, pal::dim);
    g.rtext(R, y + 1, I.smp, pal::dim);
    g.text(r.x + 5, y + 2, I.env8, mix(pal::bg, col, 0.55));
    g.text(r.x + 14, y + 2, I.chans, I.used ? pal::dim : pal::faint, {}, r.w - 24);
    g.rtext(R, y + 2, I.hits, pal::dim);
    y += 3;
  }
  const int fy = r.y + r.h - 2;
  if (fy >= y) {
    g.text(r.x + 2, fy, "wave · env · channels · hits", pal::dim);
    g.rtext(R, fy, d.kb, pal::dim);
  }
}

void InstrumentsPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  const SongInfo* song = m.song.get();
  const InstrumentArt* art = m.art.get();
  if (!have_ || gen_ != m.snap.song_generation || song_key_ != song || art_key_ != art) {
    data_ = buildInstData(song, art);
    gen_ = m.snap.song_generation;
    song_key_ = song;
    art_key_ = art;
    have_ = true;
  }
  std::array<float, kLiveMaxInstruments> level{}, flash{};
  const int n = std::min(static_cast<int>(data_.rows.size()), kLiveMaxInstruments);
  if (m.live) {
    for (int i = 1; i <= n; ++i) {
      level[static_cast<std::size_t>(i - 1)] = m.live->instLevel(i);
      flash[static_cast<std::size_t>(i - 1)] = m.live->instFlash(i);
    }
  }
  drawInstruments(g, r, data_,
                  InstLive{{level.data(), static_cast<std::size_t>(n)},
                           {flash.data(), static_cast<std::size_t>(n)}});
}

}  // namespace modconductor::ui
