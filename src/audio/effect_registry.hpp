#pragma once

// EffectRegistry: the compile-time list of effects. Several implementations may
// register under one effect id; the preference "effect.<id>" = "<impl>" (from
// Settings::effect_impls()) picks one, otherwise "builtin" is used.
//
// Not thread safe: use it from one thread, never from the audio thread.

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "audio/effect.hpp"

namespace modconductor {

class EffectRegistry {
 public:
  using Factory = std::function<std::unique_ptr<Effect>()>;

  // Keys of `prefs` are "effect.<id>"; other keys are ignored.
  explicit EffectRegistry(std::map<std::string, std::string> prefs = {});

  // Calls `factory` once to read the EffectInfo. Returns false and records a
  // warning when (id, impl) is already registered, when the factory yields
  // nothing, or when its info names another id or impl.
  bool add(const std::string& id, const std::string& impl, Factory factory);

  // A new, unprepared effect from the preferred implementation. An unknown
  // preferred impl falls back to "builtin" (or, without one, to the first impl
  // registered) with a warning. An unknown id returns nullptr with a warning.
  std::unique_ptr<Effect> create(std::string_view id);

  // One EffectInfo per id in registration order, of the impl create() would use.
  std::vector<EffectInfo> list() const;

  // The implementations of `id` in registration order; empty for an unknown id.
  std::vector<std::string> impls(std::string_view id) const;

  // Problems so far, without repeats. Never printed here: a UI may be running.
  const std::vector<std::string>& warnings() const { return warnings_; }

 private:
  struct Impl {
    EffectInfo info;
    Factory factory;
  };
  struct Entry {
    std::string id;
    std::vector<Impl> impls;  // never empty
  };

  const Entry* find(std::string_view id) const;
  // `missing` receives the preferred impl's name when it is not registered.
  const Impl& select(const Entry& entry, std::string* missing) const;
  void warn(std::string text);

  std::map<std::string, std::string> prefs_;
  std::vector<Entry> entries_;
  std::vector<std::string> warnings_;
};

}  // namespace modconductor
