#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kTime, kFeedback, kMix };

const EffectInfo& echo_info() {
  static const EffectInfo info{"echo",
                               "builtin",
                               "Echo",
                               {
                                   {"time", "time", "ms", 10.0f, 1000.0f, 250.0f, 1.0f},
                                   {"feedback", "feedback", "%", 0.0f, 95.0f, 40.0f, 1.0f},
                                   {"mix", "mix", "%", 0.0f, 100.0f, 30.0f, 1.0f},
                               }};
  return info;
}

class Echo final : public Effect {
 public:
  Echo() : Effect(echo_info()) {}
  const EffectInfo& info() const override { return echo_info(); }

  void prepare(int sample_rate, int) override {
    sample_rate_ = sample_rate;
    delay_.prepare(fx::to_frames(echo_info().params[kTime].max, sample_rate));
  }
  void reset() noexcept override { delay_.clear(); }

  void process(float* lr, std::size_t frames) noexcept override {
    const std::size_t delay = fx::to_frames(param(kTime), sample_rate_);
    const float feedback = fx::from_percent(param(kFeedback));
    const float mix = fx::from_percent(param(kMix));
    for (std::size_t i = 0; i < frames; ++i, lr += 2) {
      const float* d = delay_.at(delay);
      const float dl = d[0], dr = d[1];
      delay_.push(fx::flush(fx::clip(lr[0] + dl * feedback)), fx::flush(fx::clip(lr[1] + dr * feedback)));
      lr[0] = fx::clip(lr[0] * (1.0f - mix) + dl * mix);
      lr[1] = fx::clip(lr[1] * (1.0f - mix) + dr * mix);
    }
  }

 private:
  int sample_rate_ = 48000;
  fx::StereoDelay delay_;
};

}  // namespace

std::unique_ptr<Effect> make_echo() { return std::make_unique<Echo>(); }

}  // namespace modconductor
