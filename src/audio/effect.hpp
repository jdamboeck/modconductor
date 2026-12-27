#pragma once

// Effect: the replaceable effect interface. Implementations are created through
// EffectRegistry and run in a ChainSpec.
//
// Threads: construct, prepare() and destroy off the audio thread. process() and
// reset() run on the audio thread: no allocation, locks, exceptions or I/O.
// set_param() may be called from any thread while process() runs.
//
// Only plain floats and ints cross the interface and parameters are addressed by
// index, so a C-ABI wrapper can be added later.
//
// Differs from the interface block in docs/plan/modconductor.md: set_param() is
// not virtual, param() reads the value back, and reset() and process() are
// noexcept.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace modconductor {

struct ParamSpec {
  std::string id, label, unit;  // `id` is persisted: never rename it
  float min, max, def;
  float step;  // editor granularity in `unit`; 0 = continuous
};

struct EffectInfo {
  std::string id, impl, name;
  std::vector<ParamSpec> params;
};

class Effect {
 public:
  virtual ~Effect() = default;
  Effect(const Effect&) = delete;
  Effect& operator=(const Effect&) = delete;

  virtual const EffectInfo& info() const = 0;

  // Allocates every buffer, sized for the maximum parameter values, and clears
  // the state. Must be called before process(); may be called again.
  virtual void prepare(int sample_rate, int max_frames) = 0;
  virtual void reset() noexcept = 0;
  // In place, frames <= max_frames.
  virtual void process(float* interleaved_lr, std::size_t frames) noexcept = 0;

  // Parameter `idx` of info().params, clamped to [min, max]. An index out of
  // range and NaN are ignored. Not virtual: the values live only in the atomics
  // below, so an effect cannot keep plain fields that the UI thread writes.
  void set_param(int idx, float v) noexcept {
    if (idx < 0 || idx >= param_count_ || std::isnan(v)) return;
    Param& p = params_[static_cast<std::size_t>(idx)];
    p.value.store(std::clamp(v, p.min, p.max), std::memory_order_relaxed);
  }

  // The current value (0 for an index out of range). process() reads each
  // parameter exactly once per block, into a local.
  float param(int idx) const noexcept {
    if (idx < 0 || idx >= param_count_) return 0.0f;
    return params_[static_cast<std::size_t>(idx)].value.load(std::memory_order_relaxed);
  }

 protected:
  // `info` is what info() returns; the parameters start at their defaults.
  explicit Effect(const EffectInfo& info)
      : param_count_(static_cast<int>(info.params.size())), params_(std::make_unique<Param[]>(info.params.size())) {
    for (std::size_t i = 0; i < info.params.size(); ++i) {
      params_[i].min = info.params[i].min;
      params_[i].max = info.params[i].max;
      params_[i].value.store(info.params[i].def, std::memory_order_relaxed);
    }
  }

 private:
  struct Param {
    std::atomic<float> value{0.0f};
    float min = 0.0f, max = 0.0f;  // fixed after construction
  };
  static_assert(std::atomic<float>::is_always_lock_free);

  int param_count_;
  std::unique_ptr<Param[]> params_;
};

}  // namespace modconductor
