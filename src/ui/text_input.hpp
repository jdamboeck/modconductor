#pragma once

// One-line UTF-8 text field (playlist search now, export file name later).
// Public contract fixed by 1.3; issue 2.3 fills the body (cursor movement,
// Home/End, Delete, Ctrl+U, UTF-8 editing). No FTXUI here.

#include <string>

#include "ui/events.hpp"
#include "ui/palette.hpp"

namespace modconductor::ui {

class CellGrid;

class TextInput {
 public:
  // Returns true when the key was consumed. 1.3 stub: appends printable ASCII
  // and handles Backspace; every other key returns false.
  bool handle(const KeyEvent& e);
  const std::string& text() const { return text_; }
  int cursor() const;  // in code points
  void set(std::string utf8);
  void clear();
  // Draws the text from x, at most w cells, with the cursor cell inverted.
  void draw(CellGrid& g, int x, int y, int w, Rgb fg, Rgb cursorFg, Rgb cursorBg) const;

 private:
  std::string text_;
  int cursor_ = 0;  // code points
};

}  // namespace modconductor::ui
