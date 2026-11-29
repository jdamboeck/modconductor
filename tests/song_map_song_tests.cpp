// Song map panel with the test song ("Cydonian Sky" by dubmood, XM): the map
// rect of the frozen-state frame must match docs/design/snapshots/{4ch,18ch}/*.txt
// character for character at the 7 snapshot sizes. Density cells are static song
// data, so nothing in the map rect is masked. Skips (77) without
// MODCONDUCTOR_TEST_SONG.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "golden/fixture.hpp"
#include "golden/masks.hpp"
#include "support/check.hpp"
#include "support/song.hpp"
#include "ui/cell_grid.hpp"
#include "ui/layout.hpp"

using namespace modconductor;

namespace {

std::vector<std::u32string> lines(const std::string& text) {
  std::vector<std::u32string> out;
  std::u32string cur;
  for (std::size_t i = 0; i < text.size();) {
    const char32_t c = ui::decodeUtf8(text, i);
    if (c == U'\n') {
      out.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

std::string readFile(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

std::string utf8(const std::u32string& s) {
  std::string o;
  for (char32_t c : s) ui::appendUtf8(o, c);
  return o;
}

}  // namespace

int main() {
  const auto path = require_test_song();
  const auto bytes = golden::readSongBytes(path.string());

  for (const std::string variant : {"4ch", "18ch"}) {
    const golden::Fixture fx = golden::makeFixture(bytes, variant);
    for (const golden::GoldenSize& sz : golden::goldenSizes()) {
      const std::string name = variant + " " + golden::snapshotName(sz);
      ui::FrameLayout fl;
      const ui::CellGrid grid = golden::renderGolden(fx, sz.cols, sz.rows, &fl);
      const auto& box = fl.layout.box(ui::BoxId::Map);
      if (!box) {
        if (std::string(sz.tier) != "T6") std::printf("FAIL %s: no song map box\n", name.c_str());
        CHECK(std::string(sz.tier) == "T6");
        continue;
      }
      const auto got = lines(grid.toString());
      const auto want = lines(
          readFile(std::filesystem::path(MODCONDUCTOR_SNAPSHOT_DIR) / variant / (golden::snapshotName(sz) + ".txt")));
      bool ok = got.size() == want.size() && static_cast<int>(got.size()) >= box->y + box->h;
      for (int y = box->y; ok && y < box->y + box->h; ++y) {
        const auto x = static_cast<std::size_t>(box->x), w = static_cast<std::size_t>(box->w);
        const std::u32string a = got[static_cast<std::size_t>(y)].substr(x, w);
        const std::u32string b = want[static_cast<std::size_t>(y)].substr(x, w);
        if (a != b) {
          ok = false;
          std::printf("%s row %d\n  want %s\n  got  %s\n", name.c_str(), y - box->y, utf8(b).c_str(), utf8(a).c_str());
        }
      }
      if (!ok) std::printf("FAIL %s: song map rect differs from the snapshot\n", name.c_str());
      CHECK(ok);
    }
  }
  return check::report();
}
