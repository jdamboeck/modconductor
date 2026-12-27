#pragma once

// AudioProcessor: an in-place stereo processor run by the audio thread. It lets
// core (the Player, later the AudioGraph) run effect chains without depending on
// modconductor_audio, which implements it (ChainSpec).

#include <cstddef>

namespace modconductor {

struct AudioProcessor {
  virtual ~AudioProcessor() = default;
  // `lr` holds `frames` interleaved stereo frames. No allocation, locks or I/O.
  virtual void process(float* lr, std::size_t frames) noexcept = 0;
  // Clears the internal state (delay lines, filters). Same rules as process().
  virtual void reset() noexcept = 0;
};

}  // namespace modconductor
