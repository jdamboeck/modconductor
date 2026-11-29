// song_info on generated MODs (no song needed).

#include <cmath>
#include <cstring>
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

void put16(std::vector<unsigned char>& v, std::size_t at, unsigned x) {
  v[at] = static_cast<unsigned char>(x & 255);
  v[at + 1] = static_cast<unsigned char>(x >> 8);
}

struct S3mFx {
  int row, effect, param;  // effect: 1 = A, 2 = B, 3 = C, 20 = T
};

// A minimal S3M: one channel, no samples, `norders` copies of patterns (pattern 0 carries
// the effects, pattern 1 is empty).
std::vector<unsigned char> make_s3m(const std::vector<S3mFx>& fx, int norders,
                                    const std::vector<unsigned char>& order_list = {}) {
  std::vector<unsigned char> v(0x60, 0);
  std::memcpy(v.data(), "s3m test", 8);
  v[28] = 0x1A;
  v[29] = 16;
  put16(v, 32, static_cast<unsigned>(norders));
  put16(v, 34, 0);  // instruments
  put16(v, 36, 2);  // patterns
  put16(v, 38, 0);
  put16(v, 40, 0x1320);
  put16(v, 42, 2);
  std::memcpy(v.data() + 44, "SCRM", 4);
  v[48] = 64;   // global volume
  v[49] = 6;    // initial speed
  v[50] = 125;  // initial tempo
  v[51] = 0xB0;
  for (int i = 0; i < 32; ++i) v[64 + static_cast<std::size_t>(i)] = i == 0 ? 0 : 255;
  for (int o = 0; o < norders; ++o)
    v.push_back(order_list.empty() ? static_cast<unsigned char>(o == 0 ? 0 : 1)
                                   : order_list[static_cast<std::size_t>(o)]);
  const std::size_t ptrs = v.size();
  v.resize(ptrs + 4, 0);
  while (v.size() % 16) v.push_back(0);
  std::vector<unsigned char> pat0;
  for (int r = 0; r < 64; ++r) {
    for (const S3mFx& f : fx)
      if (f.row == r) {
        pat0.push_back(0x80);  // channel 0, effect + param
        pat0.push_back(static_cast<unsigned char>(f.effect));
        pat0.push_back(static_cast<unsigned char>(f.param));
      }
    pat0.push_back(0);
  }
  put16(v, ptrs, static_cast<unsigned>(v.size() / 16));
  const unsigned len0 = static_cast<unsigned>(pat0.size() + 2);
  const std::size_t at0 = v.size();
  v.resize(at0 + 2);
  put16(v, at0, len0);
  v.insert(v.end(), pat0.begin(), pat0.end());
  while (v.size() % 16) v.push_back(0);
  put16(v, ptrs + 2, static_cast<unsigned>(v.size() / 16));
  const std::size_t at1 = v.size();
  v.resize(at1 + 2 + 64, 0);
  put16(v, at1, 66);
  return v;
}

// A minimal XM: one channel, no instruments, `norders` orders over `npat` 64-row patterns;
// `fx` puts an effect (type, param) on a row of a pattern.
struct XmFx {
  int pattern, row, effect, param;  // effect: 0xF = speed/tempo
};

