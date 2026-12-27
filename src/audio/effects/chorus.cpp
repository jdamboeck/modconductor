#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kRate, kDepth, kMix };

constexpr float kBaseMs = 20.0f;

const EffectInfo& chorus_info() {
  static const EffectInfo info{"chorus",
                               "builtin",
                               "Chorus",
                               {
                                   {"rate", "rate", "Hz", 0.05f, 5.0f, 0.7f, 0.01f},
                                   {"depth", "depth", "ms", 0.0f, 10.0f, 2.0f, 0.1f},
                                   {"mix", "mix", "%", 0.0f, 100.0f, 40.0f, 1.0f},
                               }};
  return info;
}

// Two voices; the second runs at 11/7 of the rate (0.7 and 1.1 Hz originally).
class Chorus final : public Effect {
 public:
  Chorus() : Effect(chorus_info()) {}
  const EffectInfo& info() const override { return chorus_info(); }

  void prepare(int sample_rate, int) override {
    sample_rate_ = sample_rate;
    base_ = fx::to_frames(kBaseMs, sample_rate);
    delay_.prepare(base_ + fx::to_frames(chorus_info().params[kDepth].max, sample_rate) + 1);
    lfo1_ = lfo2_ = {};
  }
  void reset() noexcept override {
    delay_.clear();
    lfo1_ = lfo2_ = {};
  }

  void process(float* lr, std::size_t frames) noexcept override {
    const float rate = param(kRate);
    const float inc1 = fx::Lfo::increment(rate, sample_rate_);
    const float inc2 = fx::Lfo::increment(rate * 11.0f / 7.0f, sample_rate_);
    const float depth = fx::from_ms(param(kDepth));
    const float mix = fx::from_percent(param(kMix));
    const float sr = static_cast<float>(sample_rate_);
    for (std::size_t i = 0; i < frames; ++i, lr += 2) {
      const float lfo1 = lfo1_.next(inc1);
      const float lfo2 = lfo2_.next(inc2);
      const float* v1 = delay_.at(base_ + static_cast<std::size_t>((lfo1 * 0.5f + 0.5f) * depth * sr));
      const float* v2 = delay_.at(base_ + static_cast<std::size_t>((lfo2 * 0.5f + 0.5f) * depth * sr));
      const float wl = (v1[0] + v2[0]) * 0.5f;
      const float wr = (v1[1] + v2[1]) * 0.5f;
      delay_.push(lr[0], lr[1]);
      lr[0] = fx::clip(lr[0] * (1.0f - mix) + wl * mix);
      lr[1] = fx::clip(lr[1] * (1.0f - mix) + wr * mix);
    }
  }

 private:
  int sample_rate_ = 48000;
  std::size_t base_ = 0;
  fx::StereoDelay delay_;
  fx::Lfo lfo1_, lfo2_;
};

}  // namespace

std::unique_ptr<Effect> make_chorus() { return std::make_unique<Chorus>(); }

}  // namespace modconductor
