// Harmony analysis: detectChord, chord templates and the block font. Port of
// docs/design/reference/harmony.js.

#include "ui/harmony.hpp"

namespace modconductor::ui::harmony {

const std::array<ChordTemplate, kTemplateCount> kChords = {{
    {"", {0, 4, 7, 0}, 3, "major triad"},
    {"m", {0, 3, 7, 0}, 3, "minor triad"},
    {"7", {0, 4, 7, 10}, 4, "dominant 7th"},
    {"m7", {0, 3, 7, 10}, 4, "minor 7th"},
    {"M7", {0, 4, 7, 11}, 4, "major 7th"},
    {"sus4", {0, 5, 7, 0}, 3, "suspended 4th"},
    {"sus2", {0, 2, 7, 0}, 3, "suspended 2nd"},
    {"dim", {0, 3, 6, 0}, 3, "diminished"},
    {"5", {0, 7, 0, 0}, 2, "power chord"},
}};

const std::array<std::string_view, 12> kPitchNames = {"C", "C#", "D", "D#", "E", "F",
                                                       "F#", "G", "G#", "A", "A#", "B"};

bool Chord::isTone(int pc) const {
  const ChordTemplate& t = tmplRef();
  for (int i = 0; i < t.size; ++i) {
    if ((root + t.intervals[static_cast<std::size_t>(i)]) % 12 == pc) return true;
  }
  return false;
}

std::optional<Chord> detectChord(std::span<const ChordVoice> voices) {
  std::array<double, 12> w{};
  int bass = 0;
  bool have_bass = false;
  for (const ChordVoice& v : voices) {
    if (v.level < 0.05 || v.drum || v.note < 1) continue;
    w[static_cast<std::size_t>((v.note - 1) % 12)] += v.level;
    if (!have_bass || v.note < bass) {
      bass = v.note;
      have_bass = true;
    }
  }
  double tot = 0;
  for (double x : w) tot += x;
  if (tot < 0.05) return std::nullopt;

  bool have_best = false;
  double best_sc = 0;
  int best_root = 0, best_t = 0;
  for (int root = 0; root < 12; ++root) {
    for (int ti = 0; ti < kTemplateCount; ++ti) {
      const ChordTemplate& t = kChords[static_cast<std::size_t>(ti)];
      double sc = 0;
      std::array<bool, 12> has{};
      for (int k = 0; k < t.size; ++k) {
        const int pc = (root + t.intervals[static_cast<std::size_t>(k)]) % 12;
        const double v = w[static_cast<std::size_t>(pc)];
        has[static_cast<std::size_t>(pc)] = true;
        sc += v > 0.02 ? 1 + v : -0.9;
      }
      for (int k = 0; k < 12; ++k) {
        if (!has[static_cast<std::size_t>(k)]) sc -= w[static_cast<std::size_t>(k)] * 1.2;
      }
      if (have_bass && (bass - 1) % 12 == root) sc += 0.6;
      sc -= t.size * 0.05;
      if (!have_best || sc > best_sc) {
        have_best = true;
        best_sc = sc;
        best_root = root;
        best_t = ti;
      }
    }
  }
  Chord c;
  c.root = best_root;
  c.tmpl = best_t;
  c.w = w;
  c.tot = tot;
  return c;
}

std::string chordName(const Chord& c) {
  std::string s(kPitchNames[static_cast<std::size_t>(c.root)]);
  s += c.tmplRef().suffix;
  return s;
}

std::string chordLine(const Chord& c) {
  const ChordTemplate& t = c.tmplRef();
  std::string s(t.name);
  s += " · ";
  for (int i = 0; i < t.size; ++i) {
    if (i) s += ' ';
    s += kPitchNames[static_cast<std::size_t>((c.root + t.intervals[static_cast<std::size_t>(i)]) % 12)];
  }
  return s;
}

namespace {

struct Glyph {
  char c;
  int w;
  std::array<std::string_view, 5> rows;
};

constexpr Glyph kFont[] = {
    {'A', 4, {" ██ ", "█  █", "████", "█  █", "█  █"}},
    {'B', 4, {"███ ", "█  █", "███ ", "█  █", "███ "}},
    {'C', 4, {" ███", "█   ", "█   ", "█   ", " ███"}},
    {'D', 4, {"███ ", "█  █", "█  █", "█  █", "███ "}},
    {'E', 4, {"████", "█   ", "███ ", "█   ", "████"}},
    {'F', 4, {"████", "█   ", "███ ", "█   ", "█   "}},
    {'G', 4, {" ███", "█   ", "█ ██", "█  █", " ███"}},
    {'#', 4, {"    ", " █ █", "████", " █ █", "████"}},
    {'m', 5, {"     ", "     ", "████ ", "█ █ █", "█ █ █"}},
    {'7', 4, {"████", "   █", "  █ ", " █  ", " █  "}},
    {'M', 5, {"█   █", "██ ██", "█ █ █", "█   █", "█   █"}},
    {'s', 4, {"    ", " ███", "██  ", "  ██", "███ "}},
    {'u', 4, {"    ", "    ", "█  █", "█  █", " ██ "}},
    {'2', 4, {"███ ", "   █", " ██ ", "█   ", "████"}},
    {'4', 4, {"█  █", "█  █", "████", "   █", "   █"}},
    {'d', 4, {"   █", "   █", " ███", "█  █", " ███"}},
    {'i', 1, {"█", " ", "█", "█", "█"}},
    {'5', 4, {"████", "█   ", "███ ", "   █", "███ "}},
    {'-', 3, {"   ", "   ", "███", "   ", "   "}},
};

const Glyph* find(char c) {
  for (const Glyph& g : kFont) {
    if (g.c == c) return &g;
  }
  return nullptr;
}

}  // namespace

int bigGlyphWidth(char c) {
  const Glyph* g = find(c);
  return g ? g->w : 0;
}

std::string_view bigGlyphRow(char c, int row) {
  const Glyph* g = find(c);
  if (!g || row < 0 || row >= 5) return {};
  return g->rows[static_cast<std::size_t>(row)];
}

int bigTextWidth(std::string_view text) {
  int w = 0;
  bool any = false;
  for (char c : text) {
    const Glyph* g = find(c);
    if (!g) continue;
    if (any) w += 1;
    w += g->w;
    any = true;
  }
  return w;
}

void drawBigText(CellGrid& g, int x, int y, std::string_view text, Rgb col) {
  for (char c : text) {
    const Glyph* gl = find(c);
    if (!gl) continue;
    for (int r = 0; r < 5; ++r) {
      std::size_t i = 0;
      int cx = x;
      const std::string_view row = gl->rows[static_cast<std::size_t>(r)];
      while (i < row.size()) {
        const char32_t ch = decodeUtf8(row, i);
        if (ch != U' ') g.set(cx, y + r, ch, col);
        ++cx;
      }
    }
    x += gl->w + 1;
  }
}

}  // namespace modconductor::ui::harmony
