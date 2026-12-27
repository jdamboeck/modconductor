// Effect API, registry, chain and the six built-in effects (7.1). No song needed.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "audio/effect.hpp"
#include "audio/effect_chain.hpp"
#include "audio/effect_registry.hpp"
#include "audio/effects/builtin.hpp"
#include "core/audio_processor.hpp"
#include "core/settings.hpp"
#include "support/check.hpp"

// --- Counting allocator --------------------------------------------------------

namespace {
std::atomic<long> g_allocs{0};

void* counted_alloc(std::size_t n, std::size_t align) {
  g_allocs.fetch_add(1, std::memory_order_relaxed);
  void* p = align <= alignof(std::max_align_t) ? std::malloc(n == 0 ? 1 : n)
                                               : std::aligned_alloc(align, (n + align - 1) / align * align);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}
}  // namespace

// The array and nothrow forms forward to these.
void* operator new(std::size_t n) { return counted_alloc(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return counted_alloc(n, static_cast<std::size_t>(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

using namespace modconductor;

namespace {

using Buffer = std::vector<float>;  // interleaved stereo

const std::vector<std::string> kIds = {"bass_boost", "echo", "reverb", "flanger", "phaser", "chorus"};

struct LegacyRef {
  const char* id;
  const char* rows[640];
};
const LegacyRef kLegacyRef[] = {
#include "data/effects_legacy_ref.inc"
};

// --- Helpers -------------------------------------------------------------------

EffectRegistry builtin_registry(std::map<std::string, std::string> prefs = {}) {
  EffectRegistry reg(std::move(prefs));
  register_builtin_effects(reg);
  return reg;
}

std::unique_ptr<Effect> make(const std::string& id, int sample_rate, int max_frames) {
  EffectRegistry reg = builtin_registry();
  auto fx = reg.create(id);
  REQUIRE(fx != nullptr);
  fx->prepare(sample_rate, max_frames);
  return fx;
}

int param_index(const Effect& fx, const std::string& id) {
  const auto& specs = fx.info().params;
  for (std::size_t i = 0; i < specs.size(); ++i)
    if (specs[i].id == id) return static_cast<int>(i);
  REQUIRE(!"unknown parameter");
  return -1;
}

void set(Effect& fx, const std::string& id, float v) { fx.set_param(param_index(fx, id), v); }

template <typename P>
void run(P& p, Buffer& b, std::size_t block) {
  for (std::size_t f = 0; f < b.size() / 2; f += block) p.process(&b[f * 2], std::min(block, b.size() / 2 - f));
}

Buffer noise(std::size_t frames, unsigned seed, float amp) {
  std::mt19937 rng(seed);
  Buffer b(frames * 2);
  for (float& s : b) s = amp * static_cast<float>(rng() / 2147483648.0 - 1.0);
  return b;
}

Buffer impulse(std::size_t frames) {
  Buffer b(frames * 2, 0.0f);
  b[0] = 1.0f;
  b[1] = -0.5f;
  return b;
}

bool all_in_range(const Buffer& b) {
  return std::all_of(b.begin(), b.end(), [](float s) { return std::isfinite(s) && s >= -1.0f && s <= 1.0f; });
}

bool silent(const Buffer& b) {
  return std::all_of(b.begin(), b.end(), [](float s) { return s == 0.0f; });
}

ChainDesc all_builtins_desc() {
  ChainDesc d;
  for (const std::string& id : kIds) d.effects.push_back({id, false, {}});
  return d;
}

// out = in * scale + offset, to observe the slot order.
class Affine final : public Effect {
 public:
  Affine(EffectInfo info) : Effect(info), info_(std::move(info)) {}
  const EffectInfo& info() const override { return info_; }
  void prepare(int, int max_frames) override { max_frames_ = static_cast<std::size_t>(max_frames); }
  void reset() noexcept override {}
  void process(float* lr, std::size_t frames) noexcept override {
    if (frames > max_frames_) too_long = true;
    const float scale = param(0), offset = param(1);
    for (std::size_t i = 0; i < frames * 2; ++i) lr[i] = lr[i] * scale + offset;
  }
  bool too_long = false;

 private:
  EffectInfo info_;
  std::size_t max_frames_ = 0;
};

EffectInfo affine_info(const std::string& id, const std::string& impl, float scale, float offset) {
  return {id, impl, id, {{"scale", "scale", "", -10, 10, scale, 0}, {"offset", "offset", "", -10, 10, offset, 0}}};
}

EffectRegistry::Factory affine(const std::string& id, const std::string& impl, float scale, float offset) {
  return [=] { return std::make_unique<Affine>(affine_info(id, impl, scale, offset)); };
}

// --- Interface -------------------------------------------------------------------

void test_interface() {
  static_assert(noexcept(std::declval<Effect&>().set_param(0, 0.0f)));
  static_assert(noexcept(std::declval<Effect&>().process(nullptr, 0)));
  static_assert(noexcept(std::declval<Effect&>().reset()));
  static_assert(std::is_base_of_v<AudioProcessor, ChainSpec>);

  Affine fx(affine_info("t", "builtin", 2.0f, 1.0f));
  CHECK_EQ(fx.param(0), 2.0f);
  fx.set_param(0, 99.0f);
  CHECK_EQ(fx.param(0), 10.0f);
  fx.set_param(0, -99.0f);
  CHECK_EQ(fx.param(0), -10.0f);
  fx.set_param(0, std::numeric_limits<float>::quiet_NaN());
  CHECK_EQ(fx.param(0), -10.0f);
  fx.set_param(-1, 5.0f);
  fx.set_param(2, 5.0f);
  CHECK_EQ(fx.param(1), 1.0f);
  CHECK_EQ(fx.param(-1), 0.0f);
  CHECK_EQ(fx.param(2), 0.0f);
}

// --- Built-ins ------------------------------------------------------------------

void test_builtin_infos() {
  const std::vector<std::string> names = {"Bass boost", "Echo", "Reverb", "Flanger", "Phaser", "Chorus"};
  // Legacy constants, in the units of the ParamSpecs.
  const std::vector<std::vector<std::pair<std::string, float>>> defaults = {
      {{"gain", 180.0f}, {"cutoff", 1241.553f}},
      {{"time", 250.0f}, {"feedback", 40.0f}, {"mix", 30.0f}},
      {{"mix", 35.0f}, {"decay", 50.0f}},
      {{"rate", 0.5f}, {"depth", 3.0f}, {"feedback", 60.0f}, {"mix", 50.0f}},
      {{"rate", 0.4f}, {"feedback", 70.0f}, {"mix", 50.0f}},
      {{"rate", 0.7f}, {"depth", 2.0f}, {"mix", 40.0f}},
  };
  EffectRegistry reg = builtin_registry();
  CHECK(reg.warnings().empty());
  const std::vector<EffectInfo> list = reg.list();
  REQUIRE(list.size() == kIds.size());
  for (std::size_t e = 0; e < list.size(); ++e) {
    CHECK_EQ(list[e].id, kIds[e]);
    CHECK_EQ(list[e].name, names[e]);
    CHECK_EQ(list[e].impl, std::string("builtin"));
    CHECK(reg.impls(kIds[e]) == std::vector<std::string>{"builtin"});
    REQUIRE(list[e].params.size() == defaults[e].size());
    const auto fx = reg.create(kIds[e]);
    for (std::size_t p = 0; p < defaults[e].size(); ++p) {
      const ParamSpec& s = list[e].params[p];
      CHECK_EQ(s.id, defaults[e][p].first);
      CHECK_EQ(s.def, defaults[e][p].second);
      CHECK_EQ(fx->param(static_cast<int>(p)), s.def);
      CHECK(s.min <= s.def && s.def <= s.max);
      CHECK(!s.label.empty());
      CHECK(s.unit == "Hz" || s.unit == "ms" || s.unit == "%" || s.unit == "dB");
      CHECK(s.step > 0.0f && s.step <= (s.max - s.min) / 10.0f);
    }
  }
}

// The input of the reference data: an impulse, noise, and a loud DC part (frames
// 1024..1535) that drives the per-effect clip.
Buffer legacy_input() {
  std::mt19937 rng(25);
  Buffer b(25600 * 2);
  for (std::size_t i = 0; i < b.size(); ++i) {
    const float n = static_cast<float>(rng() / 2147483648.0 - 1.0);
    const std::size_t f = i / 2;
    b[i] = f == 0 ? (i == 0 ? 1.0f : -1.0f) : f >= 1024 && f < 1536 ? 0.9f + 0.1f * n : 0.6f * n;
  }
  return b;
}

void test_legacy_equivalence() {
  const Buffer in = legacy_input();
  CHECK_EQ(std::size(kLegacyRef), kIds.size());
  for (const LegacyRef& ref : kLegacyRef) {
    Buffer expected;
    for (const char* row : ref.rows) {
      REQUIRE(row != nullptr && std::strlen(row) == 96);
      for (int i = 0; i < 16; ++i) {
        const std::string digits(row + i * 6, 6);
        expected.push_back(static_cast<float>((std::strtol(digits.c_str(), nullptr, 16) - 8388607) / 8388607.0));
      }
    }
    auto fx = make(ref.id, 48000, 1024);
    Buffer out = in;
    run(*fx, out, 1024);
    out.erase(out.begin() + 4096 * 2, out.begin() + 24576 * 2);
    REQUIRE(out.size() == expected.size());
    float worst = 0.0f;
    for (std::size_t i = 0; i < out.size(); ++i) worst = std::max(worst, std::fabs(out[i] - expected[i]));
    std::cout << "legacy " << ref.id << ": max difference " << worst << "\n";
    CHECK(worst <= 1e-5f);
  }
}

// The reference windows end at 0.53 s; over a longer run the LFO has to follow the
// original recurrence bit for bit, or the delay indices drift apart.
void test_lfo_matches_legacy() {
  constexpr double kTwoPi = 2.0 * std::numbers::pi;
  for (const float hz : {0.4f, 0.5f, 0.7f, 1.1f}) {
    const float inc = static_cast<float>(kTwoPi * hz / 48000);
    CHECK_EQ(fx::Lfo::increment(hz, 48000), inc);
    fx::Lfo lfo;
    float phase = 0.0f;
    long differing = 0;
    for (int i = 0; i < 48000 * 60; ++i) {
      differing += lfo.next(inc) != std::sin(phase);
      phase += inc;
      if (phase >= kTwoPi) phase = static_cast<float>(phase - kTwoPi);
    }
    CHECK_EQ(differing, 0L);
  }
  // Chorus voice 2 (1.1 Hz originally) is derived from the rate.
  CHECK_EQ(fx::Lfo::increment(0.7f * 11.0f / 7.0f, 48000), fx::Lfo::increment(1.1f, 48000));
}

// Recirculating state is flushed to zero: no subnormals while the tails die away.
void test_no_subnormals_in_silence() {
  for (const std::string& id : kIds) {
    auto fx = make(id, 48000, 1024);
    Buffer b = noise(4096, 5, 0.8f);
    run(*fx, b, 1024);
    long subnormal = 0;
    for (int block = 0; block < 30 * 48000 / 1024; ++block) {
      b.assign(1024 * 2, 0.0f);
      run(*fx, b, 1024);
      for (const float v : b) subnormal += std::fpclassify(v) == FP_SUBNORMAL;
    }
    CHECK_EQ(subnormal, 0L);
    for (const float v : b) REQUIRE(v == 0.0f);
  }
}

void test_impulses() {
  for (const int sr : {44100, 48000, 96000}) {
    for (const float ms : {10.0f, 123.0f, 250.0f, 1000.0f}) {
      auto fx = make("echo", sr, 1024);
      set(*fx, "time", ms);
      Buffer b = impulse(static_cast<std::size_t>(sr) + 100);
      run(*fx, b, 1024);
      const auto at = static_cast<std::size_t>(std::lround(ms / 1000.0 * sr));
      CHECK(std::fabs(b[0] - 0.7f) < 1e-6f);
      CHECK(std::fabs(b[at * 2] - 0.3f) < 1e-6f);
      CHECK(std::fabs(b[at * 2 + 1] + 0.15f) < 1e-6f);
      // Nothing between the dry impulse and the echo.
      CHECK(std::all_of(b.begin() + 2, b.begin() + static_cast<std::ptrdiff_t>(at * 2),
                        [](float s) { return s == 0.0f; }));
    }

    auto fx = make("reverb", sr, 1024);
    Buffer b = impulse(static_cast<std::size_t>(sr / 20));  // 50 ms: before any second reflection
    run(*fx, b, 1024);
    std::vector<std::size_t> hits, expected;
    for (std::size_t f = 1; f < b.size() / 2; ++f)
      if (b[f * 2] != 0.0f) hits.push_back(f);
    for (const double ms : {29.0, 37.0, 41.0, 43.0})
      expected.push_back(static_cast<std::size_t>(std::lround(ms / 1000.0 * sr)));
    CHECK(hits == expected);
    for (const std::size_t f : hits) CHECK(std::fabs(b[f * 2] - 0.25f * 0.5f * 0.35f) < 1e-6f);
  }
}

void test_no_allocations() {
  const Buffer in = noise(4096, 3, 0.8f);
  Buffer b = in;
  for (const std::string& id : kIds) {
    auto fx = make(id, 48000, 1024);
    const long before = g_allocs.load();
    run(*fx, b, 1024);
    fx->set_param(0, 1.0f);
    run(*fx, b, 1000);
    fx->reset();
    CHECK_EQ(g_allocs.load() - before, 0L);
  }

  EffectRegistry reg = builtin_registry();
  auto chain = build_chain(all_builtins_desc(), reg, 48000, 1024);
  CHECK_EQ(chain->size(), std::size_t{6});
  long before = g_allocs.load();
  b = in;  // same size: no allocation either
  run(*chain, b, 1024);
  chain->set_bypass(2, true);
  run(*chain, b, 4096);  // split into max_frames
  chain->set_bypass(2, false);
  run(*chain, b, 777);
  chain->reset();
  CHECK_EQ(g_allocs.load() - before, 0L);
  before = g_allocs.load();  // the counter does count
  const Buffer probe(1);
  CHECK(g_allocs.load() > before);
}

void test_param_sweeps() {
  constexpr std::size_t kMax = 2048;
  for (const int sr : {44100, 48000, 96000}) {
    const Buffer in = noise(kMax * 3, 7, 1.0f);
    for (const std::string& id : kIds) {
      auto fx = make(id, sr, static_cast<int>(kMax));
      const std::vector<ParamSpec>& specs = fx->info().params;
      // Every min/max combination, without a reset in between.
      for (unsigned mask = 0; mask < (1u << specs.size()); ++mask) {
        for (std::size_t p = 0; p < specs.size(); ++p)
          fx->set_param(static_cast<int>(p), (mask >> p & 1u) != 0 ? specs[p].max : specs[p].min);
        for (const std::size_t block : {std::size_t{1}, std::size_t{64}, std::size_t{1024}, kMax}) {
          Buffer b = in;
          run(*fx, b, block);
          CHECK(all_in_range(b));
        }
      }
      // Long enough for the delay lines to wrap at their maximum lengths.
      Buffer b = noise(static_cast<std::size_t>(sr) * 2, 8, 1.0f);
      run(*fx, b, kMax);
      CHECK(all_in_range(b));
    }
  }

  // The legacy echo buffer was too short above 192 kHz; extreme rates still work.
  for (const int sr : {1, 100, 8000, 384000}) {
    EffectRegistry reg = builtin_registry();
    auto chain = build_chain(all_builtins_desc(), reg, sr, 512);
    Buffer b = noise(20000, 9, 1.0f);
    run(*chain, b, 512);
    CHECK(all_in_range(b));
  }
}

void test_block_size_independence() {
  const Buffer in = noise(8192, 11, 0.7f);
  for (const std::string& id : kIds) {
    Buffer a = in, b = in;
    run(*make(id, 48000, 8192), a, 8192);
    run(*make(id, 48000, 8192), b, 37);
    CHECK(a == b);
  }
}

void test_reset() {
  const Buffer in = noise(8192, 12, 0.8f);
  for (const std::string& id : kIds) {
    auto fx = make(id, 48000, 1024);
    set(*fx, "mix" == fx->info().params.back().id ? "mix" : fx->info().params[0].id, 100.0f);
    Buffer first = in;
    run(*fx, first, 1024);
    Buffer tail(60000 * 2, 0.0f);
    run(*fx, tail, 1024);
    CHECK(!silent(tail));

    fx->reset();
    Buffer again = in;
    run(*fx, again, 1024);
    CHECK(again == first);  // as if freshly prepared

    fx->reset();
    std::fill(tail.begin(), tail.end(), 0.0f);
    run(*fx, tail, 1024);
    CHECK(silent(tail));
  }

  EffectRegistry reg = builtin_registry();
  auto chain = build_chain(all_builtins_desc(), reg, 48000, 1024);
  Buffer b = in;
  run(*chain, b, 1024);
  chain->reset();
  std::fill(b.begin(), b.end(), 0.0f);
  run(*chain, b, 1024);
  CHECK(silent(b));
}

// While another thread flips one parameter between its limits, every block must
// equal the output for exactly one of the two values. A parameter that is read
// more than once per block would give a mix of both.
void test_params_read_once_per_block() {
  constexpr std::size_t kFrames = 4096;
  const Buffer in = noise(kFrames, 13, 0.8f);
  for (const std::string& id : kIds) {
    auto fx = make(id, 48000, kFrames);
    const std::vector<ParamSpec>& specs = fx->info().params;
    if (id == "echo") set(*fx, "time", 20.0f);  // so that the feedback is heard within one block
    for (std::size_t p = 0; p < specs.size(); ++p) {
      const int idx = static_cast<int>(p);
      const float restore = fx->param(idx);
      const auto render = [&] {
        fx->reset();
        Buffer b = in;
        fx->process(b.data(), kFrames);
        return b;
      };
      fx->set_param(idx, specs[p].min);
      const Buffer low = render();
      fx->set_param(idx, specs[p].max);
      const Buffer high = render();
      CHECK(low != high);

      std::atomic<bool> stop{false};
      std::thread ui([&] {
        while (!stop.load(std::memory_order_relaxed)) {
          fx->set_param(idx, specs[p].min);
          fx->set_param(idx, specs[p].max);
        }
      });
      int mixed = 0, lows = 0, highs = 0;
      const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(10);
      for (int i = 0; i < 40 || ((lows == 0 || highs == 0) && std::chrono::steady_clock::now() < give_up); ++i) {
        const Buffer b = render();
        ++(b == low ? lows : b == high ? highs : mixed);
      }
      stop.store(true);
      ui.join();
      CHECK_EQ(mixed, 0);
      CHECK(lows > 0 && highs > 0);  // the values really changed while running
      fx->set_param(idx, restore);
    }
  }
}

void test_chain_with_concurrent_changes() {
  EffectRegistry reg = builtin_registry();
  auto chain = build_chain(all_builtins_desc(), reg, 48000, 512);
  std::atomic<bool> stop{false};
  std::thread ui([&] {
    std::mt19937 rng(14);
    while (!stop.load(std::memory_order_relaxed)) {
      const std::size_t i = rng() % chain->size();
      const std::vector<ParamSpec>& specs = chain->effect(i).info().params;
      const std::size_t p = rng() % specs.size();
      const float t = static_cast<float>(rng() % 101) / 100.0f;
      chain->effect(i).set_param(static_cast<int>(p), specs[p].min + t * (specs[p].max - specs[p].min));
      chain->set_bypass(i, rng() % 2 == 0);
      (void)describe(*chain);
    }
  });
  Buffer b = noise(48000, 15, 0.9f);
  run(*chain, b, 1024);
  stop.store(true);
  ui.join();
  CHECK(all_in_range(b));
}

// --- Registry -------------------------------------------------------------------

void test_registry() {
  {  // the preference picks the implementation
    EffectRegistry reg = builtin_registry({{"effect.echo", "alt"}, {"effect.reverb", ""}, {"volume", "0.5"}});
    CHECK(reg.add("echo", "alt", affine("echo", "alt", 1, 0)));
    CHECK(reg.impls("echo") == (std::vector<std::string>{"builtin", "alt"}));
    CHECK_EQ(reg.create("echo")->info().impl, std::string("alt"));
    CHECK_EQ(reg.create("reverb")->info().impl, std::string("builtin"));
    CHECK(reg.warnings().empty());
    const auto list = reg.list();
    REQUIRE(list.size() == 6);  // still one entry per id, in registration order
    CHECK_EQ(list[1].id, std::string("echo"));
    CHECK_EQ(list[1].impl, std::string("alt"));
  }
  {  // without the preference the built-in wins, whatever the registration order
    EffectRegistry reg;
    CHECK(reg.add("echo", "alt", affine("echo", "alt", 1, 0)));
    CHECK_EQ(reg.create("echo")->info().impl, std::string("alt"));  // the only one
    register_builtin_effects(reg);
    CHECK_EQ(reg.create("echo")->info().impl, std::string("builtin"));
    std::vector<std::string> ids;
    for (const EffectInfo& i : reg.list()) ids.push_back(i.id);
    CHECK(ids == (std::vector<std::string>{"echo", "bass_boost", "reverb", "flanger", "phaser", "chorus"}));
  }
  {  // an unknown impl falls back with one warning
    EffectRegistry reg = builtin_registry({{"effect.echo", "gone"}});
    CHECK_EQ(reg.list()[1].impl, std::string("builtin"));
    CHECK(reg.warnings().empty());
    const auto fx = reg.create("echo");
    REQUIRE(fx != nullptr);
    CHECK_EQ(fx->info().impl, std::string("builtin"));
    (void)reg.create("echo");
    REQUIRE(reg.warnings().size() == 1);
    CHECK(reg.warnings()[0].find("echo=gone") != std::string::npos);
  }
  {  // an unknown id
    EffectRegistry reg = builtin_registry();
    CHECK(reg.create("nope") == nullptr);
    CHECK(reg.impls("nope").empty());
    CHECK_EQ(reg.warnings().size(), std::size_t{1});
  }
  {  // rejected registrations change nothing
    EffectRegistry reg = builtin_registry();
    CHECK(!reg.add("echo", "builtin", affine("echo", "builtin", 1, 0)));
    CHECK(reg.create("echo")->info().params.size() == 3);  // still the original
    CHECK(!reg.add("empty", "builtin", nullptr));
    CHECK(!reg.add("null", "builtin", [] { return std::unique_ptr<Effect>(); }));
    CHECK(!reg.add("one", "builtin", affine("other", "builtin", 1, 0)));
    CHECK_EQ(reg.list().size(), std::size_t{6});
    CHECK_EQ(reg.warnings().size(), std::size_t{4});
  }
  {  // preferences straight from Settings
    Settings s;
    s.set("effect.echo", "alt");
    s.set("effect.zz", "x");
    s.set("effect.", "no id");
    s.set("effects", "other");
    s.set("instruments.hide_empty", "1");
    CHECK(s.effect_impls() == (std::map<std::string, std::string>{{"effect.echo", "alt"}, {"effect.zz", "x"}}));
    CHECK(Settings().effect_impls().empty());
    EffectRegistry reg = builtin_registry(s.effect_impls());
    CHECK(reg.add("echo", "alt", affine("echo", "alt", 1, 0)));
    CHECK_EQ(reg.create("echo")->info().impl, std::string("alt"));
  }
}

// --- Chain ----------------------------------------------------------------------

void test_chain() {
  EffectRegistry reg = builtin_registry();
  CHECK(reg.add("double", "builtin", affine("double", "builtin", 2, 0)));
  CHECK(reg.add("plus", "builtin", affine("plus", "builtin", 1, 1)));
  const Buffer in = noise(1000, 16, 0.9f);

  {  // order
    auto a = build_chain({{{"double", false, {}}, {"plus", false, {}}}}, reg, 48000, 64);
    auto b = build_chain({{{"plus", false, {}}, {"double", false, {}}}}, reg, 48000, 64);
    Buffer x = {3, 3}, y = {3, 3};
    a->process(x.data(), 1);
    b->process(y.data(), 1);
    CHECK(x == (Buffer{7, 7}));
    CHECK(y == (Buffer{8, 8}));
  }
  {  // blocks longer than max_frames are split and complete
    auto chain = build_chain({{{"double", false, {}}}}, reg, 48000, 64);
    Buffer x = in;
    chain->process(x.data(), 1000);
    Buffer want = in;
    for (float& s : want) s *= 2;
    CHECK(x == want);
    CHECK(!dynamic_cast<Affine&>(chain->effect(0)).too_long);
    chain->process(nullptr, 0);
  }
  {  // the empty chain and an all-bypassed chain are the identity
    auto empty = build_chain({}, reg, 48000, 64);
    Buffer x = in;
    run(*empty, x, 1000);
    CHECK(x == in);
    CHECK(describe(*empty) == ChainDesc{});
    ChainDesc d = all_builtins_desc();
    for (EffectDesc& e : d.effects) e.bypass = true;
    auto off = build_chain(d, reg, 48000, 64);
    run(*off, x, 1000);
    CHECK(x == in);
  }
  {  // coming back from bypass does not replay the old tail
    auto chain = build_chain({{{"echo", false, {{"time", 10.0f}, {"feedback", 95.0f}}}}}, reg, 48000, 1000);
    Buffer x = in;
    run(*chain, x, 1000);
    chain->set_bypass(0, true);
    CHECK(chain->bypassed(0));
    x.assign(2000, 0.0f);
    run(*chain, x, 1000);
    CHECK(silent(x));
    chain->set_bypass(0, false);
    run(*chain, x, 1000);
    CHECK(silent(x));
  }
  {  // round trip through ChainDesc, and equal output
    const ChainDesc d = {{
        {"reverb", true, {{"mix", 12.5f}, {"decay", 80.0f}}},
        {"echo", false, {{"time", 333.0f}, {"feedback", 0.1f}, {"mix", 70.0f}}},
        {"echo", false, {{"time", 20.0f}, {"feedback", 5.0f}, {"mix", 50.0f}}},
    }};
    auto chain = build_chain(d, reg, 48000, 256);
    CHECK(describe(*chain) == d);
    auto copy = build_chain(describe(*chain), reg, 48000, 256);
    CHECK(describe(*copy) == d);
    Buffer x = in, y = in;
    run(*chain, x, 256);
    run(*copy, y, 256);
    CHECK(x == y);
    chain->effect(1).set_param(0, 444.0f);
    chain->set_bypass(0, false);
    const ChainDesc changed = describe(*chain);
    CHECK_EQ(changed.effects[1].params.at("time"), 444.0f);
    CHECK(!changed.effects[0].bypass);
  }
  {  // unknown ids are ignored, missing parameters default, values are clamped
    auto chain =
        build_chain({{{"nope", false, {}}, {"echo", false, {{"bogus", 1.0f}, {"mix", 500.0f}}}}}, reg, 48000, 64);
    REQUIRE(chain->size() == 1);
    CHECK(describe(*chain) ==
          (ChainDesc{{{"echo", false, {{"time", 250.0f}, {"feedback", 40.0f}, {"mix", 100.0f}}}}}));
    CHECK_EQ(reg.warnings().size(), std::size_t{1});
  }
}

}  // namespace

int main() {
  test_interface();
  test_builtin_infos();
  test_legacy_equivalence();
  test_lfo_matches_legacy();
  test_no_subnormals_in_silence();
  test_impulses();
  test_no_allocations();
  test_param_sweeps();
  test_block_size_independence();
  test_reset();
  test_params_read_once_per_block();
  test_chain_with_concurrent_changes();
  test_registry();
  test_chain();
  return check::report();
}
