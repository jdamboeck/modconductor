// TextInput: UTF-8 line editing (plan 2.3).

#include "ui/text_input.hpp"

#include <algorithm>
#include <string_view>

#include "ui/cell_grid.hpp"

namespace modconductor::ui {
namespace {

// Length of the valid UTF-8 sequence at s[i], or 0 if invalid.
std::size_t seqLen(const std::string& s, std::size_t i) {
  const unsigned char c = static_cast<unsigned char>(s[i]);
  std::size_t n;
  char32_t cp;
  if (c < 0x80) return 1;
  if (c >= 0xC2 && c <= 0xDF) { n = 2; cp = c & 0x1F; }
  else if (c >= 0xE0 && c <= 0xEF) { n = 3; cp = c & 0x0F; }
  else if (c >= 0xF0 && c <= 0xF4) { n = 4; cp = c & 0x07; }
  else return 0;
  if (i + n > s.size()) return 0;
  for (std::size_t k = 1; k < n; ++k) {
    const unsigned char d = static_cast<unsigned char>(s[i + k]);
    if ((d & 0xC0) != 0x80) return 0;
    cp = (cp << 6) | (d & 0x3F);
  }
  if ((n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) || cp > 0x10FFFF) return 0;
  if (cp >= 0xD800 && cp <= 0xDFFF) return 0;
  return n;
}

void encode(char32_t cp, std::string& out) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

bool printable(char32_t cp) {
  return cp >= 0x20 && cp != 0x7F && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
}

}  // namespace

std::size_t TextInput::byteOffset(int codePoints) const {
  std::size_t i = 0;
  for (int n = 0; n < codePoints && i < text_.size(); ++n) {
    ++i;
    while (i < text_.size() && (static_cast<unsigned char>(text_[i]) & 0xC0) == 0x80) ++i;
  }
  return i;
}

bool TextInput::handle(const KeyEvent& e) {
  using K = KeyEvent::Key;
  switch (e.key) {
    case K::Char: {
      if (!printable(e.ch)) return false;
      if (length_ >= kMaxCodePoints) return true;  // consumed, but full
      std::string enc;
      encode(e.ch, enc);
      text_.insert(byteOffset(cursor_), enc);
      ++cursor_;
      ++length_;
      return true;
    }
    case K::Left:
      if (cursor_ > 0) --cursor_;
      return true;
    case K::Right:
      if (cursor_ < length_) ++cursor_;
      return true;
    case K::Home:
      cursor_ = 0;
      return true;
    case K::End:
      cursor_ = length_;
      return true;
    case K::Backspace:
      if (cursor_ > 0) {
        const std::size_t a = byteOffset(cursor_ - 1), b = byteOffset(cursor_);
        text_.erase(a, b - a);
        --cursor_;
        --length_;
      }
      return true;
    case K::Delete:
      if (cursor_ < length_) {
        const std::size_t a = byteOffset(cursor_), b = byteOffset(cursor_ + 1);
        text_.erase(a, b - a);
        --length_;
      }
      return true;
    case K::CtrlU:
      text_.erase(0, byteOffset(cursor_));
      length_ -= cursor_;
      cursor_ = 0;
      return true;
    default:
      return false;
  }
}

int TextInput::cursor() const { return cursor_; }

void TextInput::set(std::string utf8) {
  text_.clear();
  length_ = 0;
  for (std::size_t i = 0; i < utf8.size() && length_ < kMaxCodePoints;) {
    const std::size_t n = seqLen(utf8, i);
    if (n == 0 || (n == 1 && !printable(static_cast<unsigned char>(utf8[i])))) {
      ++i;
      continue;
    }
    text_.append(utf8, i, n);
    i += n;
    ++length_;
  }
  cursor_ = length_;
}

void TextInput::clear() {
  text_.clear();
  cursor_ = 0;
  length_ = 0;
}

void TextInput::draw(CellGrid& g, int x, int y, int w, Rgb fg, Rgb cursorFg, Rgb cursorBg) const {
  if (w <= 0) return;
  const int offset = std::max(0, cursor_ - (w - 1));
  // Pass exactly the visible code points so CellGrid::text adds no ellipsis.
  const std::size_t b = byteOffset(offset), e = byteOffset(offset + w);
  g.text(x, y, std::string_view(text_).substr(b, e - b), fg, std::nullopt, w);
  const int cx = cursor_ - offset;  // 0 <= cx < w
  const char32_t under = cursor_ < length_ ? g.get(x + cx, y).ch : U' ';
  g.set(x + cx, y, under, cursorFg, cursorBg);
}

}  // namespace modconductor::ui
