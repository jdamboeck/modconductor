// Stem spike (issue #71): does summing several libopenmpt instances of one file,
// each with other channels muted, reproduce a single instance? Test code only;
// it uses libopenmpt directly. Results are written up in docs/plan/stem-spike.md.
//
//   stem_spike_tests          generated modules (always runs)
//   stem_spike_tests --song   the MODCONDUCTOR_TEST_SONG parts (skips without it)
//
// The printed "measure:" lines are the numbers the report quotes.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>
#include <libopenmpt/libopenmpt_ext.hpp>

#include "support/check.hpp"
#include "support/make_module.hpp"
#include "support/song.hpp"

namespace mt = modconductor::test;

namespace {

constexpr int kRate = 48000;
constexpr std::size_t kBlock = 1024;
// Tolerance for "sum of stems == single instance" (full scale = 1.0).
constexpr double kMaxTol = 2e-5;
constexpr double kRmsTol = 2e-6;
// Tolerance for one instance read with different block sizes.
constexpr double kBlockTol = 5e-6;

using Bytes = std::vector<std::byte>;
using Audio = std::vector<float>;  // interleaved stereo

std::size_t secs(double s) { return static_cast<std::size_t>(s * kRate); }

// --- Instances ----------------------------------------------------------------

struct Instance {
  std::unique_ptr<openmpt::module_ext> mod;
  openmpt::ext::interactive* inter = nullptr;

  // Mutes every channel outside [from, to].
  explicit Instance(const Bytes& bytes, int from = 0, int to = 1 << 20) {
    mod = std::make_unique<openmpt::module_ext>(static_cast<const void*>(bytes.data()), bytes.size());
    mod->ctl_set_boolean("seek.sync_samples", true);
    mod->set_repeat_count(-1);
    inter = static_cast<openmpt::ext::interactive*>(mod->get_interface(openmpt::ext::interactive_id));
    REQUIRE(inter != nullptr);
    for (int c = 0; c < channels(); ++c) inter->set_channel_mute_status(c, c < from || c > to);
  }
  int channels() const { return mod->get_num_channels(); }
  void mute_all(bool on) {
    for (int c = 0; c < channels(); ++c) inter->set_channel_mute_status(c, on);
  }

  // Silences every channel outside [from, to] by channel volume, not by mute.
  // A seek resets channel volumes, so this is repeated after every seek.
  void own_by_volume(int from, int to) {
    for (int c = 0; c < channels(); ++c) inter->set_channel_volume(c, c < from || c > to ? 0.0 : 1.0);
  }

  // Reads up to `frames`; shorter when the song ends (repeat count >= 0).
  Audio read_to_end(std::size_t frames, std::size_t block = kBlock) {
    Audio out(frames * 2, 0.0f);
    std::size_t off = 0;
    while (off < frames) {
      const std::size_t n = mod->read_interleaved_stereo(kRate, std::min(block, frames - off), out.data() + off * 2);
      if (n == 0) break;
      off += n;
    }
    out.resize(off * 2);
    return out;
  }

  Audio read(std::size_t frames, std::size_t block = kBlock) {
    Audio out(frames * 2, 0.0f);
    for (std::size_t off = 0; off < frames;) {
      const std::size_t n = std::min(block, frames - off);
      REQUIRE(mod->read_interleaved_stereo(kRate, n, out.data() + off * 2) == n);
      off += n;
    }
    return out;
  }
};

// Channel range of group g when nch channels are split into `groups`.
std::pair<int, int> group_range(int nch, int groups, int g) {
  return {g * nch / groups, (g + 1) * nch / groups - 1};
}

std::vector<Instance> make_stems(const Bytes& bytes, int groups) {
  const int nch = Instance(bytes).channels();
  std::vector<Instance> v;
  for (int g = 0; g < groups; ++g) {
    const auto [from, to] = group_range(nch, groups, g);
    v.emplace_back(bytes, from, to);
  }
  return v;
}

Audio read_sum(std::vector<Instance>& stems, std::size_t frames) {
  Audio sum(frames * 2, 0.0f);
  for (auto& s : stems) {
    const Audio a = s.read(frames);
    for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += a[i];
  }
  return sum;
}

// --- Comparison ----------------------------------------------------------------

struct Diff {
  double max = 0, rms = 0, ref_rms = 0;
  double last_s = -1;  // last time a sample differs by more than 1e-3; -1 = never
};

// Compares a against ref, starting at frame ref_off of ref.
Diff diff(const Audio& ref, const Audio& a, std::size_t ref_off = 0) {
  Diff d;
  REQUIRE(ref.size() >= ref_off * 2 + a.size());
  double sum = 0, ref_sum = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const double r = ref[ref_off * 2 + i];
    const double e = std::fabs(r - a[i]);
    d.max = std::max(d.max, e);
    sum += e * e;
    ref_sum += r * r;
    if (e > 1e-3) d.last_s = static_cast<double>(i / 2) / kRate;
  }
  d.rms = std::sqrt(sum / static_cast<double>(a.size()));
  d.ref_rms = std::sqrt(ref_sum / static_cast<double>(a.size()));
  return d;
}

float peak_of(const Audio& a) {
  float peak = 0;
  for (const float v : a) peak = std::max(peak, std::fabs(v));
  return peak;
}

void print(const std::string& what, const Diff& d) {
  std::printf("measure: %-44s max %.3g  rms %.3g  ref rms %.3g  last>1e-3 %.3f s\n", what.c_str(), d.max,
              d.rms, d.ref_rms, d.last_s);
}

// Both macros evaluate their argument once.
#define CHECK_SAME(d)              \
  do {                             \
    const Diff d_ = (d);           \
    CHECK(d_.ref_rms > 1e-3);      \
    CHECK(d_.max <= kMaxTol);      \
    CHECK(d_.rms <= kRmsTol);      \
  } while (0)

#define CHECK_BIT_EXACT(d)         \
  do {                             \
    const Diff d_ = (d);           \
    CHECK(d_.ref_rms > 1e-3);      \
    CHECK(d_.max == 0.0);          \
  } while (0)

