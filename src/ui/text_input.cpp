// TextInput: 1.3 stub (append printable ASCII, Backspace). Issue 2.3 replaces
// the body with full UTF-8 line editing; the public contract stays.

#include "ui/text_input.hpp"

#include <utility>

#include "ui/cell_grid.hpp"

namespace modconductor::ui {
namespace {

int countCodePoints(const std::string& s) {
  int n = 0;
  for (unsigned char c : s) {
    if ((c & 0xC0) != 0x80) ++n;
  }
  return n;
}

}  // namespace

bool TextInput::handle(const KeyEvent& e) {
  if (e.key == KeyEvent::Key::Char && e.ch >= 0x20 && e.ch < 0x7F) {
    text_.push_back(static_cast<char>(e.ch));
    cursor_ = countCodePoints(text_);
    return true;
  }
  if (e.key == KeyEvent::Key::Backspace) {
    if (text_.empty()) return true;
    // Drop the last code point (continuation bytes first).
    while (!text_.empty() && (static_cast<unsigned char>(text_.back()) & 0xC0) == 0x80) text_.pop_back();
    if (!text_.empty()) text_.pop_back();
    cursor_ = countCodePoints(text_);
    return true;
  }
  return false;
}

int TextInput::cursor() const { return cursor_; }

void TextInput::set(std::string utf8) {
  text_ = std::move(utf8);
  cursor_ = countCodePoints(text_);
}

void TextInput::clear() {
  text_.clear();
  cursor_ = 0;
}

void TextInput::draw(CellGrid& g, int x, int y, int w, Rgb fg, Rgb cursorFg, Rgb cursorBg) const {
  if (w <= 0) return;
  g.text(x, y, text_, fg, std::nullopt, w);
  if (cursor_ < w) {
    const char32_t under = g.get(x + cursor_, y).ch;
    g.set(x + cursor_, y, cursor_ < countCodePoints(text_) ? under : U' ', cursorFg, cursorBg);
  }
}

}  // namespace modconductor::ui
