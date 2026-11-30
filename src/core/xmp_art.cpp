#include "core/xmp_art.hpp"

#include <xmp.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace modconductor {

namespace {

float round2(double v) { return static_cast<float>(std::round(v * 100.0) / 100.0); }

std::string trim(const std::string& s) {
  auto ws = [](char c) { return c == ' ' || c == '\0' || c == '\t' || c == '\r' || c == '\n'; };
  std::size_t b = 0, e = s.size();
  while (b < e && ws(s[b])) ++b;
  while (e > b && ws(s[e - 1])) --e;
  return s.substr(b, e - b);
}

char32_t spark(double v) {
  int i = static_cast<int>(std::floor(v * 7.0 + 0.5));  // JS Math.round
  i = std::clamp(i, 0, 7);
  return static_cast<char32_t>(0x2581 + i);
}

// Normalised (-1..1) left-channel values of a libxmp sample.
std::vector<float> read_values(const xmp_sample& s, int bits) {
  std::vector<float> v;
  if (s.data == nullptr || s.len <= 0) return v;
  const std::size_t n = static_cast<std::size_t>(s.len);
#ifdef XMP_SAMPLE_STEREO
  const std::size_t stride = (s.flg & XMP_SAMPLE_STEREO) ? 2 : 1;
#else
  const std::size_t stride = 1;
#endif
  v.resize(n);
  if (bits == 16) {
    const auto* d = reinterpret_cast<const std::int16_t*>(s.data);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<float>(d[i * stride]) / 32768.0f;
  } else {
    const auto* d = reinterpret_cast<const std::int8_t*>(s.data);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<float>(d[i * stride]) / 128.0f;
  }
  return v;
}

void fill_wave(InstrumentArt::Entry& e, const std::vector<float>& vals) {
  const std::size_t n = vals.size();
  if (n <= 64) {
    for (float x : vals) e.wave.push_back(round2(x));
    return;
  }
  for (std::size_t k = 0; k < 64; ++k) e.wave.push_back(round2(vals[k * n / 64]));
  for (std::size_t k = 0; k < 32; ++k) {
    const std::size_t a = k * n / 32, b = (k + 1) * n / 32;
    float m = 0;
    for (std::size_t i = a; i < b; ++i) m = std::max(m, std::fabs(vals[i]));
    e.peaks.push_back(round2(m));
  }
}

double env_at(const std::vector<std::pair<int, int>>& e, double t) {
  for (std::size_t k = 0; k + 1 < e.size(); ++k) {
    if (t < e[k + 1].first) {
      const auto& a = e[k];
      const auto& b = e[k + 1];
      return a.second + (b.second - a.second) * (t - a.first) / std::max(1, b.first - a.first);
    }
  }
  return e.back().second;
}

}  // namespace

std::optional<std::vector<std::byte>> normaliseXmInstrumentHeaders(std::span<const std::byte> in) {
  constexpr std::size_t kSig = 17, kFixedHdr = 60;
  constexpr std::uint64_t kMaxInst = 256, kMaxPat = 256, kMaxSamples = 16, kMaxSampleHdr = 256;
  if (in.size() < kFixedHdr + 4 + 16 || std::memcmp(in.data(), "Extended Module: ", kSig) != 0)
    return std::nullopt;
  const std::uint64_t size = in.size();
  auto rd = [&](std::uint64_t off, int n) -> std::uint64_t {
    std::uint64_t v = 0;
    for (int i = n - 1; i >= 0; --i) v = (v << 8) | static_cast<std::uint8_t>(in[off + static_cast<std::uint64_t>(i)]);
    return v;
  };
  const std::uint64_t hsize = rd(kFixedHdr, 4);
  if (hsize < 20 || kFixedHdr + hsize > size) return std::nullopt;
  const std::uint64_t npat = rd(70, 2), ninst = rd(72, 2);
  if (npat > kMaxPat || ninst > kMaxInst) return std::nullopt;

  std::vector<std::byte> out;
  out.reserve(in.size() + ninst * 29);
  auto copy = [&](std::uint64_t from, std::uint64_t n) {
    out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(from),
               in.begin() + static_cast<std::ptrdiff_t>(from + n));
  };
  std::uint64_t pos = kFixedHdr + hsize;
  copy(0, pos);
  for (std::uint64_t p = 0; p < npat; ++p) {
    if (pos + 9 > size) return std::nullopt;
    const std::uint64_t hl = rd(pos, 4), packed = rd(pos + 7, 2);
    if (hl < 9 || hl > 1024 || pos + hl + packed > size) return std::nullopt;
    copy(pos, hl + packed);
    pos += hl + packed;
  }
  bool repaired = false;
  for (std::uint64_t i = 0; i < ninst; ++i) {
    if (pos + 4 > size) return std::nullopt;
    const std::uint64_t isz = rd(pos, 4);
    if (isz < 4 || isz > size - pos) return std::nullopt;
    if (isz < 29) {
      // Short header: nothing but (part of) the name, no samples.
      std::byte hdr[29] = {};
      hdr[0] = std::byte{29};
      for (std::uint64_t k = 4; k < isz; ++k) hdr[k] = in[pos + k];
      hdr[27] = hdr[28] = std::byte{0};  // number of samples: none
      out.insert(out.end(), hdr, hdr + 29);
      pos += isz;
      repaired = true;
      continue;
    }
    if (pos + 29 > size) return std::nullopt;
    const std::uint64_t nsm = rd(pos + 27, 2);
    if (nsm > kMaxSamples) return std::nullopt;
    std::uint64_t total = isz;
    if (nsm > 0) {
      // The sample header size field sits at +29..+32 and must lie inside the instrument header.
      if (isz < 33) return std::nullopt;
      const std::uint64_t shs = rd(pos + 29, 4);
      if (shs < 4 || shs > kMaxSampleHdr) return std::nullopt;
      const std::uint64_t hdrs = pos + isz;
      if (hdrs + nsm * shs > size) return std::nullopt;
      total += nsm * shs;
      for (std::uint64_t k = 0; k < nsm; ++k) {
        total += rd(hdrs + k * shs, 4);
        if (pos + total > size) return std::nullopt;
      }
    }
    copy(pos, total);
    pos += total;
  }
  if (!repaired) return std::nullopt;
  if (pos < size) copy(pos, size - pos);
  return out;
}