// --- Generated modules ----------------------------------------------------------

mt::ModSample looped(const char* name, int period_len, int shape) {
  mt::ModSample s;
  s.name = name;
  for (int i = 0; i < 2048; ++i) {
    const int p = i % period_len;
    int v = 0;
    if (shape == 0) v = (p * 2 < period_len) ? 60 : -60;                 // square
    if (shape == 1) v = p * 120 / period_len - 60;                        // saw
    if (shape == 2) v = static_cast<int>(60 * std::sin(6.283185 * p / period_len));  // sine
    s.data.push_back(static_cast<std::int8_t>(v));
  }
  s.loop_start = 0;
  s.loop_length = 2048;
  s.volume = 40;
  return s;
}

// 8 channels, 2 orders, speed 3 (3.84 s per order, loops at 7.68 s). Each channel
// keeps a different effect running so that replayed state matters.
Bytes generated_mod() {
  mt::ModuleSpec spec;
  spec.title = "stem spike";
  spec.channels = 8;
  spec.samples = {looped("square", 64, 0), looped("saw", 48, 1), looped("sine", 32, 2)};
  spec.orders = {0, 1};
  spec.patterns.resize(2);
  const std::array<std::pair<char, int>, 8> fx = {
      {{'0', 0x47}, {'4', 0x46}, {'A', 0x01}, {'3', 0x02}, {'1', 0x01}, {'7', 0x45}, {'8', 0x20}, {0, 0}}};
  for (int p = 0; p < 2; ++p) {
    auto& pat = spec.patterns[static_cast<std::size_t>(p)];
    for (int ch = 0; ch < 8; ++ch) {
      for (int row = ch; row < 64; row += 16 + ch) {
        auto& c = pat.at(row, ch);
        c.note = 49 + (ch * 5 + row + p * 3) % 24;
        c.sample = 1 + (ch + p) % 3;
      }
      for (int row = ch + 1; row < 64; row += 2) {
        auto& c = pat.at(row, ch);
        if (c.note == 0) {
          c.effect = fx[static_cast<std::size_t>(ch)].first;
          c.param = fx[static_cast<std::size_t>(ch)].second;
        }
      }
    }
  }
  spec.patterns[0].at(0, 7).effect = 'F';
  spec.patterns[0].at(0, 7).param = 3;
  return mt::make_module(spec);
}

// 3 patterns x 4 channels of random notes and vibrato (4xy). Seed 18 leaves state
// behind that a later seek does not reset. mt19937 makes it the same everywhere.
Bytes history_mod() {
  std::mt19937 rng(18);
  mt::ModuleSpec spec;
  spec.title = "seek history";
  spec.samples = {looped("square", 64, 0), looped("saw", 48, 1), looped("sine", 32, 2)};
  spec.orders = {0, 1, 2, 0};
  spec.patterns.resize(3);
  for (auto& pat : spec.patterns) {
    for (int ch = 0; ch < 4; ++ch) {
      for (int row = 0; row < 64; ++row) {
        auto& c = pat.at(row, ch);
        if (rng() % 8 == 0) {
          c.note = 49 + static_cast<int>(rng() % 24);
          c.sample = 1 + static_cast<int>(rng() % 3);
        }
        if (rng() % 2 == 0) {
          c.effect = '4';
          c.param = static_cast<int>(rng() % 256);
        }
      }
    }
  }
  return mt::make_module(spec);
}

// --- A minimal IT writer (instrument mode), for NNA and random variation --------

struct ItOptions {
  int channels = 8;
  int nna = 0;          // 0 cut, 1 continue
  int rand_volume = 0;  // instrument random volume variation, 0..100
  int rand_pan = 0;     // instrument random panning variation, 0..64
  int sample_vib_type = -1;  // sample auto-vibrato waveform (3 = random)
  int s_command = 0;    // Sxx parameter on row 0 (0x33 random vibrato, 0x53 random panbrello)
  int effect = 0;       // effect letter on the other rows (8 = H vibrato, 25 = Y panbrello)
  int param = 0;
  bool two_orders = false;   // the second order plays the pattern again
};

void put8(Bytes& b, std::size_t at, int v) { b[at] = static_cast<std::byte>(v & 0xFF); }
void put16(Bytes& b, std::size_t at, int v) {
  put8(b, at, v);
  put8(b, at + 1, v >> 8);
}
void put32(Bytes& b, std::size_t at, std::size_t v) {
  put16(b, at, static_cast<int>(v & 0xFFFF));
  put16(b, at + 2, static_cast<int>(v >> 16));
}
void put_tag(Bytes& b, std::size_t at, std::string_view s) {
  for (std::size_t i = 0; i < s.size(); ++i) put8(b, at + i, s[i]);
}

