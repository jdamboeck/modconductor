// Stem spike benchmark (issue #71): CPU time per 1024-frame block at 48 kHz and
// memory per libopenmpt instance. Not a test; build with
// -DMODCONDUCTOR_BUILD_BENCH=ON and run stem_bench by hand (Release build).
// Uses MODCONDUCTOR_TEST_SONG when set, else a generated 8-channel MOD.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include <libopenmpt/libopenmpt.hpp>
#include <libopenmpt/libopenmpt_ext.hpp>

#include "support/make_module.hpp"

namespace {

constexpr int kRate = 48000;
constexpr std::size_t kBlock = 1024;
constexpr int kBlocks = 7500;  // 160 s of audio

using Clock = std::chrono::steady_clock;
using Bytes = std::vector<std::byte>;

double us_since(Clock::time_point t) {
  return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
}

Bytes load() {
  if (const char* env = std::getenv("MODCONDUCTOR_TEST_SONG"); env && *env) {
    std::ifstream f(env, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!raw.empty()) {
      Bytes b(raw.size());
      std::transform(raw.begin(), raw.end(), b.begin(), [](char c) { return static_cast<std::byte>(c); });
      std::puts("module: MODCONDUCTOR_TEST_SONG");
      return b;
    }
  }
  namespace mt = modconductor::test;
  mt::ModuleSpec spec;
  spec.title = "stem bench";
  spec.channels = 8;
  mt::ModSample s;
  for (int i = 0; i < 4096; ++i) s.data.push_back(static_cast<std::int8_t>(i % 64 * 3 - 96));
  s.loop_length = 4096;
  s.volume = 24;
  spec.samples = {s};
  spec.orders = {0};
  spec.patterns.resize(1);
  for (int ch = 0; ch < 8; ++ch) {
    for (int row = ch; row < 64; row += 8) spec.patterns[0].at(row, ch) = {.note = 49 + ch * 3, .sample = 1};
  }
  std::puts("module: generated 8-channel MOD");
  return mt::make_module(spec);
}

std::unique_ptr<openmpt::module_ext> make(const Bytes& bytes, int from, int to) {
  auto m = std::make_unique<openmpt::module_ext>(static_cast<const void*>(bytes.data()), bytes.size());
  m->ctl_set_boolean("seek.sync_samples", true);
  m->set_repeat_count(-1);
  auto* i = static_cast<openmpt::ext::interactive*>(m->get_interface(openmpt::ext::interactive_id));
  for (int c = 0; c < m->get_num_channels(); ++c) i->set_channel_mute_status(c, c < from || c > to);
  return m;
}

// Master plus `stems` instances. Channels are split into stems + 1 groups; the
// master keeps the first one. The time covers all reads and the sum.
void run(const Bytes& bytes, int nch, int stems) {
  std::vector<std::unique_ptr<openmpt::module_ext>> v;
  for (int g = 0; g <= stems; ++g) v.push_back(make(bytes, g * nch / (stems + 1), (g + 1) * nch / (stems + 1) - 1));
  std::vector<float> out(kBlock * 2), tmp(kBlock * 2);
  std::vector<double> t;
  t.reserve(kBlocks);
  float sink = 0;
  for (int b = 0; b < kBlocks; ++b) {
    const auto start = Clock::now();
    v[0]->read_interleaved_stereo(kRate, kBlock, out.data());
    for (std::size_t k = 1; k < v.size(); ++k) {
      v[k]->read_interleaved_stereo(kRate, kBlock, tmp.data());
      for (std::size_t i = 0; i < out.size(); ++i) out[i] += tmp[i];
    }
    t.push_back(us_since(start));
    sink += out[0];
  }
  std::sort(t.begin(), t.end());
  std::printf("| %d | %.0f | %.0f | %.0f |%s\n", stems, t[t.size() / 2], t[t.size() * 99 / 100], t.back(),
              std::isfinite(sink) ? "" : " (non-finite output)");
}

// One instance alone: all channels playing, or all muted.
void run_single(const Bytes& bytes, const char* label, int from, int to) {
  auto m = make(bytes, from, to);
  std::vector<float> out(kBlock * 2);
  std::vector<double> t;
  t.reserve(kBlocks);
  for (int b = 0; b < kBlocks; ++b) {
    const auto start = Clock::now();
    m->read_interleaved_stereo(kRate, kBlock, out.data());
    t.push_back(us_since(start));
  }
  std::sort(t.begin(), t.end());
  std::printf("| %s | %.0f | %.0f | %.0f |\n", label, t[t.size() / 2], t[t.size() * 99 / 100], t.back());
}

std::size_t heap_bytes() {
#if defined(__GLIBC__)
  const auto mi = mallinfo2();
  return mi.uordblks + mi.hblkhd;
#else
  return 0;
#endif
}

}  // namespace

int main() {
  const Bytes bytes = load();
  int nch = 0;
  double load_us = 0, seek_us = 0;
  {
    const auto start = Clock::now();
    auto m = make(bytes, 0, 1 << 20);
    load_us = us_since(start);
    nch = m->get_num_channels();
    const auto seek = Clock::now();
    m->set_position_seconds(m->get_duration_seconds() * 0.75);
    seek_us = us_since(seek);
  }
  std::printf("channels %d, file %zu KiB, block %zu frames at %d Hz (%.0f us), %d blocks per row\n\n", nch,
              bytes.size() / 1024, kBlock, kRate, 1e6 * kBlock / kRate, kBlocks);

  std::puts("| instance alone | median us | p99 us | max us |\n|---|---|---|---|");
  run_single(bytes, "all channels", 0, 1 << 20);
  run_single(bytes, "all muted", -1, -1);

  std::puts("\n| stems (plus master) | median us | p99 us | max us |\n|---|---|---|---|");
  for (const int stems : {0, 1, 3, 7}) run(bytes, nch, stems);

  {
    const std::size_t before = heap_bytes();
    std::vector<std::unique_ptr<openmpt::module_ext>> v;
    for (int i = 0; i < 8; ++i) v.push_back(make(bytes, 0, 1 << 20));
    std::vector<float> out(kBlock * 2);
    for (auto& m : v) m->read_interleaved_stereo(kRate, kBlock, out.data());
    std::printf("\nheap per instance (mean of 8): %zu KiB\n", (heap_bytes() - before) / 8 / 1024);
  }
  std::printf("construct %.1f ms, seek to 75 %% %.1f ms\n", load_us / 1000, seek_us / 1000);

  // Strategy (c): replaying elapsed playback into a new stem, in large blocks.
  // A replacement master plays nearly all channels, a stem only its group.
  struct Replay {
    const char* label;
    int from, to;
  };
  for (const Replay r : {Replay{"all channels", 0, 1 << 20}, Replay{"a quarter of the channels", 0, nch / 4},
                         Replay{"all muted", -1, -1}}) {
    auto m = make(bytes, r.from, r.to);
    std::vector<float> out(16384 * 2);
    const int blocks = 60 * kRate / 16384;
    const auto start = Clock::now();
    for (int b = 0; b < blocks; ++b) m->read_interleaved_stereo(kRate, 16384, out.data());
    const double audio_s = static_cast<double>(blocks) * 16384 / kRate;
    std::printf("replay (%s): %.1f ms per minute of audio\n", r.label, us_since(start) / 1000 * 60 / audio_s);
  }
  return 0;
}
