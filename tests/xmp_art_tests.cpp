// InstrumentArt extraction (libxmp) and the pure glyph/label helpers (issue 0.5).

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "core/xmp_art.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"

using namespace modconductor;
using namespace modconductor::test;

namespace {

std::string u8(const std::u32string& s) {
  std::string o;
  for (char32_t c : s) {
    if (c < 0x80) {
      o.push_back(static_cast<char>(c));
    } else {
      o.push_back(static_cast<char>(0xE0 | (c >> 12)));
      o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
      o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
  }
  return o;
}

ModuleSpec spec_with(std::vector<ModSample> samples) {
  ModuleSpec s;
  s.title = "art";
  s.samples = std::move(samples);
  s.orders = {0};
  s.patterns.resize(1);
  return s;
}

InstrumentArt::Entry entry(bool loop, std::vector<float> wave) {
  InstrumentArt::Entry e;
  e.has_art = true;
  e.loop = loop;
  e.frames = static_cast<int>(wave.size());
  e.wave = std::move(wave);
  return e;
}

}  // namespace

int main() {
  // Looped 14-frame sample with known values.
  {
    ModSample s;
    s.name = "loopy";
    s.data = {-128, -96, -64, -32, 0, 32, 64, 96, 127, 64, 0, -64, -128, 0};
    s.loop_start = 0;
    s.loop_length = 14;
    auto bytes = make_module(spec_with({s}));
    auto art = extract_instrument_art(bytes);
    REQUIRE(art->inst.size() >= 1);
    const auto& e = art->inst[0];
    CHECK(e.has_art);
    CHECK(e.loop);
    CHECK_EQ(e.frames, 14);
    CHECK_EQ(e.bytes, std::size_t{14});
    CHECK_EQ(e.bits, 8);
    CHECK_EQ(e.sample_name, std::string("loopy"));
    CHECK(e.peaks.empty());
    CHECK(e.env.empty());
    const std::vector<float> want = {-1.0f, -0.75f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f,
                                     0.75f, 0.99f, 0.5f, 0.0f, -0.5f, -1.0f, 0.0f};
    REQUIRE(e.wave.size() == want.size());
    for (std::size_t i = 0; i < want.size(); ++i) CHECK(std::fabs(e.wave[i] - want[i]) < 1e-6);
    CHECK_EQ(u8(wave_glyphs(e, 14)), std::string("▁▂▃▄▅▅▆▇█▆▅▃▁▅"));
    CHECK_EQ(u8(wave_glyphs(e, 6)), std::string("▁▃▅▇▆▃"));
    CHECK_EQ(bits_label(*art), std::string("8-bit"));
    CHECK_EQ(total_bytes(*art), std::size_t{14});
  }

  // One-shot of 2000 frames: 64 wave points, 32 peaks. Plus an instrument without a sample.
  {
    ModSample s;
    s.name = "oneshot";
    s.data.resize(2000);
    for (std::size_t i = 0; i < s.data.size(); ++i)
      s.data[i] = static_cast<std::int8_t>(std::lround(100.0 * std::sin(static_cast<double>(i) * 0.01)));
    ModSample empty;
    empty.name = "none";
    auto bytes = make_module(spec_with({s, empty}));
    auto art = extract_instrument_art(bytes);
    REQUIRE(art->inst.size() >= 1);
    const auto& e = art->inst[0];
    CHECK(e.has_art);
    CHECK(!e.loop);
    CHECK_EQ(e.frames, 2000);
    CHECK_EQ(e.wave.size(), std::size_t{64});
    CHECK_EQ(e.peaks.size(), std::size_t{32});
    for (float p : e.peaks) CHECK(p >= 0.0f && p <= 1.0f);
    CHECK_EQ(wave_glyphs(e, 14).size(), std::size_t{14});
    CHECK_EQ(total_bytes(*art), std::size_t{2000});
    for (std::size_t i = 1; i < art->inst.size(); ++i) CHECK(!art->inst[i].has_art);
  }

  // Garbage and empty input.
  {
    std::vector<std::byte> junk(4096);
    for (std::size_t i = 0; i < junk.size(); ++i)
      junk[i] = static_cast<std::byte>((i * 2654435761u) >> 13);
    CHECK(extract_instrument_art(junk)->inst.empty());
    CHECK(extract_instrument_art({})->inst.empty());
  }

  // Envelope glyphs.
  {
    InstrumentArt::Entry e;
    e.has_art = true;
    CHECK_EQ(u8(env_glyphs(e, 8)), std::string("────────"));
    e.env = {{0, 64}, {10, 0}};
    CHECK_EQ(u8(env_glyphs(e, 8)), std::string("█▇▆▅▄▃▂▁"));
    e.env = {{0, 0}};  // single point at tick 0: end falls back to 1, holds the value
    CHECK_EQ(u8(env_glyphs(e, 3)), std::string("▁▁▁"));
  }

  // Labels.
  {
    CHECK_EQ(kb_label(5759), std::string("5.6 KB"));
    CHECK_EQ(kb_label(0), std::string("0.0 KB"));
    InstrumentArt a;
    a.inst.resize(3);
    a.inst[0] = entry(true, {0.0f});
    a.inst[0].bytes = 10;
    a.inst[1].bits = 16;  // has_art == false: ignored
    a.inst[1].bytes = 999;
    CHECK_EQ(bits_label(a), std::string("8-bit"));
    CHECK_EQ(total_bytes(a), std::size_t{10});
    a.inst[1].has_art = true;
    CHECK_EQ(bits_label(a), std::string("mixed"));
    a.inst[0].has_art = false;
    CHECK_EQ(bits_label(a), std::string("16-bit"));
  }

  return check::report();
}