Bytes generated_it(const ItOptions& o) {
  constexpr std::size_t kHeader = 0xC0, kIns = 554, kSmp = 80, kLen = 4096;
  Bytes pat(8, std::byte{0});
  for (int row = 0; row < 64; ++row) {
    for (int ch = 0; ch < o.channels; ++ch) {
      const bool note = row % (8 + ch) == 0;
      const bool sfx = row == 1 && o.s_command != 0;
      const bool fx = !sfx && o.effect != 0;
      if (!note && !sfx && !fx) continue;
      pat.push_back(static_cast<std::byte>((ch + 1) | 0x80));
      pat.push_back(static_cast<std::byte>((note ? 3 : 0) | (sfx || fx ? 8 : 0)));
      if (note) {
        pat.push_back(static_cast<std::byte>(48 + (ch * 7 + row) % 24));
        pat.push_back(std::byte{1});
      }
      if (sfx || fx) {
        pat.push_back(static_cast<std::byte>(sfx ? 19 : o.effect));
        pat.push_back(static_cast<std::byte>(sfx ? o.s_command : o.param));
      }
    }
    pat.push_back(std::byte{0});
  }
  put16(pat, 0, static_cast<int>(pat.size() - 8));
  put16(pat, 2, 64);

  const std::size_t orders = 2, tables = kHeader + orders + 3 * 4;
  const std::size_t ins_at = tables, smp_at = ins_at + kIns, pat_at = smp_at + kSmp;
  const std::size_t data_at = pat_at + pat.size();
  Bytes b(data_at + kLen, std::byte{0});
  put_tag(b, 0, "IMPM");
  put16(b, 0x20, orders);
  put16(b, 0x22, 1);
  put16(b, 0x24, 1);
  put16(b, 0x26, 1);
  put16(b, 0x28, 0x0214);
  put16(b, 0x2A, 0x0214);
  put16(b, 0x2C, 1 | 4 | 8);  // stereo, instruments, linear slides
  put8(b, 0x30, 128);
  put8(b, 0x31, 48);
  put8(b, 0x32, 3);    // speed
  put8(b, 0x33, 125);  // tempo
  put8(b, 0x34, 128);
  for (std::size_t c = 0; c < 64; ++c) {
    put8(b, 0x40 + c, 32);
    put8(b, 0x80 + c, 64);
  }
  put8(b, kHeader, 0);
  put8(b, kHeader + 1, o.two_orders ? 0 : 255);
  put32(b, kHeader + orders, ins_at);
  put32(b, kHeader + orders + 4, smp_at);
  put32(b, kHeader + orders + 8, pat_at);

  put_tag(b, ins_at, "IMPI");
  put8(b, ins_at + 0x11, o.nna);
  put16(b, ins_at + 0x14, 4);  // fade out
  put8(b, ins_at + 0x17, 60);
  put8(b, ins_at + 0x18, 128);
  put8(b, ins_at + 0x19, 32 | 0x80);
  put8(b, ins_at + 0x1A, o.rand_volume);
  put8(b, ins_at + 0x1B, o.rand_pan);
  for (int n = 0; n < 120; ++n) {
    put8(b, ins_at + 0x40 + static_cast<std::size_t>(n) * 2, n);
    put8(b, ins_at + 0x41 + static_cast<std::size_t>(n) * 2, 1);
  }

  put_tag(b, smp_at, "IMPS");
  put8(b, smp_at + 0x11, 64);
  put8(b, smp_at + 0x12, 1 | 16);  // present, looped
  put8(b, smp_at + 0x13, 32);
  put8(b, smp_at + 0x2E, 1);  // signed
  put32(b, smp_at + 0x30, kLen);
  put32(b, smp_at + 0x38, kLen);
  put32(b, smp_at + 0x3C, 22050);
  put32(b, smp_at + 0x48, data_at);
  if (o.sample_vib_type >= 0) {
    put8(b, smp_at + 0x4C, 40);  // speed
    put8(b, smp_at + 0x4D, 32);  // depth
    put8(b, smp_at + 0x4E, 255);  // sweep rate
    put8(b, smp_at + 0x4F, o.sample_vib_type);
  }
  std::copy(pat.begin(), pat.end(), b.begin() + static_cast<std::ptrdiff_t>(pat_at));
  for (std::size_t i = 0; i < kLen; ++i) put8(b, data_at + i, static_cast<int>(i % 64) * 3 - 96);
  return b;
}

// --- A minimal S3M writer, for global effects on muted channels ------------------

// 4 channels, 2 orders (patterns 0 and 1), speed 6, tempo 125. Every channel
// plays notes; channel 3 also carries `command` (1 = A, 2 = B, ...) on row 9 of
// pattern 0, if command is not 0.
Bytes generated_s3m(int command, int param) {
  constexpr std::size_t kLen = 4096, kPatterns = 2;
  const auto align = [](std::size_t n) { return (n + 15) / 16 * 16; };
  std::vector<Bytes> pats;
  for (std::size_t p = 0; p < kPatterns; ++p) {
    Bytes pat(2, std::byte{0});
    for (int row = 0; row < 64; ++row) {
      for (int ch = 0; ch < 4; ++ch) {
        const bool note = row % (4 + ch) == 0;
        const bool fx = p == 0 && row == 9 && ch == 3 && command != 0;
        if (!note && !fx) continue;
        pat.push_back(static_cast<std::byte>(ch | (note ? 0x20 : 0) | (fx ? 0x80 : 0)));
        if (note) {
          const int n = (ch * 5 + row + static_cast<int>(p) * 3) % 24;
          pat.push_back(static_cast<std::byte>((4 + n / 12) * 16 + n % 12));
          pat.push_back(std::byte{1});
        }
        if (fx) {
          pat.push_back(static_cast<std::byte>(command));
          pat.push_back(static_cast<std::byte>(param));
        }
      }
      pat.push_back(std::byte{0});
    }
    put16(pat, 0, static_cast<int>(pat.size()));
    pats.push_back(std::move(pat));
  }

  const std::size_t orders = 2, ins_at = align(0x60 + orders + 2 + kPatterns * 2);
  std::vector<std::size_t> pat_at;
  std::size_t end = ins_at + 0x50;
  for (const auto& pat : pats) {
    pat_at.push_back(end);
    end = align(end + pat.size());
  }
  const std::size_t data_at = end;
  Bytes b(data_at + kLen, std::byte{0});
  put_tag(b, 0, "stem spike");
  put8(b, 0x1C, 0x1A);
  put8(b, 0x1D, 16);
  put16(b, 0x20, orders);
  put16(b, 0x22, 1);
  put16(b, 0x24, kPatterns);
  put16(b, 0x28, 0x1320);  // Scream Tracker 3.20
  put16(b, 0x2A, 2);       // unsigned samples
  put_tag(b, 0x2C, "SCRM");
  put8(b, 0x30, 64);    // global volume
  put8(b, 0x31, 6);     // speed
  put8(b, 0x32, 125);   // tempo
  put8(b, 0x33, 0xB0);  // stereo
  for (std::size_t c = 0; c < 32; ++c) put8(b, 0x40 + c, c < 4 ? static_cast<int>(c % 2 ? 8 + c / 2 : c / 2) : 255);
  put8(b, 0x60, 0);
  put8(b, 0x61, 1);
  put16(b, 0x60 + orders, static_cast<int>(ins_at / 16));
  for (std::size_t p = 0; p < kPatterns; ++p) {
    put16(b, 0x60 + orders + 2 + p * 2, static_cast<int>(pat_at[p] / 16));
    std::copy(pats[p].begin(), pats[p].end(), b.begin() + static_cast<std::ptrdiff_t>(pat_at[p]));
  }
  put8(b, ins_at, 1);  // PCM sample
  put8(b, ins_at + 0x0D, static_cast<int>(data_at / 16 >> 16));
  put16(b, ins_at + 0x0E, static_cast<int>(data_at / 16 & 0xFFFF));
  put32(b, ins_at + 0x10, kLen);
  put32(b, ins_at + 0x18, kLen);  // loop end
  put8(b, ins_at + 0x1C, 48);     // volume
  put8(b, ins_at + 0x1F, 1);      // looped
  put32(b, ins_at + 0x20, 8363);
  put_tag(b, ins_at + 0x4C, "SCRS");
  for (std::size_t i = 0; i < kLen; ++i) put8(b, data_at + i, 128 + static_cast<int>(i % 64) * 3 - 96);
  return b;
}

