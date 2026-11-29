// Analysis of "Cydonian Sky" by dubmood (XM): the static data behind the 18ch T0
// snapshot. Skips (exit 77) when MODCONDUCTOR_TEST_SONG is unset.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <libopenmpt/libopenmpt.hpp>
#include <string>
#include <vector>

#include "core/song_info.hpp"
#include "core/xmp_art.hpp"
#include "support/check.hpp"
#include "support/song.hpp"

using namespace modconductor;

namespace {

std::string hex2(int v) {
  char b[8];
  std::snprintf(b, sizeof b, "%02X", v);
  return b;
}

}  // namespace

int main() {
  const std::filesystem::path song = require_test_song();
  std::ifstream f(song, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  REQUIRE(!bytes.empty());
  openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());

  // Instruments 1-4 looped, 5-8 one-shot (the snapshot's loop / 1-shot).
  InstrumentArt art;
  art.inst.resize(8);
  for (int i = 0; i < 8; ++i) {
    art.inst[static_cast<std::size_t>(i)].has_art = true;
    art.inst[static_cast<std::size_t>(i)].loop = i < 4;
  }
  const auto si = build_song_info(mod, &art);

  CHECK_EQ(si->nch, 18);
  CHECK_EQ(si->nins, 8);
  CHECK_EQ(si->npat, 12);
  CHECK_EQ(si->norders, 16);
  CHECK_EQ(si->tracker.rfind("FastTracker", 0), std::size_t(0));  // deviation from #4 ("FastTracker v2.00"): libopenmpt 0.8 reports "FastTracker 2 or compatible"
  CHECK_EQ(si->type, "xm");
  CHECK(si->family == FxFamily::ModXm);

  const char* kPatterns[] = {"01", "02", "03", "04", "05", "00", "00", "07",
                             "06", "08", "08", "09", "07", "0A", "0A", "0B"};
  REQUIRE(si->order_pattern.size() == 16);
  for (int o = 0; o < 16; ++o) CHECK_EQ(hex2(si->order_pattern[static_cast<std::size_t>(o)]), kPatterns[o]);

  std::string labels;
  for (const Group& g : si->groups) labels += (labels.empty() ? "" : " | ") + g.label;
  CHECK_EQ(labels, "1-3 | 04 | 5-12 | 13-14 | 15-16 | 17 | 18");
  CHECK_EQ(si->groups.size(), std::size_t(7));

  CHECK_EQ(si->key, "A minor");
  CHECK((si->drums == std::vector<int>{5, 6, 7, 8}));

  struct Want {
    int ins, hits;
    const char* chans;  // expected chan_list (prefix for instrument 1)
  };
  const Want want[] = {{1, 1237, "1-3,13-14,17"}, {2, 459, "4"}, {3, 343, "5-16"}, {4, 48, "13"},
                       {5, 215, "17-18"},         {6, 466, "17"}, {7, 120, "17"},  {8, 86, "18"}};
  REQUIRE(si->inst.size() >= 8);
  for (const Want& w : want) {
    const InstStats& st = si->inst[static_cast<std::size_t>(w.ins - 1)];
    CHECK_EQ(st.hits, w.hits);
    const std::string cl = chan_list(st.chans);
    if (w.ins == 1) CHECK_EQ(cl.rfind(w.chans, 0), std::size_t(0));
    else CHECK_EQ(cl, w.chans);
  }

  // Last order: the slices 7-wide song-map cells sample are empty for every group.
  REQUIRE(si->fine.size() == 16);
  for (const Group& g : si->groups) {
    for (int slice : {0, 2, 4, 6, 9, 11, 13}) {
      int sum = 0;
      for (int c = g.from; c <= g.to; ++c)
        sum += si->fine[15][static_cast<std::size_t>(c)][static_cast<std::size_t>(slice)];
      CHECK_EQ(sum, 0);
    }
  }

  // Timeline total formats as 3:12 (fmtTime floors to whole seconds).
  const int secs = static_cast<int>(std::floor(si->timeline_total_s));
  char buf[16];
  std::snprintf(buf, sizeof buf, "%d:%02d", secs / 60, secs % 60);
  CHECK_EQ(std::string(buf), "3:12");  // was 3:00 (180 s) before #49 extended the timeline to libopenmpt's end
  // libopenmpt plays on past the F00 in order 15, so the timeline covers the whole song (#49).
  CHECK(std::abs(si->duration_s - si->timeline_total_s) < 1.0);

  // order_start_s: one per order, non-decreasing, first at 0.
  REQUIRE(si->order_start_s.size() == 16);
  CHECK(si->order_start_s[0] == 0.0);
  for (std::size_t o = 1; o < 16; ++o) CHECK(si->order_start_s[o] >= si->order_start_s[o - 1]);

  return check::report();
}
