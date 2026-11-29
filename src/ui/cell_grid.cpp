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
int countCodePoints(std::string_view s) {
  int n = 0;
  for (std::size_t i = 0; i < s.size();) {
    decodeUtf8(s, i);
    ++n;
  }
  return n;
}

std::size_t index(int x, int y, int w) {
  return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
}
}  // namespace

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

void CellGrid::set(int x, int y, char32_t ch, OptRgb fg, OptRgb bg) {
  if (!visible(x, y)) return;
  Cell& c = cells_[index(x, y, w_)];
  c.ch = ch;
  if (fg) c.fg = *fg;
  if (bg) c.bg = *bg;
}

int CellGrid::text(int x, int y, std::string_view s, OptRgb fg, OptRgb bg, int maxw) {
  // Deliberate difference from the reference: JS `s.slice(0, maxw)` with a negative
  // maxw still returns text (slice counts from the end); here maxw <= 0 draws nothing.
  if (maxw <= 0) return 0;
  const int len = countCodePoints(s);
  int n = len;
  bool ellipsis = false;
  if (len > maxw) {
    n = maxw;
    ellipsis = maxw > 1;  // maxw == 1 keeps just the first code point
  }
  std::size_t i = 0;
  for (int k = 0; k < n; ++k) {
    if (ellipsis && k == n - 1) {
      set(x + k, y, U'…', fg, bg);
    } else {
      set(x + k, y, decodeUtf8(s, i), fg, bg);
    }
  }
  return n;
}

int CellGrid::rtext(int xr, int y, std::string_view s, OptRgb fg, OptRgb bg) {
  return text(xr - countCodePoints(s) + 1, y, s, fg, bg);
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
      appendUtf8(out, ch == 0 ? U' ' : ch);
    }
    out += '\n';
  }
  return out;
}

}  // namespace modconductor::ui