// --- Identity ---------------------------------------------------------------------

void identity(const Bytes& bytes, const std::string& name, double loop_seek_s) {
  Instance a(bytes), b(bytes);
  const Diff d = diff(a.read(secs(60)), b.read(secs(60)));
  print(name + " identity 60 s", d);
  CHECK_BIT_EXACT(d);

  const double ra = a.mod->set_position_seconds(3.0), rb = b.mod->set_position_seconds(3.0);
  CHECK_EQ(ra, rb);
  const Diff s = diff(a.read(secs(10)), b.read(secs(10)));
  print(name + " identity after seek", s);
  CHECK_BIT_EXACT(s);

  // Across the loop point: position keeps counting past the duration.
  a.mod->set_position_seconds(loop_seek_s);
  b.mod->set_position_seconds(loop_seek_s);
  const std::size_t n = secs(a.mod->get_duration_seconds() - loop_seek_s + 10);
  const Diff l = diff(a.read(n), b.read(n));
  CHECK(a.mod->get_position_seconds() > a.mod->get_duration_seconds());
  print(name + " identity across loop", l);
  CHECK(l.max == 0.0);
}

// --- Partition --------------------------------------------------------------------

void partition(const Bytes& bytes, const std::string& name, double render_s, double loop_seek_s,
               bool audible_after_loop) {
  for (const int groups : {2, 3, 7}) {
    const std::string tag = name + " partition " + std::to_string(groups);
    Instance ref(bytes);
    auto stems = make_stems(bytes, groups);
    const Diff d = diff(ref.read(secs(render_s)), read_sum(stems, secs(render_s)));
    print(tag, d);
    CHECK_SAME(d);

    for (const double to : {3.0, 1.0}) {  // forward-ish and backward seeks
      ref.mod->set_position_seconds(to);
      for (auto& s : stems) s.mod->set_position_seconds(to);
      const Diff k = diff(ref.read(secs(8)), read_sum(stems, secs(8)));
      print(tag + " after seek " + std::to_string(static_cast<int>(to)) + " s", k);
      CHECK_SAME(k);
    }

    ref.mod->set_position_seconds(loop_seek_s);
    for (auto& s : stems) s.mod->set_position_seconds(loop_seek_s);
    const std::size_t n = secs(ref.mod->get_duration_seconds() - loop_seek_s + 10);
    const Audio r = ref.read(n);
    const Diff l = diff(r, read_sum(stems, n));
    print(tag + " across loop", l);
    CHECK(l.max <= kMaxTol);
    CHECK(l.rms <= kRmsTol);
    if (audible_after_loop) CHECK(diff(r, Audio(secs(5) * 2, 0.0f), n - secs(5)).ref_rms > 1e-3);
  }
}

// --- Adding a stem mid-song -----------------------------------------------------

// Strategy (a) as #27 describes it: only the new stem seeks, to master_pos + lead;
// it is installed when the master reaches the position the seek actually landed on.
// Returns the difference from a stem that had played from the start.
Diff strategy_a(const Bytes& bytes, const std::string& name, double at_s, double window_s) {
  const int nch = Instance(bytes).channels();
  const std::size_t at = secs(at_s) / kBlock * kBlock;
  Instance continuous(bytes, 0, nch / 2);
  const Audio ref = continuous.read(at + secs(window_s + 2));

  Instance master(bytes);
  master.read(at);
  const double master_pos = master.mod->get_position_seconds();
  const double target = master_pos + 2.0 * kBlock / kRate;
  Instance stem(bytes, 0, nch / 2);
  const double returned = stem.mod->set_position_seconds(target);
  const double landed = stem.mod->get_position_seconds();
  CHECK(landed >= target - 1e-3);  // the seek rounds up to a row, it does not land early
  const Diff d = diff(ref, stem.read(secs(window_s)), static_cast<std::size_t>(std::llround(landed * kRate)));
  std::printf("measure: %s (a) master %.3f s, asked %.3f s, seek returned %.3f s, landed %.3f s\n", name.c_str(),
              master_pos, target, returned, landed);
  print(name + " (a) new stem vs played-from-start", d);
  return d;
}

// Strategy (b): every instance seeks to the same position at once.
void strategy_b(const Bytes& bytes, const std::string& name, double at_s) {
  const std::size_t at = secs(at_s) / kBlock * kBlock;
  Instance ref(bytes), continuous(bytes);
  auto stems = make_stems(bytes, 3);
  ref.read(at);
  continuous.read(at);
  read_sum(stems, at);
  const double pos = ref.mod->get_position_seconds();
  ref.mod->set_position_seconds(pos);
  for (auto& s : stems) s.mod->set_position_seconds(pos);
  const Audio r = ref.read(secs(20));
  const Diff same = diff(r, read_sum(stems, secs(20)));
  print(name + " (b) sum vs co-seeked single", same);
  CHECK_SAME(same);
  // What the listener gets: the master itself jumps away from continuous playback.
  const Diff jump = diff(continuous.read(secs(20)), r);
  print(name + " (b) co-seeked vs continuous", jump);
  CHECK(jump.max > 0.1);
  CHECK(jump.last_s > 5.0);
}

