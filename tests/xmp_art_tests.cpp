// InstrumentArt extraction (libxmp) and the pure glyph/label helpers (issue 0.5).

#include <cmath>
#include <memory>
#include <span>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>
#include <xmp.h>

#include "core/song_info.hpp"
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

void put16(std::vector<std::uint8_t>& b, unsigned v) {
  b.push_back(static_cast<std::uint8_t>(v & 0xFF));
  b.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}
void put32(std::vector<std::uint8_t>& b, unsigned v) {
  put16(b, v & 0xFFFF);
  put16(b, v >> 16);
}
void pad(std::vector<std::uint8_t>& b, std::size_t n) { b.insert(b.end(), n, 0); }
void put_str(std::vector<std::uint8_t>& b, const std::string& s, std::size_t n) {
  for (std::size_t i = 0; i < n; ++i) b.push_back(i < s.size() ? static_cast<std::uint8_t>(s[i]) : 0);
}

struct XmInst {
  std::string name;
  std::vector<std::int16_t> data16;  // 16-bit frames; empty with has_sample = true gives a zero-length sample
  bool has_sample = true;
  std::vector<std::pair<int, int>> vol_env;  // enabled when not empty
};

// Minimal one-pattern, 2-channel XM. Sample data is delta-coded as the format requires.
std::vector<std::byte> make_xm(const std::vector<XmInst>& insts) {
  std::vector<std::uint8_t> b;
  put_str(b, "Extended Module: ", 17);
  put_str(b, "xmart", 20);
  b.push_back(0x1A);
  put_str(b, "test", 20);
  put16(b, 0x0104);
  put32(b, 276);
  put16(b, 1);  // song length
  put16(b, 0);  // restart
  put16(b, 2);  // channels
  put16(b, 1);  // patterns
  put16(b, static_cast<unsigned>(insts.size()));
  put16(b, 1);  // flags: linear
  put16(b, 6);
  put16(b, 125);
  b.push_back(0);
  pad(b, 255);  // order table (256 bytes)
  put32(b, 9);  // pattern header
  b.push_back(0);
  put16(b, 64);
  put16(b, 0);  // empty pattern data
  for (const auto& in : insts) {
    put32(b, 263);
    put_str(b, in.name, 22);
    b.push_back(0);
    put16(b, in.has_sample ? 1 : 0);
    put32(b, 40);
    pad(b, 96);  // key map
    for (int k = 0; k < 12; ++k) {
      const bool have = k < static_cast<int>(in.vol_env.size());
      put16(b, have ? static_cast<unsigned>(in.vol_env[k].first) : 0);
      put16(b, have ? static_cast<unsigned>(in.vol_env[k].second) : 0);
    }
    pad(b, 48);  // pan envelope
    b.push_back(static_cast<std::uint8_t>(in.vol_env.size()));
    b.push_back(0);
    pad(b, 6);  // sustain/loop points
    b.push_back(in.vol_env.empty() ? 0 : 1);  // volume envelope on
    pad(b, 1 + 4);                            // pan type, vibrato
    put16(b, 0);                              // fadeout
    pad(b, 22);
    if (!in.has_sample) continue;
    put32(b, static_cast<unsigned>(in.data16.size() * 2));
    put32(b, 0);
    put32(b, 0);
    b.push_back(64);
    b.push_back(0);
    b.push_back(0x10);  // 16-bit, no loop
    b.push_back(128);
    b.push_back(0);
    b.push_back(0);
    put_str(b, "s16", 22);
    std::int16_t prev = 0;
    for (std::int16_t v : in.data16) {
      put16(b, static_cast<std::uint16_t>(static_cast<std::int16_t>(v - prev)));
      prev = v;
    }
  }
  std::vector<std::byte> out(b.size());
  for (std::size_t i = 0; i < b.size(); ++i) out[i] = static_cast<std::byte>(b[i]);
  return out;
}


