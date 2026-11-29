#pragma once

// One-line UTF-8 text field (playlist search now, export file name later).
// Cursor counted in code points; capped at 256 code points; invalid UTF-8 is
// dropped. No FTXUI here.

#include <cstddef>
#include <string>

#include "ui/events.hpp"
#include "ui/palette.hpp"

namespace modconductor::ui {

class CellGrid;

class TextInput {
 public:
  static constexpr int kMaxCodePoints = 256;

  // Returns true when the key was consumed: printable characters, Left/Right,
  // Home/End, Backspace, Delete, Ctrl+U. Everything else returns false.
  bool handle(const KeyEvent& e);
  const std::string& text() const { return text_; }
  int cursor() const { return cursor_; }  // in code points
  void set(std::string utf8);             // cursor goes to the end
  void clear();
  // Draws the text from x, at most w cells, with the cursor cell inverted. The
  // view starts at code point max(0, cursor - (w-1)) so the cursor stays visible.
  void draw(CellGrid& g, int x, int y, int w, Rgb fg, Rgb cursorFg, Rgb cursorBg) const;

 private:
  std::size_t byteOffset(int codePoints) const;

  std::string text_;
  int cursor_ = 0;  // code points
  int length_ = 0;  // code points in text_
};

}  // namespace modconductor::ui