// Strategy (c): build the stem and replay the master's history into it (same seek
// target, same number of frames), discarding the audio. Block size may differ.
// With seek_to >= 0 the history has a seek after seek_at_s of playback.
void strategy_c(const Bytes& bytes, const std::string& name, double at_s, double seek_at_s = 0, double seek_to = -1) {
  const int nch = Instance(bytes).channels();
  Instance continuous(bytes, 0, nch / 2), stem(bytes, 0, nch / 2);
  const auto history = [&](Instance& i, std::size_t block) {
    if (seek_to >= 0) {
      i.read(secs(seek_at_s), block);
      i.mod->set_position_seconds(seek_to);
    }
    i.read(secs(at_s), block);
  };
  history(continuous, kBlock);
  history(stem, 16384);
  const Diff d = diff(continuous.read(secs(8)), stem.read(secs(8)));
  print(name + (seek_to >= 0 ? " (c) replay with a mid-playback seek" : " (c) replay from start"), d);
  CHECK_BIT_EXACT(d);
}

// Repeat-count changes belong to the history too: they move the song end.
void repeat_history(const Bytes& bytes) {
  Instance continuous(bytes), with(bytes), without(bytes);
  const auto play = [](Instance& i, std::size_t block, bool change) {
    i.read(secs(5.0), block);
    if (change) i.mod->set_repeat_count(0);
    return i.read_to_end(secs(6.0), block);
  };
  const Audio ref = play(continuous, kBlock, true);
  const Audio w = play(with, 16384, true);
  const Audio wo = play(without, 16384, false);
  std::printf("measure: MOD frames left after repeat count 0 at 5 s: %zu, replayed %zu, without it %zu\n",
              ref.size() / 2, w.size() / 2, wo.size() / 2);
  CHECK(ref.size() < secs(6.0) * 2);
  CHECK(w == ref);
  CHECK_EQ(wo.size(), secs(6.0) * 2);
}

// A seek does not forget what came before it: replaying only the last seek is
// not exact, replaying the whole history is.
void seek_keeps_history() {
  const Bytes bytes = history_mod();
  Instance used(bytes), last_only(bytes), replayed(bytes);
  used.mod->set_position_order_row(2, 52);
  used.read(secs(2));
  replayed.mod->set_position_order_row(2, 52);
  replayed.read(secs(2), 16384);
  for (Instance* i : {&used, &last_only, &replayed}) i->mod->set_position_order_row(0, 1);
  const Audio ref = used.read(secs(3));
  const Diff last = diff(ref, last_only.read(secs(3)));
  const Diff full = diff(ref, replayed.read(secs(3)));
  print("history MOD replay of the last seek only", last);
  print("history MOD replay of the full history", full);
  CHECK(last.max > 0.01);
  CHECK_BIT_EXACT(full);
}

// The history includes mute changes: a replay that skips them differs.
void mute_history(const Bytes& bytes, const std::string& name, double before_s) {
  const auto play = [&](Instance& i, std::size_t block, bool mutes) {
    i.read(secs(before_s), block);
    if (mutes) i.mute_all(true);
    i.read(secs(1.0), block);
    if (mutes) i.mute_all(false);
    i.read(secs(0.5), block);
  };
  Instance continuous(bytes), with(bytes), without(bytes);
  play(continuous, kBlock, true);
  play(with, 16384, true);
  play(without, 16384, false);
  const Audio ref = continuous.read(secs(12));
  const Diff w = diff(ref, with.read(secs(12)));
  const Diff wo = diff(ref, without.read(secs(12)));
  print(name + " replay with the mute history", w);
  print(name + " replay without the mute history", wo);
  CHECK_BIT_EXACT(w);
  CHECK(wo.max > 0.01);
}

// Install a stem of the lower half of the channels mid-song. "flip": the running
// master mutes the range in the buffer the stem is first mixed. "swap": a
// replayed master that had the range muted from the start replaces it.
struct Install {
  Diff flip, swap;
};

Install install_stem(const Bytes& bytes, const std::string& name, double at_s) {
  const int nch = Instance(bytes).channels();
  const std::size_t at = secs(at_s) / kBlock * kBlock;
  Instance ref(bytes), master(bytes), replacement(bytes, nch / 2, nch - 1), stem(bytes, 0, nch / 2 - 1);
  ref.read(at);
  master.read(at);
  replacement.read(at, 16384);
  stem.read(at, 16384);
  for (int c = 0; c < nch / 2; ++c) master.inter->set_channel_mute_status(c, true);
  const Audio r = ref.read(secs(3)), s = stem.read(secs(3));
  Audio flip = master.read(secs(3)), swap = replacement.read(secs(3));
  for (std::size_t i = 0; i < s.size(); ++i) {
    flip[i] += s[i];
    swap[i] += s[i];
  }
  const Install d{diff(r, flip), diff(r, swap)};
  print(name + " install by mute flip", d.flip);
  print(name + " install by master swap", d.swap);
  CHECK_SAME(d.swap);
  return d;
}

// Reading in other block sizes (the player reads 128-frame sub-blocks).
void block_sizes(const Bytes& bytes, const std::string& name) {
  for (const std::size_t block : {std::size_t{128}, std::size_t{500}, std::size_t{16384}}) {
    Instance a(bytes), b(bytes);
    const Diff d = diff(a.read(secs(20)), b.read(secs(20), block));
    print(name + " " + std::to_string(block) + " vs 1024 frame reads", d);
    CHECK(d.ref_rms > 1e-3);
    CHECK(d.max <= kBlockTol);
  }
}

