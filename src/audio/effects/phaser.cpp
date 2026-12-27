#include <array>

#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kRate, kFeedback, kMix };

const EffectInfo& phaser_info() {
  static const EffectInfo info{"phaser",
                               "builtin",
                               "Phaser",
                               {
                                   {"rate", "rate", "Hz", 0.05f, 5.0f, 0.4f, 0.01f},
                                   {"feedback", "feedback", "%", 0.0f, 95.0f, 70.0f, 1.0f},
                                   {"mix", "mix", "%", 0.0f, 100.0f, 50.0f, 1.0f},
                               }};
  return info;
}

// Four swept first-order stages. As in the original, "feedback" adds more of the
// phased signal to the output; it does not run back into the stages.
class Phaser final : public Effect {
 public:
  Phaser() : Effect(phaser_info()) {}
  const EffectInfo& info() const override { return phaser_info(); }

  void prepare(int sample_rate, int) override {
    sample_rate_ = sample_rate;
    reset();
  }
  void reset() noexcept override {
    state_ = {};
    lfo_ = {};
  }

  void process(float* lr, std::size_t frames) noexcept override {
    const float increment = fx::Lfo::increment(param(kRate), sample_rate_);
    const float feedback = fx::from_percent(param(kFeedback));
    const float mix = fx::from_percent(param(kMix));
    for (std::size_t i = 0; i < frames; ++i) {
      const float coeff = 0.3f + (lfo_.next(increment) * 0.5f + 0.5f) * 0.5f;
      for (std::size_t c = 0; c < 2; ++c) {
        float& s = lr[i * 2 + c];
        float out = s;
        for (float& z : state_[c]) {
          const float in = out;
          out = -in + z;
          z = fx::flush(in + out * coeff);
        }
        s = fx::clip(s * (1.0f - mix) + out * mix + out * feedback * 0.3f);
      }
    }
  }

 private:
  int sample_rate_ = 48000;
  std::array<std::array<float, 4>, 2> state_{};  // [channel][stage]
  fx::Lfo lfo_;
};

}  // namespace

std::unique_ptr<Effect> make_phaser() { return std::make_unique<Phaser>(); }

}  // namespace modconductor
