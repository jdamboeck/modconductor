#pragma once

// CellGrid: the character grid every Conductor panel draws into (port of the
// reference `Grid`, docs/design/reference/engine.js). No FTXUI here.

#include <climits>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ui/palette.hpp"

namespace modconductor::ui {

// Marks the second cell of a double-width glyph. Never decoded from UTF-8
// (above U+10FFFF). toString() skips it, GridNode writes an empty string.
inline constexpr char32_t kCellCont = 0x110000;

struct Cell {
  char32_t ch = U' ';
  Rgb fg = pal::fg;
  Rgb bg = pal::bg;
};

struct ClipRect {
  int x = 0, y = 0, w = 0, h = 0;
};

using OptRgb = std::optional<Rgb>;

class CellGrid {
 public:
  CellGrid() = default;
  CellGrid(int w, int h) { resize(w, h); }

  // Only grows the storage; shrinking reuses it. Contents are reset (see clear()).
  void resize(int w, int h);
  // Every cell becomes ' ' with default fg/bg and the clip is dropped. No allocation.
  void clear();

  int width() const { return w_; }
  int height() const { return h_; }

  // Out-of-grid reads return a blank default cell.
  const Cell& get(int x, int y) const;

  // An fg or bg that is not given keeps the cell's colour.
  void set(int x, int y, char32_t ch, OptRgb fg = {}, OptRgb bg = {});

  // UTF-8 in, one cell per glyph (two for East Asian Wide/Fullwidth: the glyph,
  // then a kCellCont cell). Control characters (U+0000-001F, U+007F-009F) draw as
  // spaces and zero-width marks are dropped. Truncation to maxw cells ends in
  // '…' and never splits a wide glyph. Returns the number of cells written after
  // truncation (clipped ones included). ASCII and Latin text is one cell per
  // code point.
  int text(int x, int y, std::string_view utf8, OptRgb fg = {}, OptRgb bg = {}, int maxw = INT_MAX);
  // Right-aligned: draws at xr - len + 1.
  int rtext(int xr, int y, std::string_view utf8, OptRgb fg = {}, OptRgb bg = {});

  void fill(int x, int y, int w, int h, char32_t ch, OptRgb fg = {}, OptRgb bg = {});
  void bgfill(int x, int y, int w, int h, Rgb bg);

  // Line box with optional title (at x+2, truncated to w-4) and right label
  // (ending at x+w-3, in dim).
  void box(int x, int y, int w, int h, std::string_view title = {}, Rgb col = pal::line,
           Rgb tcol = pal::acc, std::string_view right = {});

  void setClip(ClipRect r) { clip_ = r; }
  void clearClip() { clip_.reset(); }
  const std::optional<ClipRect>& clip() const { return clip_; }

  // One line per row, each line ending in '\n', UTF-8. U+0000 is written as a
  // space; a wide glyph is written once and its continuation cell is skipped, so a
  // line holds width() code points when no wide glyph is present. Byte-for-byte
  // the snapshot .txt format.
  std::string toString() const;

 private:
  bool visible(int x, int y) const;
  // Before a cell is overwritten: blanks the other half of a wide glyph.
  void unlink(int x, int y);
  void putGlyph(int x, int y, char32_t ch, int w, OptRgb fg, OptRgb bg);

  int w_ = 0, h_ = 0;
  std::vector<Cell> cells_;
  std::optional<ClipRect> clip_;
};

// Sets a clip rect for its lifetime and restores the previous clip afterwards.
class ClipScope {
 public:
  ClipScope(CellGrid& g, ClipRect r) : g_(g), prev_(g.clip()) { g.setClip(r); }
  ~ClipScope() {
    if (prev_) g_.setClip(*prev_);
    else g_.clearClip();
  }
  ClipScope(const ClipScope&) = delete;
  ClipScope& operator=(const ClipScope&) = delete;

 private:
  CellGrid& g_;
  std::optional<ClipRect> prev_;
};

// Display width of one code point after control characters become spaces:
// 0 for zero-width marks, 2 for East Asian Wide/Fullwidth, else 1.
int cellWidth(char32_t cp);
// Cells `text()` would use for utf8 when not truncated.
int displayWidth(std::string_view utf8);
// The text as it would be drawn: control characters as spaces, zero-width marks
// dropped, leading and trailing spaces trimmed. Empty when nothing visible is left.
std::string cleanCells(std::string_view utf8);

// UTF-8 helpers (also used by the FTXUI bridge).
// Decodes one code point at s[i] and advances i; malformed bytes give U+FFFD (one byte each).
char32_t decodeUtf8(std::string_view s, std::size_t& i);
void appendUtf8(std::string& out, char32_t cp);

}  // namespace modconductor::ui