// How much does a seek reset? An instance that has played with its channels muted
// (and so has stale state) and a fresh one do the same seek: to a time
// (seek_seconds) or, with order >= 0, to an order and row (seek_order, loop).
Diff seek_history(const Bytes& bytes, const std::string& name, double played_s, double seek_to, int order = -1,
                  int row = 0) {
  Instance used(bytes), fresh(bytes);
  used.read(secs(played_s / 2));
  used.mute_all(true);
  used.read(secs(played_s / 2));
  used.mute_all(false);
  for (Instance* i : {&used, &fresh}) {
    if (order >= 0) {
      i->mod->set_position_order_row(order, row);
    } else {
      i->mod->set_position_seconds(seek_to);
    }
  }
  const Diff d = diff(used.read(secs(20)), fresh.read(secs(20)));
  print(name + (order >= 0 ? " order/row seek after " : " seek after ") + std::to_string(static_cast<int>(played_s)) +
            " s vs fresh seek",
        d);
  return d;
}

// --- Muted channels --------------------------------------------------------------

// Mute everything for a while, unmute, compare with an instance never muted.
// With volume0 the channels are silenced with set_channel_volume(0) instead.
Diff mute_round_trip(const Bytes& bytes, const std::string& name, double before_s, bool volume0) {
  Instance ref(bytes), x(bytes);
  const auto silence = [&](bool on) {
    if (!volume0) {
      x.mute_all(on);
      return;
    }
    for (int c = 0; c < x.channels(); ++c) x.inter->set_channel_volume(c, on ? 0.0 : 1.0);
  };
  ref.read(secs(before_s));
  x.read(secs(before_s));
  silence(true);
  ref.read(secs(1.0));
  const Audio quiet = x.read(secs(1.0));
  float peak = 0;
  for (std::size_t i = secs(0.1) * 2; i < quiet.size(); ++i) peak = std::max(peak, std::fabs(quiet[i]));
  CHECK(peak < 1e-3f);
  silence(false);
  ref.read(secs(0.05));  // skip the volume ramp
  x.read(secs(0.05));
  const Diff d = diff(ref.read(secs(12)), x.read(secs(12)));
  print(name + (volume0 ? " volume 0 and back" : " mute and unmute"), d);
  return d;
}

// set_channel_volume(0) would be an alternative to the mute, but the IT Mxx
// (channel volume) command overwrites it.
void volume_zero_is_overridden() {
  ItOptions o;
  o.effect = 13;  // Mxx
  o.param = 0x40;
  Instance x(generated_it(o));
  x.read(secs(1));
  for (int c = 0; c < x.channels(); ++c) x.inter->set_channel_volume(c, 0.0);
  float peak = 0;
  for (const float v : x.read(secs(2))) peak = std::max(peak, std::fabs(v));
  std::printf("measure: IT peak with channel volume 0 while the pattern sends M40 %.3g\n",
              static_cast<double>(peak));
  CHECK(peak > 1e-2f);
}

// A channel muted mid-song is not silent for good: a later note with another
// sample is heard for a moment. Channel volume 0 does not leak, and neither does
// an instance that had the channel muted from the start.
void mute_leak() {
  const auto module = [](int second_sample) {
    mt::ModuleSpec spec;
    spec.title = "mute leak";
    spec.samples = {looped("square", 64, 0), looped("saw", 48, 1)};
    spec.orders = {0};
    spec.patterns.resize(1);
    spec.patterns[0].at(0, 0) = {.note = 49, .sample = 1};
    spec.patterns[0].at(32, 0) = {.note = 49, .sample = second_sample};
    return mt::make_module(spec);
  };
  enum class How { mute, volume, both };
  const auto peak_after = [](Instance& x, How how) {
    x.read(secs(1.0));
    if (how != How::volume) x.mute_all(true);
    if (how != How::mute) x.own_by_volume(1, 0);  // empty range: all to 0
    x.read(secs(0.1));
    return peak_of(x.read(secs(12)));
  };
  Instance same(module(1)), other(module(2)), volume(module(2)), both(module(2)), from_start(module(2), 1, 3);
  const float p_same = peak_after(same, How::mute), p_other = peak_after(other, How::mute),
              p_volume = peak_after(volume, How::volume), p_both = peak_after(both, How::both),
              p_start = peak_after(from_start, How::mute);
  std::printf("measure: MOD peak after a mid-song mute: same sample %.3g, other sample %.3g, volume 0 %.3g, "
              "mute and volume 0 %.3g, muted from the start %.3g\n",
              static_cast<double>(p_same), static_cast<double>(p_other), static_cast<double>(p_volume),
              static_cast<double>(p_both), static_cast<double>(p_start));
  CHECK(p_same < 1e-3f);
  CHECK(p_other > 0.05f);
  CHECK(p_volume < 1e-3f);
  CHECK(p_both > 0.05f);
  CHECK(p_start < 1e-3f);

  Instance muted(generated_mod()), zeroed(generated_mod());
  const float m = peak_after(muted, How::mute), z = peak_after(zeroed, How::volume);
  std::printf("measure: 8-channel MOD peak after muting all mid-song %.3g, with volume 0 %.3g\n",
              static_cast<double>(m), static_cast<double>(z));
  CHECK(m > 0.02f);
  CHECK(z < 1e-3f);
}

// A seek puts every channel volume back to full, in every format.
void seek_resets_volume(const Bytes& bytes) {
  Instance x(bytes);
  x.read(secs(1));
  x.own_by_volume(1, 0);
  x.mod->set_position_seconds(1.0);
  CHECK_EQ(x.inter->get_channel_volume(0), 1.0);
  CHECK(peak_of(x.read(secs(2))) > 1e-2f);
}

// --- S3M: global effects on a muted channel ------------------------------------

// Splits the 4 channels into {0,1} and {2,3}, by mute or by channel volume.
std::vector<Instance> s3m_stems(const Bytes& bytes, bool by_volume) {
  if (!by_volume) return make_stems(bytes, 2);
  std::vector<Instance> v;
  v.emplace_back(bytes);
  v.emplace_back(bytes);
  v[0].own_by_volume(0, 1);
  v[1].own_by_volume(2, 3);
  return v;
}

