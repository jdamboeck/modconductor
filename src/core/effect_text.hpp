#pragma once

// Effect classification and log wording, ported from FXNAME and the
// description rules in rowStart (docs/design/reference/engine.js).
// Effects are identified by the formatted effect character of the module's
// own format family, never by libopenmpt's internal effect numbers.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace modconductor {

enum class FxFamily { ModXm, S3mIt };

enum class FxKind {
  PortaUp,
  PortaDown,
  Pan,
  VolSlide,
  SetVol,
  PatternBreak,
  PositionJump,
  Speed,
  Tempo,
  GlobalVolSlide,
  Other,
};

// Per-channel effect memory, updated by describe().
struct FxMemory {
  std::uint8_t vol_slide = 0, porta = 0;
};

// mod, xm -> ModXm; s3m, it, mptm -> S3mIt. Other types fall back to ModXm;
// build_song_info refines that guess from the pattern data.
FxFamily family_from_type(std::string_view type);

// fx is the formatted effect character ('.' or ' ' for none).
FxKind classify(FxFamily family, char fx, std::uint8_t param);

// Log wording, e.g. "porta down 37", "vol slide down 6", "pan R 38%".
// Updates mem when param != 0 (vol slide and, shared by up/down, porta).
std::string describe(FxFamily family, char fx, std::uint8_t param, FxMemory& mem);

// Same wording and memory update as describe(), written into buf without
// allocating. Returns the length written (truncated to cap; no terminator).
// 32 bytes always suffice.
std::size_t describe_into(FxFamily family, char fx, std::uint8_t param, FxMemory& mem, char* buf,
                          std::size_t cap);

}  // namespace modconductor
