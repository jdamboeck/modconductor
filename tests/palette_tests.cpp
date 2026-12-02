// Palette (6.1): the xterm-256 fallback. Token indices, the distinctness and
// ordering the header strip and selection rely on, the cache, the unchanged mix
// quantisation, and GridNode in Palette256 mode. Needs no song file.

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/terminal.hpp>

#include <cstdint>
#include <set>
#include <vector>

#include "support/check.hpp"
#include "ui/grid_node.hpp"
#include "ui/palette.hpp"

using namespace modconductor::ui;

namespace {

double lum(Rgb c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
double idxLum(std::uint8_t i) { return lum(xterm256Rgb(i)); }

void tokenTests() {
  // Every token has an index in 16..255, and the pinned ones are what the table says.
  for (const TokenIndex& t : kTokenIndex256) {
    CHECK(xterm256(t.color) == t.index);
    CHECK(t.index >= 16);
  }
  CHECK_EQ(int(xterm256(pal::bg)), 232);
  CHECK_EQ(int(xterm256(pal::head)), 233);
  CHECK_EQ(int(xterm256(pal::sel)), 234);
  CHECK_EQ(int(xterm256(pal::line)), 236);
  CHECK_EQ(int(xterm256(pal::faint)), 238);
  // The warn colour is not a table token: it gets the nearest index.
  CHECK(xterm256(pal::warn) >= 16);
  CHECK(xterm256Rgb(16).r == 0 && xterm256Rgb(231).r == 255 && xterm256Rgb(232).r == 8 &&
        xterm256Rgb(255).r == 238);
}

void distinctTests() {
  // The pairs the strip, selection, map column and borders depend on.
  const std::pair<Rgb, Rgb> pairs[] = {
      {pal::bg, pal::head},
      {pal::bg, pal::sel},
      {pal::head, pal::sel},
      {pal::bg, pal::line},
      {pal::line, pal::faint},
      {pal::faint, pal::dim},
      {pal::sel, mix(pal::bg, pal::hi, 0.25)},
      {pal::sel, pal::line},
      {pal::sel, pal::blk},
      {pal::head, pal::blk},
      {pal::dim, pal::fg},
      {pal::fg, pal::hi},
  };
  for (const auto& [a, b] : pairs) CHECK(xterm256(a) != xterm256(b));

  std::set<int> inst;
  for (int i = 1; i <= 8; ++i) inst.insert(xterm256(ICOL[static_cast<std::size_t>(i)]));
  CHECK_EQ(static_cast<int>(inst.size()), 8);

  // Grey tokens keep their luminance order.
  const Rgb order[] = {pal::bg, pal::head, pal::sel, pal::blk, pal::line, pal::faint, pal::dim, pal::key,
                       pal::fg, pal::hi};
  for (std::size_t i = 1; i < std::size(order); ++i) {
    CHECK(lum(order[i - 1]) < lum(order[i]));  // the premise: the handoff's order
    CHECK(idxLum(xterm256(order[i - 1])) < idxLum(xterm256(order[i])));
  }
  // Fades towards bg keep a monotonic index luminance for a grey-ish colour.
  double prev = -1;
  for (int k = 0; k <= 20; ++k) {
    const double l = idxLum(xterm256(mix(pal::bg, pal::dim, k / 20.0)));
    CHECK(l >= prev);
    prev = l;
  }
}

void cacheTests() {
  // The cached value equals the uncached one, for tokens, every mix step and a
  // pseudo-random sweep (collisions in the direct-mapped cache included).
  for (const TokenIndex& t : kTokenIndex256) CHECK(xterm256Cached(t.color) == xterm256(t.color));
  for (int i = 0; i <= 8; ++i)
    for (int k = 0; k <= 20; ++k) {
      const Rgb c = mix(pal::bg, ICOL[static_cast<std::size_t>(i)], k / 20.0);
      CHECK(xterm256Cached(c) == xterm256(c));
      CHECK(xterm256Cached(c) == xterm256(c));  // the hit path
    }
  std::uint32_t x = 12345;
  for (int n = 0; n < 5000; ++n) {
    x = x * 1664525u + 1013904223u;
    const Rgb c = rgb(x >> 8);
    CHECK(xterm256Cached(c) == xterm256(c));
  }
}

void mixTests() {
  // mix quantises t to 1/20, unchanged.
  CHECK(mix(pal::bg, pal::hi, 0.26) == mix(pal::bg, pal::hi, 0.25));
  CHECK(mix(pal::bg, pal::hi, 0.02) == pal::bg);
  CHECK(mix(pal::bg, pal::hi, 0.03) == mix(pal::bg, pal::hi, 0.05));
  CHECK(mix(pal::bg, pal::hi, 1.5) == pal::hi);
  CHECK(mix(pal::bg, pal::hi, -1) == pal::bg);
  // So a frame has few distinct colours between two tokens: at most 21.
  std::set<std::uint32_t> seen;
  for (int n = 0; n <= 1000; ++n) {
    const Rgb c = mix(pal::dim, pal::faint, n / 1000.0);
    seen.insert((static_cast<std::uint32_t>(c.r) << 16) | (static_cast<std::uint32_t>(c.g) << 8) | c.b);
  }
  CHECK(seen.size() <= 21);
}

bool colourIs256(const ftxui::Color& c, std::uint8_t index) {
  return c == ftxui::Color(static_cast<ftxui::Color::Palette256>(index));
}

void gridNodeTests() {
  CellGrid g(6, 2);
  g.fill(0, 0, 6, 1, U' ', pal::fg, pal::head);
  g.text(0, 1, "日a", pal::acc, pal::sel);
  auto element = gridElement([&](int, int) -> const CellGrid& { return g; });

  const auto saved = ftxui::Terminal::ColorSupport();
  ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::Palette256);
  {
    ftxui::Screen screen(6, 2);
    ftxui::Render(screen, element);
    CHECK(colourIs256(screen.PixelAt(0, 0).background_color, 233));  // head, not bg's 232
    CHECK(colourIs256(screen.PixelAt(0, 0).foreground_color, 188));
    CHECK(colourIs256(screen.PixelAt(0, 1).background_color, 234));  // sel
    CHECK(colourIs256(screen.PixelAt(0, 1).foreground_color, 115));  // acc
    CHECK(colourIs256(screen.PixelAt(5, 1).background_color, 232));  // bg
    CHECK(screen.PixelAt(0, 1).background_color != screen.PixelAt(5, 1).background_color);
    CHECK(screen.PixelAt(0, 0).background_color != screen.PixelAt(5, 1).background_color);
    // The wide glyph is followed by an empty pixel.
    CHECK_EQ(screen.PixelAt(0, 1).character, std::string("日"));
    CHECK_EQ(screen.PixelAt(1, 1).character, std::string(""));
    CHECK_EQ(screen.PixelAt(2, 1).character, std::string("a"));
  }
  ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::TrueColor);
  {
    ftxui::Screen screen(6, 2);
    ftxui::Render(screen, element);
    CHECK(screen.PixelAt(0, 0).background_color == ftxui::Color::RGB(pal::head.r, pal::head.g, pal::head.b));
    CHECK(screen.PixelAt(5, 1).background_color == ftxui::Color::RGB(pal::bg.r, pal::bg.g, pal::bg.b));
  }
  // A node narrower than the grid cuts a wide glyph at the edge into a space.
  {
    ftxui::Screen screen(1, 2);
    ftxui::Render(screen, element);
    CHECK_EQ(screen.PixelAt(0, 1).character, std::string(" "));
  }
  ftxui::Terminal::SetColorSupport(saved);
}

}  // namespace

int main() {
  tokenTests();
  distinctTests();
  cacheTests();
  mixTests();
  gridNodeTests();
  return check::report();
}
