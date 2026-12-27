#include <array>

#include "audio/effects/builtin.hpp"

namespace modconductor {
namespace {

enum { kMix, kDecay };

constexpr std::array<float, 4> kTapsMs = {29.0f, 37.0f, 41.0f, 43.0f};

const EffectInfo& reverb_info() {
  static const EffectInfo info{"reverb",
                               "builtin",
                               "Reverb",
                               {
                                   {"mix", "mix", "%", 0.0f, 100.0f, 35.0f, 1.0f},
                                   // Below 100 %, where the feedback would no longer die away.
                                   {"decay", "decay", "%", 0.0f, 95.0f, 50.0f, 1.0f},
                               }};
  return info;
}

// Four fixed taps on one delay line, whose average is fed back.
class Reverb final : public Effect {
 public:
  Reverb() : Effect(reverb_info()) {}
  const EffectInfo& info() const override { return reverb_info(); }

  void prepare(int sample_rate, int) override {
    for (std::size_t t = 0; t < kTapsMs.size(); ++t) taps_[t] = fx::to_frames(kTapsMs[t], sample_rate);
    delay_.prepare(taps_.back());
  }
  void reset() noexcept override { delay_.clear(); }

  void process(float* lr, std::size_t frames) noexcept override {
    const float mix = fx::from_percent(param(kMix));
    const float decay = fx::from_percent(param(kDecay));
    for (std::size_t i = 0; i < frames; ++i, lr += 2) {
      float wl = 0.0f, wr = 0.0f;
      for (const std::size_t tap : taps_) {
        const float* d = delay_.at(tap);
        wl += d[0] * decay;
        wr += d[1] * decay;
      }
      wl *= 0.25f;
      wr *= 0.25f;
      delay_.push(fx::flush(lr[0] + wl * decay), fx::flush(lr[1] + wr * decay));
      lr[0] = fx::clip(lr[0] * (1.0f - mix) + wl * mix);
      lr[1] = fx::clip(lr[1] * (1.0f - mix) + wr * mix);
    }
  }

 private:
  std::array<std::size_t, kTapsMs.size()> taps_{};
  fx::StereoDelay delay_;
};

}  // namespace

std::unique_ptr<Effect> make_reverb() { return std::make_unique<Reverb>(); }

}  // namespace modconductor
