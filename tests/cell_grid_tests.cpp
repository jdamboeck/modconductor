#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"

using namespace modconductor::ui;

namespace {

std::string row(const CellGrid& g, int y, int cells = 1 << 20) {
  std::string out;
  for (int x = 0; x < g.width() && x < cells; ++x) appendUtf8(out, g.get(x, y).ch);
  return out;
}

std::vector<std::string> splitLines(const std::string& s) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (start < s.size()) {
    const auto nl = s.find('\n', start);
    out.push_back(s.substr(start, nl - start));
    start = nl + 1;
  }
  return out;
}

void testText() {
  CellGrid g(40, 3);
  const int n = g.text(0, 0, "Songs from the synthetic style", pal::fg, std::nullopt, 27);
  CHECK_EQ(n, 27);
  CHECK_EQ(row(g, 0, 29), std::string("Songs from the synthetic s…  "));

  g.clear();
  CHECK_EQ(g.text(0, 1, "abc", std::nullopt, std::nullopt, 1), 1);
  CHECK_EQ(row(g, 1).substr(0, 3), std::string("a  "));
  CHECK_EQ(g.text(0, 1, "xyz", std::nullopt, std::nullopt, 0), 0);
  CHECK_EQ(g.text(0, 1, "xyz", std::nullopt, std::nullopt, -3), 0);
  CHECK_EQ(row(g, 1).substr(0, 3), std::string("a  "));
  CHECK_EQ(g.text(0, 2, "ab", std::nullopt, std::nullopt, 2), 2);   // fits exactly
  CHECK_EQ(g.text(0, 2, "abc", std::nullopt, std::nullopt, 2), 2);  // "a…"
  CHECK_EQ(row(g, 2, 4), std::string("a…  "));

  // Multi-byte input counts code points.
  g.clear();
  CHECK_EQ(g.text(0, 0, "─│·"), 3);
  CHECK(g.get(2, 0).ch == U'·');
}

void testRtext() {
  CellGrid g(10, 1);
  CHECK_EQ(g.rtext(9, 0, "abc"), 3);
  CHECK(g.get(6, 0).ch == U' ');
  CHECK(g.get(7, 0).ch == U'a');
  CHECK(g.get(9, 0).ch == U'c');
  g.clear();
  g.rtext(1, 0, "abcd");  // starts at -2: out-of-grid cells are ignored
  CHECK(g.get(0, 0).ch == U'c');
  CHECK(g.get(1, 0).ch == U'd');
}

void testSetColours() {
  CellGrid g(4, 2);
  g.set(1, 1, U'x', pal::acc, pal::sel);
  CHECK(g.get(1, 1).ch == U'x');
  CHECK(g.get(1, 1).fg == pal::acc);
  CHECK(g.get(1, 1).bg == pal::sel);
  g.set(1, 1, U'y');  // no colours: keep
  CHECK(g.get(1, 1).ch == U'y');
  CHECK(g.get(1, 1).fg == pal::acc);
  CHECK(g.get(1, 1).bg == pal::sel);
  g.set(1, 1, U'z', pal::hi);  // fg only
  CHECK(g.get(1, 1).fg == pal::hi);
  CHECK(g.get(1, 1).bg == pal::sel);
  g.set(1, 1, U'w', std::nullopt, pal::head);  // bg only
  CHECK(g.get(1, 1).fg == pal::hi);
  CHECK(g.get(1, 1).bg == pal::head);
  // Defaults and out-of-grid writes.
  CHECK(g.get(0, 0).ch == U' ');
  CHECK(g.get(0, 0).fg == pal::fg);
  CHECK(g.get(0, 0).bg == pal::bg);
  g.set(-1, 0, U'q');
  g.set(4, 0, U'q');
  g.set(0, 2, U'q');
  CHECK_EQ(g.toString(), std::string("    \n w  \n"));
}

