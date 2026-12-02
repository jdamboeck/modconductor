#include "ui/cell_grid.hpp"

#include <algorithm>

namespace modconductor::ui {

char32_t decodeUtf8(std::string_view s, std::size_t& i) {
  const auto b0 = static_cast<unsigned char>(s[i]);
  std::size_t extra = 0;
  char32_t cp = 0;
  char32_t minCp = 0;
  if (b0 < 0x80) {
    ++i;
    return b0;
  } else if ((b0 & 0xE0) == 0xC0) {
    extra = 1, cp = b0 & 0x1F, minCp = 0x80;
  } else if ((b0 & 0xF0) == 0xE0) {
    extra = 2, cp = b0 & 0x0F, minCp = 0x800;
  } else if ((b0 & 0xF8) == 0xF0) {
    extra = 3, cp = b0 & 0x07, minCp = 0x10000;
  } else {
    ++i;
    return 0xFFFD;
  }
  if (i + extra >= s.size()) {
    ++i;
    return 0xFFFD;
  }
  for (std::size_t k = 1; k <= extra; ++k) {
    const auto b = static_cast<unsigned char>(s[i + k]);
    if ((b & 0xC0) != 0x80) {
      ++i;
      return 0xFFFD;
    }
    cp = (cp << 6) | (b & 0x3F);
  }
  if (cp < minCp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    ++i;
    return 0xFFFD;
  }
  i += extra + 1;
  return cp;
}

void appendUtf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

namespace {

struct Range {
  char32_t lo, hi;
};

// Zero-width: combining marks, joiners, variation selectors, format characters.
constexpr Range kZero[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2},
    {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0610, 0x061A}, {0x064B, 0x065F}, {0x0670, 0x0670},
    {0x06D6, 0x06DC}, {0x06DF, 0x06E4}, {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711},
    {0x0730, 0x074A}, {0x07A6, 0x07B0}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E},
    {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x200B, 0x200F}, {0x202A, 0x202E}, {0x2060, 0x2064},
    {0x20D0, 0x20FF}, {0x3099, 0x309A}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F}, {0xFEFF, 0xFEFF},
    {0xE0100, 0xE01EF}};

// East Asian Wide and Fullwidth (UAX #11), including the emoji-presentation blocks.
constexpr Range kWide[] = {
    {0x1100, 0x115F},   {0x231A, 0x231B},   {0x2329, 0x232A},   {0x23E9, 0x23EC},   {0x23F0, 0x23F0},
    {0x23F3, 0x23F3},   {0x25FD, 0x25FE},   {0x2614, 0x2615},   {0x2648, 0x2653},   {0x267F, 0x267F},
    {0x2693, 0x2693},   {0x26A1, 0x26A1},   {0x26AA, 0x26AB},   {0x26BD, 0x26BE},   {0x26C4, 0x26C5},
    {0x26CE, 0x26CE},   {0x26D4, 0x26D4},   {0x26EA, 0x26EA},   {0x26F2, 0x26F3},   {0x26F5, 0x26F5},
    {0x26FA, 0x26FA},   {0x26FD, 0x26FD},   {0x2705, 0x2705},   {0x270A, 0x270B},   {0x2728, 0x2728},
    {0x274C, 0x274C},   {0x274E, 0x274E},   {0x2753, 0x2755},   {0x2757, 0x2757},   {0x2795, 0x2797},
    {0x27B0, 0x27B0},   {0x27BF, 0x27BF},   {0x2B1B, 0x2B1C},   {0x2B50, 0x2B50},   {0x2B55, 0x2B55},
    {0x2E80, 0x303E},   {0x3041, 0x33FF},   {0x3400, 0x4DBF},   {0x4E00, 0xA4CF},   {0xA960, 0xA97F},
    {0xAC00, 0xD7A3},   {0xF900, 0xFAFF},   {0xFE10, 0xFE19},   {0xFE30, 0xFE6F},   {0xFF00, 0xFF60},
    {0xFFE0, 0xFFE6},   {0x16FE0, 0x16FE4}, {0x17000, 0x18CFF}, {0x1B000, 0x1B2FF}, {0x1F004, 0x1F004},
    {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A}, {0x1F200, 0x1F320}, {0x1F32D, 0x1F335},
    {0x1F337, 0x1F37C}, {0x1F37E, 0x1F393}, {0x1F3A0, 0x1F3CA}, {0x1F3CF, 0x1F3D3}, {0x1F3E0, 0x1F3F0},
    {0x1F3F4, 0x1F3F4}, {0x1F3F8, 0x1F43E}, {0x1F440, 0x1F440}, {0x1F442, 0x1F4FC}, {0x1F4FF, 0x1F53D},
    {0x1F54B, 0x1F54E}, {0x1F550, 0x1F567}, {0x1F57A, 0x1F57A}, {0x1F595, 0x1F596}, {0x1F5A4, 0x1F5A4},
    {0x1F5FB, 0x1F64F}, {0x1F680, 0x1F6C5}, {0x1F6CC, 0x1F6CC}, {0x1F6D0, 0x1F6D2}, {0x1F6D5, 0x1F6D7},
    {0x1F6DC, 0x1F6DF}, {0x1F6EB, 0x1F6EC}, {0x1F6F4, 0x1F6FC}, {0x1F7E0, 0x1F7EB}, {0x1F7F0, 0x1F7F0},
    {0x1F90C, 0x1F93A}, {0x1F93C, 0x1F945}, {0x1F947, 0x1F9FF}, {0x1FA70, 0x1FAFF}, {0x20000, 0x2FFFD},
    {0x30000, 0x3FFFD}};

