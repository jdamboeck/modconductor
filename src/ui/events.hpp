#pragma once

// Terminal-independent key and mouse events. input.cpp translates FTXUI's
// events into these; everything past that point (dispatch, panels, TextInput)
// sees only these types. No FTXUI here.

#include <string_view>

namespace modconductor::ui {

struct KeyEvent {
  enum class Key {
    None,       // unrecognised input
    Char,       // a printable code point in `ch` (Space included)
    Up, Down, Left, Right,
    ShiftUp, ShiftDown, ShiftLeft, ShiftRight,
    Enter, Escape, Tab, ShiftTab,
    Backspace, Delete, Home, End, PageUp, PageDown,
    CtrlU, CtrlC,
  };
  Key key = Key::None;
  char32_t ch = 0;  // Key::Char only

  static KeyEvent of(Key k) { return KeyEvent{k, 0}; }
  static KeyEvent character(char32_t c) { return KeyEvent{Key::Char, c}; }
  bool is(char32_t c) const { return key == Key::Char && ch == c; }
};

// Decodes the raw bytes of one key press (as FTXUI's Event::input() holds
// them): printable UTF-8, control bytes, and the CSI / SS3 sequences for
// arrows, Shift-arrows (`ESC [ 1 ; 2 A..D`), Home/End, Delete, PageUp/Down and
// Shift+Tab (`ESC [ Z`). Pure; tests feed raw strings.
KeyEvent decodeKey(std::string_view input);

struct MouseEvent {
  enum class Kind { Press, Release, Move, Drag, WheelUp, WheelDown };
  enum class Button { Left, Middle, Right, None };
  int x = 0, y = 0;  // grid cell, 0-based
  Button button = Button::Left;
  Kind kind = Kind::Press;
  int clicks = 1;  // 2 for a double-click (set by the dispatcher on Press)
};

}  // namespace modconductor::ui