void testFillAndClip() {
  CellGrid g(8, 4);
  {
    ClipScope clip(g, ClipRect{2, 1, 3, 2});
    g.fill(0, 0, 8, 4, U'#', pal::hi);
    g.bgfill(0, 0, 8, 4, pal::sel);
    g.text(0, 1, "abcdefgh");
    CHECK_EQ(g.text(0, 3, "zz"), 2);  // returns cells including clipped ones
  }
  CHECK(!g.clip().has_value());
  CHECK_EQ(row(g, 0), std::string("        "));
  CHECK_EQ(row(g, 1), std::string("  cde   "));
  CHECK_EQ(row(g, 2), std::string("  ###   "));
  CHECK_EQ(row(g, 3), std::string("        "));
  CHECK(g.get(2, 1).bg == pal::sel);
  CHECK(g.get(4, 2).bg == pal::sel);
  CHECK(g.get(5, 1).bg == pal::bg);
  CHECK(g.get(1, 1).bg == pal::bg);
  CHECK(g.get(2, 3).bg == pal::bg);
  CHECK(g.get(2, 2).fg == pal::hi);
  CHECK(g.get(0, 0).fg == pal::fg);

  // Nested scopes restore the previous clip.
  g.setClip(ClipRect{0, 0, 1, 1});
  {
    ClipScope inner(g, ClipRect{1, 1, 1, 1});
    CHECK(g.clip()->x == 1);
  }
  CHECK(g.clip()->x == 0);
  g.clearClip();

  // bgfill and fill without a clip, partly out of the grid.
  g.bgfill(6, 2, 10, 10, pal::head);
  CHECK(g.get(7, 3).bg == pal::head);
  g.fill(-2, -2, 3, 3, U'+');
  CHECK(g.get(0, 0).ch == U'+');
  CHECK(g.get(1, 0).ch == U' ');
}

void testBox() {
  CellGrid g(42, 5);
  g.box(0, 0, 42, 5, "Playlist", pal::line, pal::acc, "18 modules");
  CHECK_EQ(row(g, 0), std::string("┌─ Playlist ──────────────── 18 modules ─┐"));
  CHECK_EQ(row(g, 4, 3), std::string("└──"));
  CHECK(g.get(0, 2).ch == U'│');
  CHECK(g.get(41, 2).ch == U'│');
  CHECK(g.get(41, 4).ch == U'┘');
  CHECK(g.get(0, 0).fg == pal::line);
  CHECK(g.get(3, 0).fg == pal::acc);       // title
  CHECK(g.get(2, 0).fg == pal::acc);       // the space before the title
  CHECK(g.get(30, 0).fg == pal::dim);      // right label
  CHECK(g.get(20, 0).fg == pal::line);

  // Long title: ' '+title+' ' truncated to w-4 with an ellipsis.
  CellGrid h(12, 3);
  h.box(0, 0, 12, 3, "A very long title");
  CHECK_EQ(row(h, 0), std::string("┌─ A very…─┐"));

  // Title colour is optional (default acc); no title, no right label.
  CellGrid k(6, 3);
  k.box(0, 0, 6, 3);
  CHECK_EQ(row(k, 0), std::string("┌────┐"));
}

void testRoundTrip() {
  namespace fs = std::filesystem;
  int files = 0;
  for (const char* set : {"4ch", "18ch"}) {
    const fs::path dir = fs::path(MODCONDUCTOR_SNAPSHOT_DIR) / set;
    REQUIRE(fs::is_directory(dir));
    for (const auto& e : fs::directory_iterator(dir)) {
      if (e.path().extension() != ".txt") continue;
      std::ifstream in(e.path(), std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      const std::string txt = ss.str();
      const auto lines = splitLines(txt);
      REQUIRE(!lines.empty());

      int w = 0;
      for (std::size_t i = 0; i < lines[0].size();) {
        decodeUtf8(lines[0], i);
        ++w;
      }
      CellGrid g(w, static_cast<int>(lines.size()));
      for (std::size_t y = 0; y < lines.size(); ++y) g.text(0, static_cast<int>(y), lines[y]);
      CHECK(g.toString() == txt);
      ++files;
    }
  }
  CHECK_EQ(files, 14);

  // U+0000 is output as a space.
  CellGrid z(2, 1);
  z.set(0, 0, U'\0');
  CHECK_EQ(z.toString(), std::string("  \n"));
}

void testResize() {
  CellGrid g(10, 4);
  g.set(9, 3, U'x');
  g.resize(5, 2);  // shrink: storage reused, contents reset
  CHECK_EQ(g.width(), 5);
  CHECK_EQ(g.height(), 2);
  CHECK_EQ(g.toString(), std::string("     \n     \n"));
  g.resize(20, 10);
  CHECK_EQ(g.toString().size(), static_cast<std::size_t>(21 * 10));
  CHECK(g.get(25, 25).ch == U' ');
}

}  // namespace

int main() {
  testText();
  testRtext();
  testSetColours();
  testFillAndClip();
  testBox();
  testRoundTrip();
  testResize();
  return check::report();
}