template <std::size_t N>
bool inRanges(const Range (&t)[N], char32_t cp) {
  std::size_t lo = 0, hi = N;
  while (lo < hi) {
    const std::size_t mid = (lo + hi) / 2;
    if (cp < t[mid].lo) hi = mid;
    else if (cp > t[mid].hi) lo = mid + 1;
    else return true;
  }
  return false;
}

bool isControl(char32_t cp) { return cp < 0x20 || (cp >= 0x7F && cp <= 0x9F); }

// The next visible glyph of s (control characters as spaces, zero-width marks
// skipped). False at the end.
bool nextGlyph(std::string_view s, std::size_t& i, char32_t& ch, int& w) {
  while (i < s.size()) {
    char32_t cp = decodeUtf8(s, i);
    if (isControl(cp)) cp = U' ';
    const int cw = cellWidth(cp);
    if (cw == 0) continue;
    ch = cp;
    w = cw;
    return true;
  }
  return false;
}

std::size_t index(int x, int y, int w) {
  return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
}
}  // namespace


int cellWidth(char32_t cp) {
  if (cp < 0x300) return 1;  // ASCII, Latin, controls (drawn as spaces)
  if (inRanges(kZero, cp)) return 0;
  if (inRanges(kWide, cp)) return 2;
  return 1;
}

int displayWidth(std::string_view s) {
  int n = 0;
  std::size_t i = 0;
  char32_t ch;
  int w;
  while (nextGlyph(s, i, ch, w)) n += w;
  return n;
}

std::string cleanCells(std::string_view s) {
  std::string out;
  std::size_t i = 0;
  char32_t ch;
  int w;
  while (nextGlyph(s, i, ch, w)) {
    if (ch == U' ' && out.empty()) continue;
    appendUtf8(out, ch);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

void CellGrid::resize(int w, int h) {
  w_ = std::max(0, w);
  h_ = std::max(0, h);
  const auto n = static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_);
  if (cells_.size() < n) cells_.resize(n);
  clear();
}

void CellGrid::clear() {
  const auto n = static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_);
  std::fill_n(cells_.begin(), n, Cell{});
  clip_.reset();
}

const Cell& CellGrid::get(int x, int y) const {
  static const Cell blank{};
  if (x < 0 || y < 0 || x >= w_ || y >= h_) return blank;
  return cells_[index(x, y, w_)];
}

bool CellGrid::visible(int x, int y) const {
  if (x < 0 || y < 0 || x >= w_ || y >= h_) return false;
  if (clip_ && (x < clip_->x || y < clip_->y || x >= clip_->x + clip_->w || y >= clip_->y + clip_->h))
    return false;
  return true;
}

void CellGrid::unlink(int x, int y) {
  const std::size_t i = index(x, y, w_);
  if (cells_[i].ch == kCellCont) {
    if (x > 0) cells_[i - 1].ch = U' ';
  } else if (x + 1 < w_ && cells_[i + 1].ch == kCellCont) {
    cells_[i + 1].ch = U' ';
  }
}

void CellGrid::set(int x, int y, char32_t ch, OptRgb fg, OptRgb bg) {
  if (!visible(x, y)) return;
  unlink(x, y);
  Cell& c = cells_[index(x, y, w_)];
  c.ch = ch;
  if (fg) c.fg = *fg;
  if (bg) c.bg = *bg;
}