std::vector<unsigned char> make_xm(const std::vector<XmFx>& fx, int norders, int npat) {
  std::vector<unsigned char> v(60 + 276, 0);
  std::memcpy(v.data(), "Extended Module: ", 17);
  std::memcpy(v.data() + 17, "xm test", 7);
  v[37] = 0x1A;
  put16(v, 58, 0x0104);
  put16(v, 60, 276);  // low half of the 32-bit header size
  put16(v, 64, static_cast<unsigned>(norders));
  put16(v, 66, 0);
  put16(v, 68, 1);  // channels
  put16(v, 70, static_cast<unsigned>(npat));
  put16(v, 72, 0);  // instruments
  put16(v, 74, 1);  // linear frequencies
  put16(v, 76, 6);  // default speed
  put16(v, 78, 125);
  for (int o = 0; o < norders; ++o) v[80 + static_cast<std::size_t>(o)] = static_cast<unsigned char>(o % npat);
  for (int p = 0; p < npat; ++p) {
    const std::size_t at = v.size();
    v.resize(at + 9 + 64 * 5, 0);
    put16(v, at, 9);
    v[at + 4] = 0;
    put16(v, at + 5, 64);
    put16(v, at + 7, 64 * 5);
    for (const XmFx& f : fx)
      if (f.pattern == p) {  // unpacked cell: note, instrument, volume, effect, param
        const std::size_t c = at + 9 + static_cast<std::size_t>(f.row) * 5;
        v[c + 3] = static_cast<unsigned char>(f.effect);
        v[c + 4] = static_cast<unsigned char>(f.param);
      }
  }
  return v;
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

  // F00 (speed 0): libopenmpt ignores it in MODs, so the timeline runs on past it, both in
  // the middle of a song and in the last order, and matches duration_s within one row.
  {
    for (int where = 0; where < 2; ++where) {
      ModuleSpec spec = base(1, {0, 1});
      spec.patterns[where].at(5, 2) = {0, 0, 'F', 0x00};
      const auto si = build(spec);
      CHECK_EQ(int(si->timeline.size()), 128);
      CHECK_EQ(si->order_first_row[1], 64);
      const double row_s = 6 * 2.5 / 125;
      CHECK(std::abs(si->duration_s - si->timeline_total_s) <= row_s + 1e-6);
      CHECK(si->timeline_total_s > 15.0);
      CHECK(si->order_start_s[1] > si->order_start_s[0]);
    }
  }

  // F00 on every row: only the first F00 row is probed against libopenmpt (the answer is a
  // property of the format), so this stays fast and the timeline runs the whole song.
  {
    ModuleSpec spec = base(1, {0, 1});
    for (int r = 0; r < 64; ++r) spec.patterns[0].at(r, 1) = {0, 0, 'F', 0x00};
    const auto si = build(spec);
    CHECK_EQ(int(si->timeline.size()), 128);
    CHECK(std::abs(si->duration_s - si->timeline_total_s) <= 6 * 2.5 / 125 + 1e-6);
  }

  // F00 on the very last row of the last order: the timeline is the same length as without
  // it and still matches duration_s. This does not independently verify the stop branch (the
  // order loop ends here anyway, and libopenmpt 0.8 ignores F00 in MODs, so the branch is not
  // reachable from a generated MOD or XM; libopenmpt 0.8 ignores F00 in both).
  {
    ModuleSpec spec = base(1, {0, 1});
    spec.patterns[1].at(63, 0) = {0, 0, 'F', 0x00};
    const auto si = build(spec);
    CHECK_EQ(int(si->timeline.size()), 128);
    CHECK(std::abs(si->duration_s - si->timeline_total_s) <= 6 * 2.5 / 125 + 1e-6);
  }

  // F00 in an XM (the format the issue names): same rule as the MOD cases, middle and last order.
  for (int where = 0; where < 2; ++where) {
    const auto bytes = make_xm({{where, 5, 0xF, 0}}, 2, 2);
    openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    const auto si = build_song_info(mod, nullptr);
    CHECK_EQ(si->type, "xm");
    CHECK(si->family == FxFamily::ModXm);
    const double row_s = 6 * 2.5 / 125;
    CHECK(si->timeline_total_s > 15.0);
    CHECK(std::abs(si->duration_s - si->timeline_total_s) <= row_s + 1e-6);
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
  // S3M/IT family timeline rules: A sets speed (A00 ignored), T >= 0x20 sets tempo
  // (T1x does not), C is the pattern break (BCD row).
  {
    const auto bytes = make_s3m({{0, 1, 3}, {2, 1, 0}, {4, 20, 0x96}, {6, 20, 0x10}, {8, 3, 0x10}}, 2);
    openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    const auto si = build_song_info(mod, nullptr);
    CHECK_EQ(si->type, "s3m");
    CHECK(si->family == FxFamily::S3mIt);
    const double eps = 1e-9;
    CHECK_EQ(si->timeline[0].speed, 3);
    CHECK(std::abs((si->timeline[1].t_s - si->timeline[0].t_s) - 3 * 2.5 / 125) < eps);
    CHECK_EQ(si->timeline[3].speed, 3);  // A00 leaves the speed alone
    CHECK(std::abs(si->timeline[4].tempo - 150) < eps);
    CHECK(std::abs(si->timeline[7].tempo - 150) < eps);  // T10 is a slide, not a tempo
    CHECK_EQ(int(si->timeline.size()), 9 + (64 - 10));  // C10 breaks to row 10 of order 1
    CHECK_EQ(si->timeline[9].order, 1);
    CHECK_EQ(si->timeline[9].row, 10);
  }

  // Skip (+++, 254) and stop (---, 255) order entries: the skip is passed over, the stop
  // ends the timeline, and orders after it stay unvisited.
  {
    const auto bytes = make_s3m({}, 5, {0, 254, 1, 255, 0});
    openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    REQUIRE(mod.is_order_skip_entry(1));
    REQUIRE(mod.is_order_stop_entry(3));
    const auto si = build_song_info(mod, nullptr);
    CHECK_EQ(int(si->timeline.size()), 128);
    CHECK_EQ(si->order_first_row[0], 0);
    CHECK_EQ(si->order_first_row[1], -1);
    CHECK_EQ(si->order_first_row[2], 64);
    CHECK_EQ(si->order_first_row[3], -1);
    CHECK_EQ(si->order_first_row[4], -1);
  }

  return check::report();
}