void s3m_global_effects() {
  {
    const Bytes control = generated_s3m(0, 0);
    Instance ref(control);
    auto stems = s3m_stems(control, false);
    const Diff d = diff(ref.read(secs(10)), read_sum(stems, secs(10)));
    print("S3M without global effects, mute", d);
    CHECK_SAME(d);
  }
  const std::map<std::string, std::pair<int, int>> effects = {
      {"Axx speed", {1, 3}},     {"Bxx jump", {2, 1}},       {"Cxx break", {3, 0x10}},
      {"Txx tempo", {20, 0x90}}, {"Vxx volume", {22, 0x20}},
  };
  for (const auto& [name, fx] : effects) {
    const Bytes bytes = generated_s3m(fx.first, fx.second);

    // By mute: the instance that mutes channel 3 never sees the effect.
    Instance ref(bytes);
    auto muted = s3m_stems(bytes, false);
    const Diff bad = diff(ref.read(secs(10)), read_sum(muted, secs(10)));
    print("S3M " + name + " on a muted channel", bad);
    CHECK(bad.max > 0.05);

    // By channel volume, over 40 s and so across the loop point.
    Instance ref2(bytes);
    auto stems = s3m_stems(bytes, true);
    const Diff good = diff(ref2.read(secs(40)), read_sum(stems, secs(40)));
    CHECK(ref2.mod->get_position_seconds() > ref2.mod->get_duration_seconds());
    print("S3M " + name + " volume 0, 40 s", good);
    CHECK_SAME(good);

    // A position change resets the volumes: reapply them.
    ref2.mod->set_position_order_row(1, 5);
    for (auto& i : stems) i.mod->set_position_order_row(1, 5);
    stems[0].own_by_volume(0, 1);
    stems[1].own_by_volume(2, 3);
    const Diff again = diff(ref2.read(secs(5)), read_sum(stems, secs(5)));
    print("S3M " + name + " volume 0 reapplied after a seek", again);
    CHECK_SAME(again);
    ref2.mod->set_position_seconds(3.0);
    for (auto& i : stems) i.mod->set_position_seconds(3.0);
    const Diff lost = diff(ref2.read(secs(5)), read_sum(stems, secs(5)));
    print("S3M " + name + " volume 0 not reapplied after a seek", lost);
    CHECK(lost.max > 0.05);
  }
  // S3M also has Mxx (channel volume), which overrides volume 0.
  const Bytes mxx = generated_s3m(13, 0x20);
  Instance ref(mxx);
  auto stems = s3m_stems(mxx, true);
  const Diff d = diff(ref.read(secs(10)), read_sum(stems, secs(10)));
  print("S3M Mxx with volume 0", d);
  CHECK(d.max > 0.05);
}

// --- Randomness -------------------------------------------------------------------

Diff two_instances(const Bytes& bytes, const std::string& name) {
  Instance a(bytes), b(bytes);
  const Diff d = diff(a.read(secs(10)), b.read(secs(10)));
  print(name, d);
  return d;
}

void random_state() {
  Instance probe(generated_mod());
  for (const auto& ctl : probe.mod->get_ctls()) {
    CHECK(ctl.find("seed") == std::string::npos);
    CHECK(ctl.find("rand") == std::string::npos);
  }

  ItOptions plain;
  CHECK_BIT_EXACT(two_instances(generated_it(plain), "IT without random features"));

  // Each of these differs between two instances of the same bytes.
  std::map<std::string, ItOptions> random;
  random["IT random volume variation"].rand_volume = 100;
  random["IT random panning variation"].rand_pan = 64;
  random["IT random vibrato (S33 + Hxx)"] = {.s_command = 0x33, .effect = 8, .param = 0x8F};
  random["IT random panbrello (S53 + Yxx)"] = {.s_command = 0x53, .effect = 25, .param = 0x8F};
  random["IT sample auto-vibrato, random waveform"].sample_vib_type = 3;
  for (const auto& [name, opts] : random) {
    const Diff d = two_instances(generated_it(opts), name);
    CHECK(d.ref_rms > 1e-3);
    CHECK(d.max > 1e-3);
  }
  // ProTracker has no random waveform: E43 in a MOD is deterministic.
  mt::ModuleSpec spec;
  spec.title = "e43";
  spec.samples = {looped("square", 64, 0)};
  spec.orders = {0};
  spec.patterns.resize(1);
  spec.patterns[0].at(0, 0) = {.note = 49, .sample = 1, .effect = 'E', .param = 0x43};
  for (int row = 1; row < 64; ++row) spec.patterns[0].at(row, 0) = {.effect = '4', .param = 0x8F};
  CHECK_BIT_EXACT(two_instances(mt::make_module(spec), "MOD E43 vibrato waveform 3"));
}

// --- NNA background voices ----------------------------------------------------------