// One glyph of width w (1 or 2) at x. A wide glyph needs both cells visible;
// when only one is, that cell becomes a space so no half glyph is left.
void CellGrid::putGlyph(int x, int y, char32_t ch, int w, OptRgb fg, OptRgb bg) {
  if (w == 1) {
    set(x, y, ch, fg, bg);
    return;
  }
  const bool v0 = visible(x, y), v1 = visible(x + 1, y);
  if (v0 && v1) {
    unlink(x, y);
    unlink(x + 1, y);
    for (int k = 0; k < 2; ++k) {
      Cell& c = cells_[index(x + k, y, w_)];
      c.ch = k == 0 ? ch : kCellCont;
      if (fg) c.fg = *fg;
      if (bg) c.bg = *bg;
    }
  } else if (v0) {
    set(x, y, U' ', fg, bg);
  } else if (v1) {
    set(x + 1, y, U' ', fg, bg);
  }
}

int CellGrid::text(int x, int y, std::string_view s, OptRgb fg, OptRgb bg, int maxw) {
  // Deliberate difference from the reference: JS `s.slice(0, maxw)` with a negative
  // maxw still returns text (slice counts from the end); here maxw <= 0 draws nothing.
  if (maxw <= 0) return 0;
  const int total = displayWidth(s);
  const bool trunc = total > maxw;
  // Cells for glyphs; the last cell of a truncated text holds the ellipsis.
  const int limit = trunc ? (maxw > 1 ? maxw - 1 : 1) : total;
  int used = 0;
  std::size_t i = 0;
  char32_t ch;
  int w;
  while (nextGlyph(s, i, ch, w)) {
    if (used + w > limit) break;
    putGlyph(x + used, y, ch, w, fg, bg);
    used += w;
  }
  if (!trunc) return used;
  if (maxw == 1) {
    if (used == 0) {  // the first glyph is wide
      set(x, y, U'…', fg, bg);
      used = 1;
    }
    return used;
  }
  set(x + used, y, U'…', fg, bg);
  // A wide glyph that did not fit leaves cells inside maxw unwritten: blank them so no
  // stale glyph from an earlier draw shows through (the returned width is unchanged).
  for (int k = used + 1; k <= limit; ++k) set(x + k, y, U' ', fg, bg);
  return used + 1;
}

int CellGrid::rtext(int xr, int y, std::string_view s, OptRgb fg, OptRgb bg) {
  return text(xr - displayWidth(s) + 1, y, s, fg, bg);
}

void CellGrid::fill(int x, int y, int w, int h, char32_t ch, OptRgb fg, OptRgb bg) {
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) set(x + i, y + j, ch, fg, bg);
}

void CellGrid::bgfill(int x, int y, int w, int h, Rgb bg) {
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i)
      if (visible(x + i, y + j)) cells_[index(x + i, y + j, w_)].bg = bg;
}

void CellGrid::box(int x, int y, int w, int h, std::string_view title, Rgb col, Rgb tcol,
                   std::string_view right) {
  for (int i = 1; i < w - 1; ++i) {
    set(x + i, y, U'─', col);
    set(x + i, y + h - 1, U'─', col);
  }
  for (int j = 1; j < h - 1; ++j) {
    set(x, y + j, U'│', col);
    set(x + w - 1, y + j, U'│', col);
  }
  set(x, y, U'┌', col);
  set(x + w - 1, y, U'┐', col);
  set(x, y + h - 1, U'└', col);
  set(x + w - 1, y + h - 1, U'┘', col);
  if (!title.empty()) {
    std::string t = " ";
    t += title;
    t += ' ';
    text(x + 2, y, t, tcol, std::nullopt, w - 4);
  }
  if (!right.empty()) {
    std::string r = " ";
    r += right;
    r += ' ';
    rtext(x + w - 3, y, r, pal::dim);
  }
}

std::string CellGrid::toString() const {
  std::string out;
  out.reserve(static_cast<std::size_t>(w_ + 1) * static_cast<std::size_t>(h_) * 3);
  for (int y = 0; y < h_; ++y) {
    for (int x = 0; x < w_; ++x) {
      const char32_t ch = get(x, y).ch;
      if (ch == kCellCont) continue;
      appendUtf8(out, ch == 0 ? U' ' : ch);
    }
    out += '\n';
  }
  return out;
}

}  // namespace modconductor::ui
