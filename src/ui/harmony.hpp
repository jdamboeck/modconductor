#pragma once

// Harmony analysis (detectChord, chord templates, the 5-row block font; port
// of docs/design/reference/harmony.js). Pure logic: no FTXUI, no libopenmpt,
// and detectChord allocates nothing.

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "ui/cell_grid.hpp"
#include "ui/palette.hpp"

namespace modconductor::ui::harmony {

// One sounding channel: note 1..120 (1 = C-0), smoothed level, drum flag of its instrument.
struct ChordVoice {
  int note = 0;
  double level = 0;
  bool drum = false;
};

struct ChordTemplate {
  std::string_view suffix;
  std::array<int, 4> intervals;
  int size;
  std::string_view name;
};

inline constexpr int kTemplateCount = 9;
extern const std::array<ChordTemplate, kTemplateCount> kChords;

// Sharps only: C C# D D# E F F# G G# A A# B.
extern const std::array<std::string_view, 12> kPitchNames;

struct Chord {
  int root = 0;  // 0..11, 0 = C
  int tmpl = 0;  // index into kChords
  std::array<double, 12> w{};
  double tot = 0;

  const ChordTemplate& tmplRef() const { return kChords[static_cast<std::size_t>(tmpl)]; }
  bool isTone(int pc) const;
};

// Voices below level 0.05 and drums are ignored; nullopt when the summed weight is under 0.05.
std::optional<Chord> detectChord(std::span<const ChordVoice> voices);

std::string chordName(const Chord& c);  // "Am7"
std::string chordLine(const Chord& c);  // "minor 7th · A C E G"

// Width of the text in the block font: glyph widths plus one gap between glyphs (no trailing
// gap). Characters the font lacks are skipped.
int bigTextWidth(std::string_view text);
// Glyph width, or 0 for a character the font lacks.
int bigGlyphWidth(char c);
// The glyph's row (0..4) as UTF-8 of full blocks and spaces; empty for an unknown glyph or row.
std::string_view bigGlyphRow(char c, int row);

// Draws the block-font text at (x, y), five rows; space cells stay untouched.
void drawBigText(CellGrid& g, int x, int y, std::string_view text, Rgb col);

}  // namespace modconductor::ui::harmony