// XM with three instruments; the middle one is empty with a 4-byte header (only the size field),
// as written by some size-optimised trackers. 8-bit samples named "first" and "third".
std::vector<std::uint8_t> make_short_header_xm() {
  std::vector<std::uint8_t> b;
  put_str(b, "Extended Module: ", 17);
  put_str(b, "short", 20);
  b.push_back(0x1A);
  put_str(b, "test", 20);
  put16(b, 0x0104);
  put32(b, 276);
  put16(b, 1);
  put16(b, 0);
  put16(b, 2);
  put16(b, 1);
  put16(b, 3);
  put16(b, 1);
  put16(b, 6);
  put16(b, 125);
  b.push_back(0);
  pad(b, 255);
  put32(b, 9);
  b.push_back(0);
  put16(b, 64);
  put16(b, 0);
  auto full = [&](const char* sname, std::vector<std::int8_t> data,
                  std::vector<std::pair<int, int>> env = {}) {
    put32(b, 263);
    put_str(b, "", 22);  // unnamed instrument
    b.push_back(0);
    put16(b, 1);
    put32(b, 40);
    pad(b, 96);  // key map
    for (int k = 0; k < 12; ++k) {
      const bool have = k < static_cast<int>(env.size());
      put16(b, have ? static_cast<unsigned>(env[k].first) : 0);
      put16(b, have ? static_cast<unsigned>(env[k].second) : 0);
    }
    pad(b, 48);  // pan envelope
    b.push_back(static_cast<std::uint8_t>(env.size()));
    b.push_back(0);
    pad(b, 6);                               // sustain/loop points
    b.push_back(env.empty() ? 0 : 1);        // volume envelope on
    pad(b, 5 + 2 + 22);                      // pan type, vibrato, fadeout, reserved
    put32(b, static_cast<unsigned>(data.size()));
    put32(b, 0);
    put32(b, 0);
    b.push_back(64);
    b.push_back(0);
    b.push_back(0);  // 8-bit, no loop
    b.push_back(128);
    b.push_back(0);
    b.push_back(0);
    put_str(b, sname, 22);
    std::int8_t prev = 0;
    for (std::int8_t v : data) {
      b.push_back(static_cast<std::uint8_t>(static_cast<std::int8_t>(v - prev)));
      prev = v;
    }
  };
  full("first", {0, 32, 64, 32, 0, -32, -64, -32}, {{0, 64}, {12, 40}, {30, 8}});
  put32(b, 4);  // short instrument header: just the size field
  full("third", {10, 20, 30, 40, 30, 20, 10, 0});
  return b;
}

