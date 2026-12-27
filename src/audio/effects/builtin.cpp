#include "audio/effects/builtin.hpp"

namespace modconductor {

void register_builtin_effects(EffectRegistry& registry) {
  registry.add("bass_boost", "builtin", make_bass_boost);
  registry.add("echo", "builtin", make_echo);
  registry.add("reverb", "builtin", make_reverb);
  registry.add("flanger", "builtin", make_flanger);
  registry.add("phaser", "builtin", make_phaser);
  registry.add("chorus", "builtin", make_chorus);
}

}  // namespace modconductor
