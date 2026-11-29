#include "core/effect_text.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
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
bool vol_slide_up(FxFamily family, int mem) {
  const int hi = mem >> 4, lo = mem & 15;
  if (family == FxFamily::ModXm) return hi != 0;
  if (lo == 0) return true;
  if (hi == 0) return false;
  if (lo == 15) return true;
  if (hi == 15) return false;
  return hi != 0;
}

}  // namespace

std::size_t describe_into(FxFamily family, char fx, std::uint8_t param, FxMemory& mem, char* buf,
                          std::size_t cap) {
  if (cap == 0) return 0;
  const auto put = [&](int n) {
    return n < 0 ? std::size_t{0} : std::min(static_cast<std::size_t>(n), cap - 1);
  };
  const FxKind kind = classify(family, fx, param);
  switch (kind) {
    case FxKind::PortaUp:
    case FxKind::PortaDown:
      if (param != 0) mem.porta = param;
      return put(std::snprintf(buf, cap, "%s%d", kind == FxKind::PortaUp ? "porta up " : "porta down ",
                               mem.porta));
    case FxKind::Pan: {
      int p = param;
      // The family API cannot tell S3M from IT; both are read as the full 00..FF range
      // with 0x80 as centre (IT's X; S3M's 00..80 therefore reads as left to centre).
      const char* side = p < 120 ? "L " : p > 136 ? "R " : "C ";
      const long pct = std::lround(std::abs(p - 128) / 1.28);
      return put(std::snprintf(buf, cap, "pan %s%ld%%", side, pct));
    }
    case FxKind::VolSlide: {
      if (param != 0) mem.vol_slide = param;
      const bool up = vol_slide_up(family, mem.vol_slide);
      return put(std::snprintf(buf, cap, "vol slide %s%d", up ? "up " : "down ",
                               up ? mem.vol_slide >> 4 : mem.vol_slide & 15));
    }
    case FxKind::SetVol: return put(std::snprintf(buf, cap, "set vol %d", param));
    case FxKind::PatternBreak: return put(std::snprintf(buf, cap, "pattern break"));
    case FxKind::Speed:
    case FxKind::Tempo: return put(std::snprintf(buf, cap, "speed/tempo"));
    case FxKind::GlobalVolSlide: return put(std::snprintf(buf, cap, "global vol slide"));
    case FxKind::PositionJump:
    case FxKind::Other: break;
  }
  return put(std::snprintf(buf, cap, "fx %c", fx));
}

std::string describe(FxFamily family, char fx, std::uint8_t param, FxMemory& mem) {
  char buf[32];
  const std::size_t n = describe_into(family, fx, param, mem, buf, sizeof buf);
  return std::string(buf, n);
}

}  // namespace modconductor
