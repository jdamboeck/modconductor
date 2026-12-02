// Golden tests (1.5): the fixed-state render at 7 sizes for 4ch and 18ch,
// compared with docs/design/snapshots/{4ch,18ch}/*.txt region by region.
//
//   golden_tests <4ch|18ch> <WxH>   one case (what ctest runs)
//   golden_tests                    all 14 cases
//
// Needs MODCONDUCTOR_TEST_SONG ("Cydonian Sky" by dubmood, XM); exits 77 (skip)
// when it is unset. There is no update mode: the snapshots are never written.
// A failing case writes its render to <build>/golden_out/<variant>/<WxH>.txt.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "golden/compare.hpp"
#include "golden/fixture.hpp"
#include "golden/masks.hpp"
#include "support/check.hpp"
#include "support/song.hpp"

using namespace modconductor;
using namespace modconductor::golden;

namespace {

std::string readFile(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

std::string groupLabels(const SongInfo& s) {
  std::string out;
  for (const Group& g : s.groups) out += (out.empty() ? "" : "·") + g.label;
  return out;
}

// Runs one case; returns true when it passed.
bool runCase(const Fixture& fx, const GoldenSize& sz) {
  const std::string name = fx.variant + " " + sizeName(sz.cols, sz.rows);
  std::printf("== %s (%s)\n", name.c_str(), sz.tier);

  const std::filesystem::path snap = std::filesystem::path(MODCONDUCTOR_SNAPSHOT_DIR) / fx.variant /
                                     (snapshotName(sz) + ".txt");
  const std::string text = readFile(snap);
  if (const std::string err = checkSnapshotShape(text, sz.cols, sz.rows); !err.empty()) {
    std::printf("  FAIL snapshot %s %s\n", (fx.variant + "/" + snapshotName(sz) + ".txt").c_str(), err.c_str());
    return false;
  }
  const Screen want = decodeScreen(text);

  ui::FrameLayout drawn;
  const ui::CellGrid grid = renderGolden(fx, sz.cols, sz.rows, &drawn);
  const Screen got = screenOf(grid);
  const TransportExpect transport = transportExpect(fx, drawn);
  const CaseSpec spec = caseSpec(fx, sz.cols, sz.rows, &transport);

  bool ok = true;
  if (!spec.layout.tier || std::string(spec.layout.tier->id) != sz.tier) {
    std::printf("  FAIL tier is %s, the snapshot name says %s\n", spec.layout.tier ? spec.layout.tier->id : "none",
                sz.tier);
    ok = false;
  }
  if (fx.info->nch != variantChannels(fx.variant)) {
    std::printf("  FAIL nch is %d, expected %d\n", fx.info->nch, variantChannels(fx.variant));
    ok = false;
  }

  const CaseResult res = compareCase(want, got, spec);
  std::fputs(formatReport(res).c_str(), stdout);
  for (const std::string& p : res.problems) std::printf("  FAIL %s\n", p.c_str());
  for (const RegionResult& r : res.regions)
    for (const std::string& d : r.details) std::fputs(d.c_str(), stdout);
  ok = ok && res.ok();

  // LA1: the card meta line is masked (no artist for XM), so check its text here.
  if (const auto card = nowPlayingCard(spec.layout.playlist, fx.info->nch); card.w > 4 && spec.layout.playlist.w > 0) {
    const auto row = [&](const Screen& s) {
      return s[static_cast<std::size_t>(card.y + 3)].substr(static_cast<std::size_t>(card.x + 2),
                                                             static_cast<std::size_t>(card.w - 4));
    };
    if (const std::string err = checkCardMetaLine(row(want), row(got)); !err.empty()) {
      std::printf("  FAIL %s %s\n", name.c_str(), err.c_str());
      ok = false;
    }
  }

  // Static colours against palette tokens, and determinism (a second render is identical).
  for (const std::string& line : checkColours(fx.variant, grid, want, spec.layout, true)) {
    std::fputs(line.c_str(), stdout);
    ok = false;
  }
  if (screenOf(renderGolden(fx, sz.cols, sz.rows)) != got) {
    std::printf("  FAIL a second render of the same state differs\n");
    ok = false;
  }

  {
    const std::filesystem::path out =
        std::filesystem::path(MODCONDUCTOR_GOLDEN_OUT_DIR) / fx.variant / (sizeName(sz.cols, sz.rows) + ".txt");
    std::error_code ec;
    std::filesystem::create_directories(out.parent_path(), ec);
    std::ofstream(out, std::ios::binary) << encodeScreen(annotateMasks(got, res));
    std::printf("  render written to golden_out/%s/%s.txt\n", fx.variant.c_str(), sizeName(sz.cols, sz.rows).c_str());
  }
  std::printf("  %s\n", ok ? "PASS" : "FAIL");
  return ok;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path song = require_test_song();

  std::vector<std::byte> bytes;
  try {
    bytes = readSongBytes(song.string());
  } catch (const std::exception& e) {
    std::printf("FAIL: %s\n", e.what());
    return 1;
  }

  std::vector<std::string> variants = {"4ch", "18ch"};
  std::vector<GoldenSize> sizes = goldenSizes();
  if (argc == 3) {
    variants = {argv[1]};
    sizes.clear();
    for (const GoldenSize& s : goldenSizes())
      if (sizeName(s.cols, s.rows) == argv[2]) sizes.push_back(s);
    if ((variants[0] != "4ch" && variants[0] != "18ch") || sizes.empty()) {
      std::fprintf(stderr, "usage: golden_tests [<4ch|18ch> <WxH>]\n");
      return 2;
    }
  } else if (argc != 1) {
    std::fprintf(stderr, "usage: golden_tests [<4ch|18ch> <WxH>]\n");
    return 2;
  }

  int failed = 0, ran = 0;
  for (const std::string& v : variants) {
    Fixture fx;
    try {
      fx = makeFixture(bytes, v);
    } catch (const std::exception& e) {
      std::printf("FAIL: fixture %s: %s\n", v.c_str(), e.what());
      return 1;
    }
    if (v == "18ch") {
      const std::string groups = groupLabels(*fx.info);
      if (groups != "1-3·04·5-12·13-14·15-16·17·18") {
        std::printf("FAIL: 18ch groups are %s\n", groups.c_str());
        ++failed;
      }
    }
    for (const GoldenSize& sz : sizes) {
      ++ran;
      if (!runCase(fx, sz)) ++failed;
    }
  }
  std::printf("%d of %d golden case(s) failed\n", failed, ran);
  return failed == 0 ? 0 : 1;
}
