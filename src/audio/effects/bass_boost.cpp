#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kGain, kCutoff };

const EffectInfo& bass_boost_info() {
  static const EffectInfo info{
      "bass_boost",
      "builtin",
      "Bass boost",
      {
          {"gain", "gain", "%", 100.0f, 300.0f, 180.0f, 1.0f},
          // The default gives the original filter coefficient, 0.15, at 48 kHz.
          {"cutoff", "cutoff", "Hz", 40.0f, 2000.0f, 1241.553f, 1.0f},
      }};
  return info;
}

// One-pole low-pass, added to the dry signal.
class BassBoost final : public Effect {
 public:
  BassBoost() : Effect(bass_boost_info()) {}
  const EffectInfo& info() const override { return bass_boost_info(); }

  void prepare(int sample_rate, int) override {
    sample_rate_ = sample_rate;
    reset();
  }
  void reset() noexcept override { low_[0] = low_[1] = 0.0f; }

  void process(float* lr, std::size_t frames) noexcept override {
    const float gain = fx::from_percent(param(kGain));
    const float alpha = 1.0f - std::exp(-fx::kTwoPi * param(kCutoff) / static_cast<float>(sample_rate_));
    for (std::size_t i = 0; i < frames; ++i) {
      for (std::size_t c = 0; c < 2; ++c) {
        float& s = lr[i * 2 + c];
        low_[c] = fx::flush(low_[c] + alpha * (s - low_[c]));
        s = fx::clip(low_[c] * gain + s * (1.0f - gain * 0.5f));
      }
    }
  }

 private:
  int sample_rate_ = 48000;
  float low_[2] = {};
};

}  // namespace

std::unique_ptr<Effect> make_bass_boost() { return std::make_unique<BassBoost>(); }

}  // namespace modconductor