std::shared_ptr<const InstrumentArt> extract_instrument_art(std::span<const std::byte> file) {
  auto art = std::make_shared<InstrumentArt>();
  if (file.empty()) return art;
  xmp_context ctx = xmp_create_context();
  if (ctx == nullptr) return art;
  std::optional<std::vector<std::byte>> fixed;
  bool loaded = xmp_load_module_from_memory(ctx, file.data(), static_cast<long>(file.size())) == 0;
  if (!loaded && file.size() >= 17 && std::memcmp(file.data(), "Extended Module: ", 17) == 0) {
    // libxmp rejects XMs with instrument headers shorter than 29 bytes; retry once on a padded copy.
    fixed = normaliseXmInstrumentHeaders(file);
    if (fixed) loaded = xmp_load_module_from_memory(ctx, fixed->data(), static_cast<long>(fixed->size())) == 0;
  }
  if (loaded) {
    xmp_module_info mi{};
    xmp_get_module_info(ctx, &mi);
    const xmp_module* mod = mi.mod;
    if (mod != nullptr && mod->xxi != nullptr) {
      const int ninst = std::max(0, mod->ins);
      art->inst.resize(static_cast<std::size_t>(ninst));
      for (int i = 0; i < ninst; ++i) {
        const xmp_instrument& xi = mod->xxi[i];
        InstrumentArt::Entry& e = art->inst[static_cast<std::size_t>(i)];
        if (xi.nsm <= 0 || xi.sub == nullptr) continue;
        const int sid = xi.sub[0].sid;
        if (sid < 0 || sid >= mod->smp || mod->xxs == nullptr) continue;
        const xmp_sample& s = mod->xxs[sid];
        // No sample data (S3M AdLib patches, unloadable samples): keep the compact row.
        if (s.data == nullptr || s.len <= 0) continue;
        e.has_art = true;
        e.sample_name = trim(s.name);
        if (e.sample_name.empty()) e.sample_name = trim(xi.name);  // MOD/S3M keep names on the instrument
        e.loop = (s.flg & XMP_SAMPLE_LOOP) != 0;
        e.frames = std::max(0, s.len);
        e.bits = (s.flg & XMP_SAMPLE_16BIT) ? 16 : 8;
        e.bytes = static_cast<std::size_t>(e.frames) * static_cast<std::size_t>(e.bits / 8);
        fill_wave(e, read_values(s, e.bits));
        if ((xi.aei.flg & XMP_ENVELOPE_ON) && xi.aei.npt > 0) {
          const int npt = std::min<int>(xi.aei.npt, XMP_MAX_ENV_POINTS);
          for (int k = 0; k < npt; ++k) e.env.emplace_back(xi.aei.data[2 * k], xi.aei.data[2 * k + 1]);
        }
      }
    }
    xmp_release_module(ctx);
  }
  xmp_free_context(ctx);
  return art;
}

std::u32string wave_glyphs(const InstrumentArt::Entry& e, int n) {
  std::u32string out;
  if (n <= 0) return out;
  std::vector<float> abs_wave;
  const std::vector<float>* src = e.loop ? &e.wave : &e.peaks;
  if (!e.loop && e.peaks.empty()) {
    for (float x : e.wave) abs_wave.push_back(std::fabs(x));
    src = &abs_wave;
  }
  for (int k = 0; k < n; ++k) {
    double v = 0;
    if (!src->empty()) v = (*src)[static_cast<std::size_t>(k) * src->size() / static_cast<std::size_t>(n)];
    out.push_back(spark(e.loop ? (v + 1.0) / 2.0 : v));
  }
  return out;
}

std::u32string env_glyphs(const InstrumentArt::Entry& e, int n) {
  if (n <= 0) return {};
  if (e.env.empty()) return std::u32string(static_cast<std::size_t>(n), U'─');
  const double end = e.env.back().first != 0 ? e.env.back().first : 1;
  std::u32string out;
  for (int k = 0; k < n; ++k) {
    const double t = n > 1 ? k * end / (n - 1) : 0.0;
    out.push_back(spark(env_at(e.env, t) / 64.0));
  }
  return out;
}

std::string bits_label(const InstrumentArt& art) {
  bool b8 = false, b16 = false;
  for (const auto& e : art.inst) {
    if (!e.has_art) continue;
    (e.bits == 16 ? b16 : b8) = true;
  }
  if (b8 && b16) return "mixed";
  return b16 ? "16-bit" : "8-bit";
}

std::size_t total_bytes(const InstrumentArt& art) {
  std::size_t t = 0;
  for (const auto& e : art.inst)
    if (e.has_art) t += e.bytes;
  return t;
}

std::string kb_label(std::size_t bytes) {
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.1f KB", static_cast<double>(bytes) / 1024.0);
  return buf;
}

}  // namespace modconductor