void nna() {
  ItOptions o;
  o.nna = 1;  // continue: old notes keep playing on background voices
  const Bytes bytes = generated_it(o);
  Instance probe(bytes);
  probe.read(secs(3));
  CHECK(probe.mod->get_current_playing_channels() > probe.channels());

  for (const int groups : {2, 7}) {
    Instance ref(bytes);
    auto stems = make_stems(bytes, groups);
    const Diff d = diff(ref.read(secs(10)), read_sum(stems, secs(10)));
    print("IT NNA partition " + std::to_string(groups), d);
    CHECK_SAME(d);
  }
  // Muting a channel while its background voices sound silences them too.
  Instance x(bytes);
  x.read(secs(3));
  x.mute_all(true);
  x.read(secs(0.1));
  float peak = 0;
  for (const float v : x.read(secs(2))) peak = std::max(peak, std::fabs(v));
  std::printf("measure: IT NNA peak after muting mid-song %.3g\n", static_cast<double>(peak));
  CHECK(peak < 1e-3f);

  // Channel volume 0 does not silence them.
  Instance quiet(bytes);
  quiet.read(secs(3));
  quiet.own_by_volume(1, 0);
  quiet.read(secs(0.1));
  const float still = peak_of(quiet.read(secs(2)));
  std::printf("measure: IT NNA peak with volume 0 mid-song %.3g\n", static_cast<double>(still));
  CHECK(still > 1e-2f);

  // Muting only some channels mid-song silences exactly their background voices:
  // the rest matches an instance that had those channels muted from the start.
  const int nch = probe.channels();
  Instance part(bytes), rest(bytes, nch / 2, nch - 1);
  part.read(secs(3));
  rest.read(secs(3));
  for (int c = 0; c < nch / 2; ++c) part.inter->set_channel_mute_status(c, true);
  part.read(secs(0.1));
  rest.read(secs(0.1));
  const Diff sub = diff(rest.read(secs(5)), part.read(secs(5)));
  print("IT NNA half muted mid-song vs from start", sub);
  CHECK_SAME(sub);

  // Order/row seeks with NNA: background voices are not cut at once, so a used and
  // a fresh instance differ for a moment. A time seek is exact.
  o.two_orders = true;
  const Bytes two = generated_it(o);
  for (const int row : {0, 17}) {
    const Diff d = seek_history(two, "IT NNA row " + std::to_string(row), 5.0, 0.0, 1, row);
    CHECK(d.max > 0.01);
    CHECK(d.last_s < 0.1);
  }
  CHECK_BIT_EXACT(seek_history(two, "IT NNA", 5.0, 2.0));

  // With the same history the groups still sum to one instance across that seek.
  Instance ref(two);
  auto stems = make_stems(two, 3);
  ref.read(secs(5));
  read_sum(stems, secs(5));
  ref.mod->set_position_order_row(1, 0);
  for (auto& s : stems) s.mod->set_position_order_row(1, 0);
  const Diff co = diff(ref.read(secs(5)), read_sum(stems, secs(5)));
  print("IT NNA partition 3 after an order/row seek", co);
  CHECK_SAME(co);
}

// --- Runs ---------------------------------------------------------------------------

void run_generated() {
  const Bytes mod = generated_mod();
  identity(mod, "MOD", 2.0);
  partition(mod, "MOD", 20, 2.0, true);

  const Diff a = strategy_a(mod, "MOD", 5.0, 6);
  CHECK(a.max > 0.01);  // (a) is not exact: running effects and sample positions are approximated
  strategy_b(mod, "MOD", 5.0);
  strategy_c(mod, "MOD", 20.0);
  strategy_c(mod, "MOD", 9.0, 5.0, 3.0);
  repeat_history(mod);
  CHECK_BIT_EXACT(seek_history(mod, "MOD", 11.0, 3.0));
  CHECK_BIT_EXACT(seek_history(mod, "MOD", 11.0, 0.0, 1, 17));
  seek_keeps_history();
  mute_history(mod, "MOD", 5.0);
  const Install in = install_stem(mod, "MOD", 5.0);
  CHECK(in.flip.max > 0.01);  // the flip is not exact
  CHECK(in.flip.last_s > 1.0);  // and leaves a blip at a later note
  block_sizes(mod, "MOD");

  // A muted channel does not keep its playback state; volume 0 does.
  const Diff muted = mute_round_trip(mod, "MOD", 5.0, false);
  CHECK(muted.max > 0.01);
  const Diff vol = mute_round_trip(mod, "MOD", 5.0, true);
  CHECK_BIT_EXACT(vol);
  volume_zero_is_overridden();
  mute_leak();
  seek_resets_volume(mod);
  s3m_global_effects();

  random_state();
  nna();
}

void run_song() {
  std::ifstream f(require_test_song(), std::ios::binary);
  const std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  Bytes song(raw.size());
  std::transform(raw.begin(), raw.end(), song.begin(), [](char c) { return static_cast<std::byte>(c); });
  const double dur = Instance(song).mod->get_duration_seconds();

  identity(song, "song", dur - 20);
  // This song ends in silence, so "across loop" is only audible before the end.
  partition(song, "song", 60, dur - 20, false);
  for (const double at : {5.0, 15.0, 40.0, 90.0}) {
    const std::string name = "song @" + std::to_string(static_cast<int>(at));
    const Diff a = strategy_a(song, name, at, 20);
    CHECK(a.max > 0.05);
    CHECK(a.last_s > 1.0);
    strategy_b(song, name, at);
    strategy_c(song, name, at);
  }
  strategy_c(song, "song", 20.0, 30.0, 60.0);
  CHECK_BIT_EXACT(seek_history(song, "song", 30.0, 60.0));
  CHECK_BIT_EXACT(seek_history(song, "song", 100.0, 15.0));
  CHECK_BIT_EXACT(seek_history(song, "song", 30.0, 0.0, 5, 0));
  CHECK(mute_round_trip(song, "song", 15.0, false).max > 0.1);
  CHECK_BIT_EXACT(mute_round_trip(song, "song", 15.0, true));
  mute_history(song, "song", 15.0);
  for (const double at : {5.0, 15.0}) {
    const Install in = install_stem(song, "song @" + std::to_string(static_cast<int>(at)), at);
    CHECK(in.flip.max > 0.05);
  }
  // The mid-song mute leak, on the song.
  Instance muted(song), zeroed(song);
  muted.read(secs(15));
  zeroed.read(secs(15));
  muted.mute_all(true);
  zeroed.own_by_volume(1, 0);
  muted.read(secs(0.1));
  zeroed.read(secs(0.1));
  const float m = peak_of(muted.read(secs(60))), z = peak_of(zeroed.read(secs(60)));
  std::printf("measure: song peak after muting all at 15 s %.3g, with volume 0 %.3g\n", static_cast<double>(m),
              static_cast<double>(z));
  CHECK(m > 0.02f);
  CHECK(z < 1e-3f);
  seek_resets_volume(song);
  block_sizes(song, "song");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == "--song") {
    run_song();
  } else {
    run_generated();
  }
  return check::report();
}
