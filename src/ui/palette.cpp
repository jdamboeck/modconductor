// xterm-256 fallback for the palette. See palette.hpp.

#include "ui/palette.hpp"

#include <array>
#include <limits>

namespace modconductor::ui {
namespace {

constexpr std::array<std::uint8_t, 6> kCube = {0, 95, 135, 175, 215, 255};

// "Redmean" weighting, so the blue-tinted darks compare sensibly. Integer
// arithmetic keeps ties deterministic.
long distance(Rgb a, Rgb b) {
  const long rmean = (static_cast<long>(a.r) + b.r) / 2;
  const long dr = static_cast<long>(a.r) - b.r;
  const long dg = static_cast<long>(a.g) - b.g;
  const long db = static_cast<long>(a.b) - b.b;
  return (((512 + rmean) * dr * dr) >> 8) + 4 * dg * dg + (((767 - rmean) * db * db) >> 8);
}

}  // namespace

Rgb xterm256Rgb(std::uint8_t i) {
  static constexpr std::array<Rgb, 16> kSystem = {
      rgb(0x000000), rgb(0x800000), rgb(0x008000), rgb(0x808000), rgb(0x000080), rgb(0x800080),
      rgb(0x008080), rgb(0xc0c0c0), rgb(0x808080), rgb(0xff0000), rgb(0x00ff00), rgb(0xffff00),
      rgb(0x0000ff), rgb(0xff00ff), rgb(0x00ffff), rgb(0xffffff)};
  if (i < 16) return kSystem[i];
  if (i >= 232) {
    const auto v = static_cast<std::uint8_t>(8 + 10 * (i - 232));
    return Rgb{v, v, v};
  }
  const int n = i - 16;
  return Rgb{kCube[static_cast<std::size_t>(n / 36)], kCube[static_cast<std::size_t>((n / 6) % 6)],
             kCube[static_cast<std::size_t>(n % 6)]};
}

std::uint8_t xterm256(Rgb c) {
  for (const TokenIndex& t : kTokenIndex256)
    if (t.color == c) return t.index;
  long best = std::numeric_limits<long>::max();
  int bestIndex = 16;
  for (int i = 16; i < 256; ++i) {
    const long d = distance(c, xterm256Rgb(static_cast<std::uint8_t>(i)));
    if (d < best) {
      best = d;
      bestIndex = i;
    }
  }
  return static_cast<std::uint8_t>(bestIndex);
}

std::uint8_t xterm256Cached(Rgb c) {
  // Direct-mapped; mix() quantises to 1/20, so few distinct colours occur.
  struct Entry {
    std::uint32_t key = 0xFFFFFFFFu;
    std::uint8_t index = 0;
  };
  thread_local std::array<Entry, 1024> cache;
  const std::uint32_t key =
      (static_cast<std::uint32_t>(c.r) << 16) | (static_cast<std::uint32_t>(c.g) << 8) | c.b;
  Entry& e = cache[(key * 2654435761u) >> 22];  // top 10 bits
  if (e.key != key) {
    e.key = key;
    e.index = xterm256(c);
  }
  return e.index;
}

}  // namespace modconductor::ui
