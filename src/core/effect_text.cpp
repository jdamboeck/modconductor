#include "core/effect_text.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace modconductor {

FxFamily family_from_type(std::string_view type) {
  std::string t(type);
  std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return std::tolower(c); });
  if (t == "s3m" || t == "it" || t == "mptm") return FxFamily::S3mIt;
  return FxFamily::ModXm;
}

FxKind classify(FxFamily family, char fx, std::uint8_t param) {
  fx = static_cast<char>(std::toupper(static_cast<unsigned char>(fx)));
  if (family == FxFamily::ModXm) {
    switch (fx) {
      case '1': return FxKind::PortaUp;
      case '2': return FxKind::PortaDown;
      case '8': return FxKind::Pan;
      case 'A': return FxKind::VolSlide;
      case 'C': return FxKind::SetVol;
      case 'D': return FxKind::PatternBreak;
      case 'B': return FxKind::PositionJump;
      case 'F': return param < 32 ? FxKind::Speed : FxKind::Tempo;
      case 'H': return FxKind::GlobalVolSlide;
      default: return FxKind::Other;
    }
  }
  switch (fx) {
    case 'F': return FxKind::PortaUp;
    case 'E': return FxKind::PortaDown;
    case 'X': return FxKind::Pan;
    case 'D': return FxKind::VolSlide;
    case 'C': return FxKind::PatternBreak;
    case 'B': return FxKind::PositionJump;
    case 'A': return FxKind::Speed;
    case 'T': return FxKind::Tempo;
    case 'W': return FxKind::GlobalVolSlide;
    default: return FxKind::Other;
  }
}

namespace {

// Memory nibbles -> "up X" / "down Y". MOD/XM: high nibble wins. S3M/IT:
// Dx0 up, D0y down, and the fine forms DxF (up) / DFy (down) by their nibble.
std::string vol_slide_text(FxFamily family, int mem) {
  const int hi = mem >> 4, lo = mem & 15;
  bool up;
  if (family == FxFamily::ModXm) {
    up = hi != 0;
  } else if (lo == 0) {
    up = true;
  } else if (hi == 0) {
    up = false;
  } else if (lo == 15) {
    up = true;
  } else if (hi == 15) {
    up = false;
  } else {
    up = hi != 0;
  }
  return std::string("vol slide ") + (up ? "up " : "down ") + std::to_string(up ? hi : lo);
}

}  // namespace

std::string describe(FxFamily family, char fx, std::uint8_t param, FxMemory& mem) {
  const FxKind kind = classify(family, fx, param);
  switch (kind) {
    case FxKind::PortaUp:
    case FxKind::PortaDown:
      if (param != 0) mem.porta = param;
      return std::string(kind == FxKind::PortaUp ? "porta up " : "porta down ") +
             std::to_string(mem.porta);
    case FxKind::Pan: {
      int p = param;
      // The family API cannot tell S3M from IT; both are read as the full 00..FF range
      // with 0x80 as centre (IT's X; S3M's 00..80 therefore reads as left to centre).
      const char* side = p < 120 ? "L " : p > 136 ? "R " : "C ";
      const long pct = std::lround(std::abs(p - 128) / 1.28);
      return std::string("pan ") + side + std::to_string(pct) + "%";
    }
    case FxKind::VolSlide:
      if (param != 0) mem.vol_slide = param;
      return vol_slide_text(family, mem.vol_slide);
    case FxKind::SetVol: return "set vol " + std::to_string(param);
    case FxKind::PatternBreak: return "pattern break";
    case FxKind::Speed:
    case FxKind::Tempo: return "speed/tempo";
    case FxKind::GlobalVolSlide: return "global vol slide";
    case FxKind::PositionJump:
    case FxKind::Other: break;
  }
  return std::string("fx ") + fx;
}

}  // namespace modconductor