std::vector<std::byte> to_bytes(const std::vector<std::uint8_t>& b) {
  std::vector<std::byte> out(b.size());
  for (std::size_t i = 0; i < b.size(); ++i) out[i] = static_cast<std::byte>(b[i]);
  return out;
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

  // XM: 16-bit sample with a volume envelope, a zero-length sample, and an instrument without samples.
  {
    XmInst a;
    a.name = "wide";
    a.data16 = {0, 16384, -16384, 8192};
    a.vol_env = {{0, 64}, {10, 32}, {20, 0}};
    XmInst z;
    z.name = "zero";
    XmInst n;
    n.name = "nosamples";
    n.has_sample = false;
    auto art = extract_instrument_art(make_xm({a, z, n}));
    REQUIRE(art->inst.size() == 3);
    const auto& e = art->inst[0];
    CHECK(e.has_art);
    CHECK_EQ(e.bits, 16);
    CHECK_EQ(e.frames, 4);
    CHECK_EQ(e.bytes, std::size_t{8});
    REQUIRE(e.wave.size() == 4);
    CHECK(std::fabs(e.wave[0]) < 1e-6);
    CHECK(std::fabs(e.wave[1] - 0.5f) < 1e-6);
    CHECK(std::fabs(e.wave[2] + 0.5f) < 1e-6);
    CHECK(std::fabs(e.wave[3] - 0.25f) < 1e-6);
    REQUIRE(e.env.size() == 3);
    CHECK_EQ(e.env[0].first, 0);
    CHECK_EQ(e.env[0].second, 64);
    CHECK_EQ(e.env[1].first, 10);
    CHECK_EQ(e.env[1].second, 32);
    CHECK_EQ(e.env[2].first, 20);
    CHECK_EQ(e.env[2].second, 0);
    CHECK_EQ(bits_label(*art), std::string("16-bit"));
    CHECK_EQ(total_bytes(*art), std::size_t{8});
    CHECK(!art->inst[1].has_art);  // zero-length sample: compact row
    CHECK(!art->inst[2].has_art);
  }

  // XM with an instrument header shorter than 29 bytes: repaired in memory.
  {
    const auto raw_u8 = make_short_header_xm();
    const auto raw = to_bytes(raw_u8);
    {
      xmp_context ctx = xmp_create_context();
      const int rc = xmp_load_module_from_memory(ctx, raw.data(), static_cast<long>(raw.size()));
      // libxmp 4.7.x rejects this file; a future libxmp may accept it, and the art must still be right.
      if (rc == 0) std::printf("note: installed libxmp loads the short-header XM itself\n");
      if (rc == 0) xmp_release_module(ctx);
      xmp_free_context(ctx);
    }
    auto art = extract_instrument_art(raw);
    REQUIRE(art->inst.size() == 3);
    CHECK(art->inst[0].has_art);
    CHECK_EQ(art->inst[0].sample_name, std::string("first"));
    CHECK_EQ(art->inst[0].frames, 8);
    CHECK_EQ(art->inst[0].bits, 8);
    {
      REQUIRE(art->inst[0].wave.size() == 8);
      const float want[8] = {0.0f, 0.25f, 0.5f, 0.25f, 0.0f, -0.25f, -0.5f, -0.25f};
      for (int i = 0; i < 8; ++i) CHECK(std::fabs(art->inst[0].wave[static_cast<std::size_t>(i)] - want[i]) < 1e-6);
      REQUIRE(art->inst[0].env.size() == 3);
      CHECK_EQ(art->inst[0].env[0].first, 0);
      CHECK_EQ(art->inst[0].env[0].second, 64);
      CHECK_EQ(art->inst[0].env[1].first, 12);
      CHECK_EQ(art->inst[0].env[1].second, 40);
      CHECK_EQ(art->inst[0].env[2].first, 30);
      CHECK_EQ(art->inst[0].env[2].second, 8);
    }
    CHECK(art->inst[2].env.empty());
    // SongInfo fallback: unnamed instruments take the sample name from the repaired art.
    {
      std::vector<std::uint8_t> bytes8(raw_u8.begin(), raw_u8.end());
      openmpt::module mod(bytes8.data(), bytes8.size());
      auto info = build_song_info(mod, art.get());
      REQUIRE(info->inst_names.size() >= 3);
      CHECK_EQ(info->inst_names[0], std::string("first"));
      CHECK_EQ(info->inst_names[2], std::string("third"));
    }
    CHECK(!art->inst[1].has_art);
    CHECK(art->inst[2].has_art);
    CHECK_EQ(art->inst[2].sample_name, std::string("third"));
    CHECK_EQ(art->inst[2].frames, 8);
    CHECK_EQ(art->inst[2].bits, 8);

    // The repair helper itself: normalised copy is 25 bytes longer and keeps everything else.
    auto fixed = normaliseXmInstrumentHeaders(raw);
    REQUIRE(fixed.has_value());
    CHECK_EQ(fixed->size(), raw.size() + 25);

    auto libxmp_loads = [](const std::vector<std::byte>& v) {
      xmp_context c = xmp_create_context();
      const bool ok = xmp_load_module_from_memory(c, v.data(), static_cast<long>(v.size())) == 0;
      if (ok) xmp_release_module(c);
      xmp_free_context(c);
      return ok;
    };
    // Where neither libxmp nor the repair accepts the bytes, the art must be empty.
    auto expect_safe = [&](const std::vector<std::byte>& v) {
      auto a = extract_instrument_art(v);
      REQUIRE(a != nullptr);
      if (!libxmp_loads(v) && !normaliseXmInstrumentHeaders(v).has_value()) CHECK(a->inst.empty());
    };

    // Malformed inputs: every truncation point returns empty art and does not crash.
    for (std::size_t n = 0; n < raw.size(); n += 7) {
      std::vector<std::byte> cut(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(n));
      expect_safe(cut);
      CHECK(!normaliseXmInstrumentHeaders(cut).has_value() || n >= raw.size());
    }
    // Truncated inside the pattern, instrument header and sample data specifically.
    const std::size_t pat = 60 + 276 + 3, inst1_hdr = 60 + 276 + 9 + 20,
                      last_data = raw.size() - 2;
    for (std::size_t n : {pat, inst1_hdr, last_data}) {
      std::vector<std::byte> cut(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(n));
      CHECK(!normaliseXmInstrumentHeaders(cut).has_value());
      // libxmp itself may accept some truncations on its own; then we only require a safe result.
      expect_safe(cut);
    }
    // Header size 0 and absurd sizes.
    auto bad = raw;
    for (std::size_t off : {std::size_t{60 + 276 + 9}, std::size_t{60 + 276 + 9 + 263 + 40 + 8}}) {
      for (unsigned v : {0u, 0xFFFFFFFFu, 0x7FFFFFF0u}) {
        bad = raw;
        for (int k = 0; k < 4; ++k) bad[off + static_cast<std::size_t>(k)] = static_cast<std::byte>((v >> (8 * k)) & 0xFF);
        expect_safe(bad);
        CHECK(!normaliseXmInstrumentHeaders(bad).has_value());
      }
    }
    // Instrument header of 29..32 bytes declaring a sample, ending exactly at the end of the file:
    // the sample header size field (+29..+32) is not inside the header; no read past the buffer.
    for (unsigned isz = 29; isz <= 32; ++isz) {
      std::vector<std::uint8_t> b(raw_u8.begin(), raw_u8.begin() + 60 + 276 + 9);
      b[72] = 1;
      b[73] = 0;  // one instrument
      put32(b, isz);
      pad(b, 22);
      b.push_back(0);
      put16(b, 1);  // one sample
      pad(b, isz - 29);
      const std::size_t n = b.size();
      auto exact = std::make_unique<std::byte[]>(n);  // exact size: a span assertion or ASAN sees an overrun
      for (std::size_t i = 0; i < n; ++i) exact[i] = static_cast<std::byte>(b[i]);
      CHECK(!normaliseXmInstrumentHeaders(std::span<const std::byte>(exact.get(), n)).has_value());
      expect_safe(std::vector<std::byte>(exact.get(), exact.get() + n));
    }
    // Too many instruments / patterns declared.
    bad = raw;
    bad[72] = std::byte{0};
    bad[73] = std::byte{2};  // 512 instruments
    CHECK(!normaliseXmInstrumentHeaders(bad).has_value());
    bad = raw;
    bad[70] = std::byte{0};
    bad[71] = std::byte{2};  // 512 patterns
    CHECK(!normaliseXmInstrumentHeaders(bad).has_value());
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
