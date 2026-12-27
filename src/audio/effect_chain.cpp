#include "audio/effect_chain.hpp"

#include <algorithm>
#include <utility>

namespace modconductor {

ChainSpec::ChainSpec(int sample_rate, int max_frames)
    : sample_rate_(std::max(sample_rate, 1)), max_frames_(std::max(max_frames, 1)) {}

void ChainSpec::append(std::unique_ptr<Effect> effect, bool bypass) {
  if (!effect) return;
  effect->prepare(sample_rate_, max_frames_);
  auto slot = std::make_unique<Slot>();
  slot->effect = std::move(effect);
  slot->bypass.store(bypass, std::memory_order_relaxed);
  slots_.push_back(std::move(slot));
}

void ChainSpec::process(float* lr, std::size_t frames) noexcept {
  while (frames > 0) {
    const std::size_t n = std::min(frames, static_cast<std::size_t>(max_frames_));
    for (const auto& slot : slots_) {
      if (slot->bypass.load(std::memory_order_relaxed)) {
        slot->stale = true;
        continue;
      }
      if (slot->stale) {
        slot->effect->reset();
        slot->stale = false;
      }
      slot->effect->process(lr, n);
    }
    lr += n * 2;
    frames -= n;
  }
}

void ChainSpec::reset() noexcept {
  for (const auto& slot : slots_) {
    slot->effect->reset();
    slot->stale = false;
  }
}

std::shared_ptr<ChainSpec> build_chain(const ChainDesc& desc, EffectRegistry& registry, int sample_rate,
                                       int max_frames) {
  auto chain = std::make_shared<ChainSpec>(sample_rate, max_frames);
  for (const EffectDesc& d : desc.effects) {
    std::unique_ptr<Effect> effect = registry.create(d.id);
    if (!effect) continue;
    const std::vector<ParamSpec>& specs = effect->info().params;
    for (std::size_t i = 0; i < specs.size(); ++i) {
      const auto it = d.params.find(specs[i].id);
      if (it != d.params.end()) effect->set_param(static_cast<int>(i), it->second);
    }
    chain->append(std::move(effect), d.bypass);
  }
  return chain;
}

ChainDesc describe(const ChainSpec& chain) {
  ChainDesc out;
  for (std::size_t i = 0; i < chain.size(); ++i) {
    const Effect& effect = chain.effect(i);
    const EffectInfo& info = effect.info();
    EffectDesc d;
    d.id = info.id;
    d.bypass = chain.bypassed(i);
    for (std::size_t p = 0; p < info.params.size(); ++p)
      d.params[info.params[p].id] = effect.param(static_cast<int>(p));
    out.effects.push_back(std::move(d));
  }
  return out;
}

}  // namespace modconductor
