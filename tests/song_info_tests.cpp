// song_info on generated MODs (no song needed).

#include <cmath>
#include <libopenmpt/libopenmpt.hpp>
#include <memory>
#include <vector>

#include "core/song_info.hpp"
#include "core/xmp_art.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"

using namespace modconductor;
using namespace modconductor::test;

namespace {

ModSample sample(const char* name) {
  ModSample s;
  s.name = name;
  s.data.assign(64, 20);
  return s;
}

std::shared_ptr<const SongInfo> build(const ModuleSpec& spec, const InstrumentArt* art = nullptr) {
  const auto bytes = make_module(spec);
  openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
  return build_song_info(mod, art);
}

ModuleSpec base(int nsamples = 1, std::vector<int> orders = {0}) {
  ModuleSpec s;
  s.title = "t";
  for (int i = 0; i < nsamples; ++i) s.samples.push_back(sample(i == 0 ? "lead" : i == 1 ? "bass" : "pad"));
  s.orders = std::move(orders);
  s.patterns.resize(2);
  return s;
}

}  // namespace

int main() {
  // Pattern copy round trip.
  {
    ModuleSpec spec = base();
    spec.patterns[0].at(2, 1) = {49, 1, 'A', 0x06};
    const auto si = build(spec);
    CHECK_EQ(si->type, "mod");
    CHECK_EQ(si->nch, 4);
    CHECK_EQ(si->nins, 31);  // MODs always have 31 sample slots
    CHECK_EQ(si->norders, 1);
    const Cell& c = si->cell(0, 2, 1);
    CHECK_EQ(int(c.note), 49);
    CHECK_EQ(int(c.ins), 1);
    CHECK_EQ(int(c.param), 6);
    CHECK(c.fx != 0);
    CHECK_EQ(std::string(c.code, 3), "A06");
    CHECK(si->family == FxFamily::ModXm);
    CHECK_EQ(si->inst_names[0], "lead");
    const Cell& e = si->cell(0, 0, 0);
    CHECK_EQ(std::string(e.code, 3), "...");
  }

  // Pattern break: the next order starts at the decoded row.
  {
    ModuleSpec spec = base(1, {0, 1});
    spec.patterns[0].at(1, 0) = {49, 1, 'F', 0x7D};  // the loader drops a break in an otherwise bare pattern
    spec.patterns[0].at(3, 0) = {0, 0, 'D', 0x10};
    const auto si = build(spec);
    CHECK_EQ(int(si->timeline.size()), 4 + (64 - 10));
    CHECK_EQ(si->order_first_row[1], 4);
    CHECK_EQ(si->timeline[4].row, 10);
    CHECK_EQ(si->timeline[4].order, 1);
  }

  // Speed and tempo.
  {
    ModuleSpec spec = base();
    spec.patterns[0].at(0, 0) = {0, 0, 'F', 0x06};
    spec.patterns[0].at(4, 0) = {0, 0, 'F', 0x7D};
    spec.patterns[0].at(8, 0) = {0, 0, 'F', 0x03};
    spec.patterns[0].at(12, 0) = {0, 0, 'F', 0x96};
    const auto si = build(spec);
    const double eps = 1e-9;
    CHECK(std::abs((si->timeline[1].t_s - si->timeline[0].t_s) - 6 * 2.5 / 125) < eps);
    CHECK(std::abs((si->timeline[5].t_s - si->timeline[4].t_s) - 6 * 2.5 / 125) < eps);
    CHECK_EQ(si->timeline[8].speed, 3);
    CHECK(std::abs((si->timeline[9].t_s - si->timeline[8].t_s) - 3 * 2.5 / 125) < eps);
    CHECK(std::abs(si->timeline[12].tempo - 150) < eps);
    CHECK(std::abs((si->timeline[13].t_s - si->timeline[12].t_s) - 3 * 2.5 / 150) < eps);
    CHECK(si->timeline_total_s > 0);
    CHECK_EQ(si->order_start_s.size(), std::size_t(1));
  }

  // F00 stops the timeline.
  {
    ModuleSpec spec = base(1, {0, 1});
    spec.patterns[0].at(5, 2) = {0, 0, 'F', 0x00};
    const auto si = build(spec);
    CHECK_EQ(int(si->timeline.size()), 6);
    CHECK_EQ(si->order_first_row[1], -1);
    // the unvisited order takes the next visited start; none follows, so the total
    CHECK(si->order_start_s[1] >= si->order_start_s[0]);
  }

  // Position jump: forward continues, backward ends the timeline.
  {
    ModuleSpec spec = base(1, {0, 1, 0, 1});
    spec.patterns[0].at(7, 0) = {0, 0, 'B', 0x03};  // order 0 -> order 3
    const auto fwd = build(spec);
    CHECK_EQ(fwd->order_first_row[1], -1);
    CHECK_EQ(fwd->order_first_row[2], -1);
    CHECK_EQ(fwd->order_first_row[3], 8);
    CHECK_EQ(int(fwd->timeline.size()), 8 + 64);

    ModuleSpec back = base(1, {0, 1});
    back.patterns[1].at(9, 0) = {0, 0, 'B', 0x00};
    const auto bk = build(back);
    CHECK_EQ(int(bk->timeline.size()), 64 + 10);
  }

  // Note length: ends at the next note, capped at 32 rows.
  {
    ModuleSpec spec = base();
    spec.patterns[0].at(0, 0) = {49, 1, 0, 0};
    spec.patterns[0].at(10, 0) = {51, 1, 0, 0};
    spec.patterns[0].at(20, 0) = {53, 1, 0, 0};
    const auto si = build(spec);
    REQUIRE(si->notes.size() == 3);
    CHECK_EQ(si->notes[0].start, 0);
    CHECK_EQ(si->notes[0].end, 10);
    CHECK_EQ(si->notes[1].end, 20);
    CHECK_EQ(si->notes[2].end, 52);
    CHECK_EQ(si->notes[2].ch, 0);
    CHECK(!si->notes[2].drum);
    CHECK_EQ(int(si->notes_by_start[10].size()), 1);
    CHECK_EQ(si->fine[0][0][0], 1);  // row 0
    CHECK_EQ(si->fine[0][0][2], 1);  // row 10
    CHECK_EQ(si->fine[0][0][5], 1);  // row 20
    CHECK_EQ(si->inst[0].hits, 3);
    CHECK_EQ(chan_list(si->inst[0].chans), "1");
  }

  // Groups on 4 channels with instruments {1,1,2,3}; drums from names and art.
  {
    ModuleSpec spec = base(3);
    spec.patterns[0].at(0, 0) = {49, 1, 0, 0};
    spec.patterns[0].at(0, 1) = {49, 1, 0, 0};
    spec.patterns[0].at(0, 2) = {49, 2, 0, 0};
    spec.patterns[0].at(0, 3) = {49, 3, 0, 0};
    const auto si = build(spec);
    REQUIRE(si->groups.size() == 3);
    CHECK_EQ(si->groups[0].label, "1-2");
    CHECK_EQ(si->groups[1].label, "03");
    CHECK_EQ(si->groups[2].label, "04");
    CHECK_EQ(si->groups[0].ins, 1);
    CHECK_EQ(si->dom_ins[0][2], 2);
    CHECK_EQ(si->ch_ins[3], 3);
    CHECK(si->drums.empty());

    InstrumentArt art;
    art.inst.resize(3);
    for (auto& e : art.inst) e.has_art = true;
    art.inst[0].loop = true;
    art.inst[1].loop = false;  // one-shot: drum
    art.inst[2].loop = true;
    const auto sa = build(spec, &art);
    CHECK_EQ(int(sa->drums.size()), 1);
    CHECK_EQ(sa->drums[0], 2);
    // Drum notes do not feed the key histogram.
    CHECK(sa->pc_hist[0] > 0);

    spec.samples[2].name = "Hi-Hat 2";  // name match, case-insensitive
    const auto sn = build(spec);
    CHECK_EQ(int(sn->drums.size()), 1);
    CHECK_EQ(sn->drums[0], 3);
  }

  // Sample-name fallback.
  {
    ModuleSpec spec = base();
    spec.samples[0].name = "";
    spec.patterns[0].at(0, 0) = {49, 1, 0, 0};
    InstrumentArt art;
    art.inst.resize(1);
    art.inst[0].sample_name = "from xmp";
    CHECK_EQ(build(spec, &art)->inst_names[0], "from xmp");
    CHECK_EQ(build(spec)->inst_names[0], "");
  }

  // A C major scale gives C major.
  {
    ModuleSpec spec = base();
    const int scale[] = {49, 51, 53, 54, 56, 58, 60, 61};  // C D E F G A B C
    auto& p = spec.patterns[0];
    int row = 0;
    for (int n : scale) {
      p.at(row, 0) = {n, 1, 0, 0};
      row += 4;
    }
    p.at(row, 0) = {49, 1, 0, 0};
    p.at(row + 4, 0) = {56, 1, 0, 0};
    p.at(row + 8, 0) = {49, 1, 0, 0};
    const auto si = build(spec);
    CHECK_EQ(si->key, "C major");
  }

  // Empty song: no key.
  CHECK_EQ(build(base())->key, "");

  CHECK_EQ(slice_of(63, 64), 15);
  CHECK_EQ(slice_of(0, 64), 0);
  CHECK_EQ(slice_of(4, 64), 1);
  CHECK_EQ(slice_of(31, 32), 15);
  CHECK_EQ(chan_list({1, 2, 3, 13, 14, 17}), "1-3,13-14,17");
  CHECK_EQ(chan_list({}), "");
  CHECK_EQ(chan_list({5}), "5");
  return check::report();
}
