#pragma once

// Palette tokens and colour mixing (SPEC "Palette"; reference PAL, ICOL, mix, fade
// in docs/design/reference/engine.js). No FTXUI here.

#include <array>
#include <cstddef>
#include <cstdint>

namespace modconductor::ui {

struct Rgb {
  std::uint8_t r = 0, g = 0, b = 0;
  constexpr bool operator==(const Rgb&) const = default;
};

constexpr Rgb rgb(std::uint32_t hex) {
  return Rgb{static_cast<std::uint8_t>((hex >> 16) & 255), static_cast<std::uint8_t>((hex >> 8) & 255),
             static_cast<std::uint8_t>(hex & 255)};
}

namespace pal {
inline constexpr Rgb bg = rgb(0x0B0C12);
inline constexpr Rgb fg = rgb(0xD6D8E4);
inline constexpr Rgb hi = rgb(0xF4F5FA);
inline constexpr Rgb dim = rgb(0x8A8FA6);
inline constexpr Rgb faint = rgb(0x3A3F58);
inline constexpr Rgb line = rgb(0x2A2E42);
inline constexpr Rgb acc = rgb(0x7FD6C2);
inline constexpr Rgb sel = rgb(0x1B1F2E);
inline constexpr Rgb head = rgb(0x12141D);
inline constexpr Rgb fav = rgb(0xE9C65C);
inline constexpr Rgb key = rgb(0xC9CCDA);
inline constexpr Rgb blk = rgb(0x232636);
inline constexpr Rgb warn = rgb(0xEE8A72);  // playback error chip (designer reply to brief 01)
}  // namespace pal

// ICOL[0] is dim; ICOL[1..8] are the instrument colours.
inline constexpr std::array<Rgb, 9> ICOL = {
    rgb(0x8A8FA6), rgb(0x7FD6C2), rgb(0xEE8A72), rgb(0xB49CF0), rgb(0x67C6EE),
    rgb(0xE9C65C), rgb(0x9FD27A), rgb(0xF07A9A), rgb(0xF0A85C)};

// Instrument n -> ICOL[(n-1)%8+1]; n <= 0 -> dim.
constexpr Rgb insColor(int n) { return n <= 0 ? ICOL[0] : ICOL[static_cast<std::size_t>((n - 1) % 8 + 1)]; }

// mix(a,b,t): t clamped to 0..1 and rounded to 1/20; each channel rounded like JS Math.round.
constexpr Rgb mix(Rgb a, Rgb b, double t) {
  if (!(t > 0.0)) t = 0.0;  // also catches NaN
  if (t > 1.0) t = 1.0;
  t = static_cast<int>(t * 20.0 + 0.5) / 20.0;
  auto ch = [t](std::uint8_t x, std::uint8_t y) {
    return static_cast<std::uint8_t>(static_cast<int>(x * (1.0 - t) + y * t + 0.5));
  };
  return Rgb{ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b)};
}

// fade(c, lev) = mix(bg, c, 0.25 + 0.75 * clamp(lev, 0, 1)).
constexpr Rgb fade(Rgb c, double lev) {
  if (!(lev > 0.0)) lev = 0.0;
  if (lev > 1.0) lev = 1.0;
  return mix(pal::bg, c, 0.25 + 0.75 * lev);
}

}  // namespace modconductor::ui
