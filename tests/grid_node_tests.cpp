#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/terminal.hpp>

#include "support/check.hpp"
#include "ui/grid_node.hpp"

using namespace modconductor::ui;

namespace {

bool colourIs(const ftxui::Color& c, Rgb rgb) { return c == ftxui::Color::RGB(rgb.r, rgb.g, rgb.b); }

void testRender() {
  CellGrid g(6, 3);
  g.text(0, 0, "ab─│", pal::acc, pal::sel);
  g.set(5, 2, U'#', pal::hi, pal::head);

  int gotW = -1, gotH = -1, calls = 0;
  auto element = gridElement([&](int w, int h) -> const CellGrid& {
    gotW = w;
    gotH = h;
    ++calls;
    return g;
  });

  ftxui::Screen screen(6, 3);
  ftxui::Render(screen, element);
  CHECK_EQ(calls, 1);
  CHECK_EQ(gotW, 6);
  CHECK_EQ(gotH, 3);

  CHECK_EQ(screen.PixelAt(0, 0).character, std::string("a"));
  CHECK_EQ(screen.PixelAt(1, 0).character, std::string("b"));
  CHECK_EQ(screen.PixelAt(2, 0).character, std::string("─"));
  CHECK_EQ(screen.PixelAt(3, 0).character, std::string("│"));
  CHECK_EQ(screen.PixelAt(4, 0).character, std::string(" "));
  CHECK(colourIs(screen.PixelAt(0, 0).foreground_color, pal::acc));
  CHECK(colourIs(screen.PixelAt(0, 0).background_color, pal::sel));
  CHECK(colourIs(screen.PixelAt(4, 0).foreground_color, pal::fg));
  CHECK(colourIs(screen.PixelAt(4, 0).background_color, pal::bg));
  CHECK_EQ(screen.PixelAt(5, 2).character, std::string("#"));
  CHECK(colourIs(screen.PixelAt(5, 2).foreground_color, pal::hi));
  CHECK(colourIs(screen.PixelAt(5, 2).background_color, pal::head));

  const ftxui::Pixel& p = screen.PixelAt(0, 0);
  CHECK(!p.bold && !p.dim && !p.italic && !p.underlined && !p.blink && !p.inverted &&
        !p.strikethrough && !p.automerge);
}

void testFlexAndSmallScreen() {
  // The node flexes: inside a vbox with a fixed row it takes the rest.
  CellGrid g(10, 10);
  g.fill(0, 0, 10, 10, U'x');
  int gotW = -1, gotH = -1;
  auto element = ftxui::vbox({
      ftxui::text("hdr"),
      gridElement([&](int w, int h) -> const CellGrid& {
        gotW = w;
        gotH = h;
        return g;
      }),
  });
  ftxui::Screen screen(8, 4);
  ftxui::Render(screen, element);
  CHECK_EQ(gotW, 8);
  CHECK_EQ(gotH, 3);
  CHECK_EQ(screen.PixelAt(0, 1).character, std::string("x"));
  CHECK_EQ(screen.PixelAt(7, 3).character, std::string("x"));

  // A grid smaller than the node leaves the rest of the screen alone.
  CellGrid small(2, 1);
  small.set(0, 0, U'q');
  ftxui::Screen s2(4, 2);
  ftxui::Render(s2, gridElement([&](int, int) -> const CellGrid& { return small; }));
  CHECK_EQ(s2.PixelAt(0, 0).character, std::string("q"));
  CHECK(s2.PixelAt(3, 1).character != "q");
}

}  // namespace

int main() {
  // GridNode picks its colours by the terminal; pin truecolor so the RGB checks hold anywhere.
  ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::TrueColor);
  testRender();
  testFlexAndSmallScreen();
  return check::report();
}
