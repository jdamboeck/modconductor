#pragma once

// Effect chains: ChainDesc is the plain data that gets persisted, ChainSpec the
// runtime chain that the audio thread runs through AudioProcessor.

#include <atomic>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/effect.hpp"
#include "audio/effect_registry.hpp"
#include "core/audio_processor.hpp"

namespace modconductor {

struct EffectDesc {
  std::string id;
  bool bypass = false;
  std::map<std::string, float> params;  // ParamSpec::id -> value
  bool operator==(const EffectDesc&) const = default;
};

struct ChainDesc {
  std::vector<EffectDesc> effects;  // in processing order
  bool operator==(const ChainDesc&) const = default;
};

// The slot list is fixed once the audio thread has the chain: adding, removing
// or reordering builds a new one. Bypass and parameters may change at any time.
class ChainSpec final : public AudioProcessor {
 public:
  ChainSpec(int sample_rate, int max_frames);

  // Prepares `effect` and appends it (nullptr is ignored). Only before the chain
  // is handed to the audio thread.
  void append(std::unique_ptr<Effect> effect, bool bypass = false);

  std::size_t size() const { return slots_.size(); }
  Effect& effect(std::size_t i) { return *slots_[i]->effect; }
  const Effect& effect(std::size_t i) const { return *slots_[i]->effect; }
  bool bypassed(std::size_t i) const { return slots_[i]->bypass.load(std::memory_order_relaxed); }
  void set_bypass(std::size_t i, bool on) { slots_[i]->bypass.store(on, std::memory_order_relaxed); }

  // Runs the slots in order, skipping bypassed ones. Blocks longer than
  // max_frames are split. A slot that comes back from bypass is reset first, so
  // it does not replay the tail it held when it was switched off.
  void process(float* lr, std::size_t frames) noexcept override;
  void reset() noexcept override;

 private:
  struct Slot {
    std::unique_ptr<Effect> effect;
    std::atomic<bool> bypass{false};
    bool stale = false;  // audio thread only: skipped since the last process()
  };

  int sample_rate_;
  int max_frames_;
  std::vector<std::unique_ptr<Slot>> slots_;  // slots hold atomics, so they never move
};

// Builds and prepares a chain; allocates, so never on the audio thread. Effects
// the registry does not know are left out (it records a warning), unknown
// parameter ids are ignored and missing parameters take their default.
std::shared_ptr<ChainSpec> build_chain(const ChainDesc& desc, EffectRegistry& registry, int sample_rate,
                                       int max_frames);

// The chain as data, with every parameter value.
ChainDesc describe(const ChainSpec& chain);

}  // namespace modconductor
