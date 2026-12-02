// TextInput: UTF-8 line editing and drawing.

#include <string>

#include "ui/cell_grid.hpp"
#include "ui/text_input.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
using K = KeyEvent::Key;

namespace {
void type(TextInput& in, const std::u32string& s) {
  for (char32_t c : s) in.handle(KeyEvent::character(c));
}
void press(TextInput& in, K k) { in.handle(KeyEvent::of(k)); }
}  // namespace

int main() {
  // ASCII and multi-byte input
  {
    TextInput in;
    CHECK(in.handle(KeyEvent::character(U'a')));
    type(in, U"ä€");
    CHECK_EQ(in.text(), std::string("a\xC3\xA4\xE2\x82\xAC"));
    CHECK_EQ(in.cursor(), 3);
    type(in, U"\U0001F600");  // 4-byte code point
    CHECK_EQ(in.cursor(), 4);
    CHECK(in.handle(KeyEvent::of(K::Backspace)));
    CHECK_EQ(in.text(), std::string("a\xC3\xA4\xE2\x82\xAC"));
  }
  // Unprintable and unhandled keys
  {
    TextInput in;
    CHECK(!in.handle(KeyEvent::character(U'\x01')));
    CHECK(!in.handle(KeyEvent::character(0x7F)));
    CHECK(!in.handle(KeyEvent::of(K::Enter)));
    CHECK(!in.handle(KeyEvent::of(K::Escape)));
    CHECK(!in.handle(KeyEvent::of(K::Tab)));
    CHECK(!in.handle(KeyEvent::of(K::Up)));
    CHECK_EQ(in.text(), std::string());
    CHECK(in.handle(KeyEvent::character(U' ')));
  }
  // Cursor moves and insertion in the middle
  {
    TextInput in;
    type(in, U"aäc");
    CHECK(in.handle(KeyEvent::of(K::Left)));
    CHECK_EQ(in.cursor(), 2);
    type(in, U"€");
    CHECK_EQ(in.text(), std::string("a\xC3\xA4\xE2\x82\xAC" "c"));
    CHECK_EQ(in.cursor(), 3);
    press(in, K::Home);
    CHECK_EQ(in.cursor(), 0);
    press(in, K::Left);  // stays at 0
    CHECK_EQ(in.cursor(), 0);
    press(in, K::End);
    CHECK_EQ(in.cursor(), 4);
    press(in, K::Right);  // stays at the end
    CHECK_EQ(in.cursor(), 4);
    press(in, K::Home);
    press(in, K::Right);
    CHECK_EQ(in.cursor(), 1);
  }
  // Backspace and Delete at both ends
  {
    TextInput in;
    CHECK(in.handle(KeyEvent::of(K::Backspace)));
    CHECK(in.handle(KeyEvent::of(K::Delete)));
    type(in, U"aä€");
    CHECK(in.handle(KeyEvent::of(K::Delete)));  // at end: no-op
    CHECK_EQ(in.cursor(), 3);
    press(in, K::Home);
    CHECK(in.handle(KeyEvent::of(K::Backspace)));  // at start: no-op
    CHECK_EQ(in.text(), std::string("a\xC3\xA4\xE2\x82\xAC"));
    press(in, K::Delete);
    CHECK_EQ(in.text(), std::string("\xC3\xA4\xE2\x82\xAC"));
    press(in, K::Right);
    press(in, K::Backspace);
    CHECK_EQ(in.text(), std::string("\xE2\x82\xAC"));
    CHECK_EQ(in.cursor(), 0);
    press(in, K::End);
    press(in, K::Backspace);
    CHECK_EQ(in.text(), std::string());
  }
  // Ctrl+U in the middle and at the end
  {
    TextInput in;
    type(in, U"heällo");
    press(in, K::Left);
    press(in, K::Left);
    press(in, K::Left);  // cursor 3, before the first 'l'
    CHECK(in.handle(KeyEvent::of(K::CtrlU)));
    CHECK_EQ(in.text(), std::string("llo"));
    CHECK_EQ(in.cursor(), 0);
    press(in, K::End);
    CHECK(in.handle(KeyEvent::of(K::CtrlU)));
    CHECK_EQ(in.text(), std::string());
    CHECK_EQ(in.cursor(), 0);
    CHECK(in.handle(KeyEvent::of(K::CtrlU)));  // empty: still consumed
  }
  // Invalid UTF-8 dropped
  {
    TextInput in;
    in.set(std::string("a\xFF" "b\xC3" "c\xE2\x82" "d\xC0\x80" "e\xED\xA0\x80" "f"));
    CHECK_EQ(in.text(), std::string("abcdef"));
    CHECK_EQ(in.cursor(), 6);
    in.set("ok\xC3\xA4");
    CHECK_EQ(in.text(), std::string("ok\xC3\xA4"));
    CHECK_EQ(in.cursor(), 3);
    in.clear();
    CHECK_EQ(in.text(), std::string());
    CHECK_EQ(in.cursor(), 0);
  }
  // 256 code point cap
  {
    TextInput in;
    for (int i = 0; i < 300; ++i) in.handle(KeyEvent::character(U'ä'));
    CHECK_EQ(in.cursor(), 256);
    CHECK_EQ(in.text().size(), std::size_t(512));
    press(in, K::Backspace);
    CHECK_EQ(in.cursor(), 255);
    in.set(std::string(400, 'x'));
    CHECK_EQ(in.text().size(), std::size_t(256));
    CHECK_EQ(in.cursor(), 256);
  }
  // draw: width-5 grid, 12 characters
  {
    const Rgb fg = pal::fg, cfg = pal::bg, cbg = pal::acc;
    TextInput in;
    in.set("abcdefghijkl");
    CellGrid g(5, 1);
    in.draw(g, 0, 0, 5, fg, cfg, cbg);
    // offset = 12 - 4 = 8: "ijkl" then the cursor cell past the end
    CHECK_EQ(g.get(0, 0).ch, U'i');
    CHECK_EQ(g.get(3, 0).ch, U'l');
    CHECK_EQ(g.get(4, 0).ch, U' ');
    CHECK(g.get(4, 0).bg == cbg);
    CHECK(g.get(4, 0).fg == cfg);
    CHECK(!(g.get(3, 0).bg == cbg));

    // cursor at Home: view starts at 0, cursor on 'a'
    press(in, K::Home);
    g.clear();
    in.draw(g, 0, 0, 5, fg, cfg, cbg);
    CHECK_EQ(g.get(0, 0).ch, U'a');
    CHECK(g.get(0, 0).bg == cbg);
    CHECK_EQ(g.get(4, 0).ch, U'e');
    CHECK(!(g.get(4, 0).bg == cbg));

    // cursor 7: offset 3, cursor at column 4 on 'h'
    for (int i = 0; i < 7; ++i) press(in, K::Right);
    g.clear();
    in.draw(g, 0, 0, 5, fg, cfg, cbg);
    CHECK_EQ(g.get(0, 0).ch, U'd');
    CHECK_EQ(g.get(4, 0).ch, U'h');
    CHECK(g.get(4, 0).bg == cbg);
  }
  // draw with double-width glyphs: cursor after the text, glyphs intact
  {
    const Rgb fg = pal::fg, cfg = pal::bg, cbg = pal::acc;
    TextInput in;
    in.set("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");  // 3 wide glyphs, cursor at end
    CellGrid g(12, 1);
    in.draw(g, 0, 0, 12, fg, cfg, cbg);
    CHECK_EQ(g.get(0, 0).ch, char32_t(0x65E5));
    CHECK_EQ(g.get(2, 0).ch, char32_t(0x672C));
    CHECK_EQ(g.get(4, 0).ch, char32_t(0x8A9E));
    CHECK_EQ(g.get(6, 0).ch, U' ');
    CHECK(g.get(6, 0).bg == cbg);
    // nine wide glyphs in 12 cells: no ellipsis, cursor on the cell after the text
    std::string nine;
    for (int i = 0; i < 9; ++i) nine += "\xE6\x97\xA5";
    in.set(nine);
    g.clear();
    in.draw(g, 0, 0, 12, fg, cfg, cbg);
    for (int c = 0; c < 12; ++c) CHECK(g.get(c, 0).ch != char32_t(0x2026));
    CHECK_EQ(g.get(8, 0).ch, char32_t(0x65E5));
    CHECK_EQ(g.get(10, 0).ch, U' ');
    CHECK(g.get(10, 0).bg == cbg);
    // cursor on a wide glyph keeps the glyph and highlights both cells
    press(in, K::Home);
    g.clear();
    in.draw(g, 0, 0, 12, fg, cfg, cbg);
    CHECK_EQ(g.get(0, 0).ch, char32_t(0x65E5));
    CHECK(g.get(0, 0).bg == cbg);
    CHECK(g.get(1, 0).bg == cbg);
  }
  // cursor on a combining mark moves to the next visible glyph and never blanks it
  {
    const Rgb fg = pal::fg, cfg = pal::bg, cbg = pal::acc;
    TextInput in;
    in.set("e\xCC\x81x");  // e + U+0301, x
    press(in, K::Home);
    press(in, K::Right);  // cursor on the combining mark
    CellGrid g(8, 1);
    in.draw(g, 0, 0, 8, fg, cfg, cbg);
    CHECK_EQ(g.get(1, 0).ch, U'x');
    CHECK(g.get(1, 0).bg == cbg);
  }
  return check::report();
}
