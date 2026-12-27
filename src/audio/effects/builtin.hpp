#pragma once

// The built-in effects (impl "builtin"), ported from the original player. At
// default parameters and 48 kHz they reproduce its output, including the clip to
// [-1, 1] after each effect.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numbers>
#include <vector>

#include "audio/effect.hpp"
#include "audio/effect_registry.hpp"

namespace modconductor {

// Explicit, because static initialisers are dropped when linking statically.
void register_builtin_effects(EffectRegistry& registry);

std::unique_ptr<Effect> make_bass_boost();
std::unique_ptr<Effect> make_echo();
std::unique_ptr<Effect> make_reverb();
std::unique_ptr<Effect> make_flanger();
std::unique_ptr<Effect> make_phaser();
std::unique_ptr<Effect> make_chorus();

// Shared by the built-in implementations.
namespace fx {

inline constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

inline float clip(float v) noexcept { return std::clamp(v, -1.0f, 1.0f); }

// Parameters are in % and ms, the arithmetic is in fractions and seconds. The
// divisions round to the same floats as the original literals (30 % -> 0.3f).
inline float from_percent(float v) noexcept { return v / 100.0f; }
inline float from_ms(float v) noexcept { return v / 1000.0f; }

// For values that recirculate: in silence they would decay into subnormals, which
// are slow to compute with and never reach zero on their own.
inline float flush(float v) noexcept { return std::fabs(v) < 1e-15f ? 0.0f : v; }

inline std::size_t to_frames(float ms, int sample_rate) noexcept {
  return static_cast<std::size_t>(std::lround(static_cast<double>(ms) * sample_rate / 1000.0));
}

// Sine LFO, one step per frame. The increment and the wrap are computed in double
// and then rounded, as in the original: in float the phase would drift from it
// after a few seconds.
struct Lfo {
  float phase = 0.0f;
  float next(float increment) noexcept {
    const float v = std::sin(phase);
    phase += increment;
    if (phase >= kTwoPiD) phase = static_cast<float>(phase - kTwoPiD);
    return v;
  }
  static float increment(float hz, int sample_rate) noexcept {
    return static_cast<float>(kTwoPiD * hz / sample_rate);
  }

 private:
  static constexpr double kTwoPiD = 2.0 * std::numbers::pi;
};

// Stereo ring buffer. Per frame: read with at(), then push() once.
class StereoDelay {
 public:
  void prepare(std::size_t max_delay) {
    size_ = std::max<std::size_t>(max_delay, 1) + 1;
    buf_.assign(size_ * 2, 0.0f);
    pos_ = 0;
  }
  void clear() noexcept {
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    pos_ = 0;
  }
  // The {left, right} pushed `delay` frames ago; clamped to 1..max_delay.
  const float* at(std::size_t delay) const noexcept {
    delay = std::clamp<std::size_t>(delay, 1, size_ - 1);
    return &buf_[(pos_ >= delay ? pos_ - delay : pos_ + size_ - delay) * 2];
  }
  void push(float left, float right) noexcept {
    buf_[pos_ * 2] = left;
    buf_[pos_ * 2 + 1] = right;
    if (++pos_ == size_) pos_ = 0;
  }

 private:
  std::vector<float> buf_ = std::vector<float>(4, 0.0f);
  std::size_t size_ = 2;
  std::size_t pos_ = 0;
};

}  // namespace fx
}  // namespace modconductor
