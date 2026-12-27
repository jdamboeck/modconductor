#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kRate, kDepth, kFeedback, kMix };

constexpr float kBaseMs = 2.0f;

const EffectInfo& flanger_info() {
  static const EffectInfo info{"flanger",
                               "builtin",
                               "Flanger",
                               {
                                   {"rate", "rate", "Hz", 0.05f, 5.0f, 0.5f, 0.01f},
                                   {"depth", "depth", "ms", 0.0f, 10.0f, 3.0f, 0.1f},
                                   {"feedback", "feedback", "%", 0.0f, 95.0f, 60.0f, 1.0f},
                                   {"mix", "mix", "%", 0.0f, 100.0f, 50.0f, 1.0f},
                               }};
  return info;
}

class Flanger final : public Effect {
 public:
  Flanger() : Effect(flanger_info()) {}
  const EffectInfo& info() const override { return flanger_info(); }

  void prepare(int sample_rate, int) override {
    sample_rate_ = sample_rate;
    base_ = fx::to_frames(kBaseMs, sample_rate);
    delay_.prepare(base_ + fx::to_frames(flanger_info().params[kDepth].max, sample_rate) + 1);
    lfo_ = {};
  }
  void reset() noexcept override {
    delay_.clear();
    lfo_ = {};
  }

  void process(float* lr, std::size_t frames) noexcept override {
    const float increment = fx::Lfo::increment(param(kRate), sample_rate_);
    const float depth = fx::from_ms(param(kDepth));
    const float feedback = fx::from_percent(param(kFeedback));
    const float mix = fx::from_percent(param(kMix));
    const float sr = static_cast<float>(sample_rate_);
    for (std::size_t i = 0; i < frames; ++i, lr += 2) {
      const float lfo = lfo_.next(increment);
      const float* d = delay_.at(base_ + static_cast<std::size_t>((lfo * 0.5f + 0.5f) * depth * sr));
      const float dl = d[0], dr = d[1];
      delay_.push(fx::flush(lr[0] + dl * feedback), fx::flush(lr[1] + dr * feedback));
      lr[0] = fx::clip(lr[0] * (1.0f - mix) + dl * mix);
      lr[1] = fx::clip(lr[1] * (1.0f - mix) + dr * mix);
    }
  }

 private:
  int sample_rate_ = 48000;
  std::size_t base_ = 0;
  fx::StereoDelay delay_;
  fx::Lfo lfo_;
};

}  // namespace

std::unique_ptr<Effect> make_flanger() { return std::make_unique<Flanger>(); }

}  // namespace modconductor
