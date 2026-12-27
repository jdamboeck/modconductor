#include "audio/effect_registry.hpp"

#include <algorithm>
#include <utility>

namespace modconductor {

EffectRegistry::EffectRegistry(std::map<std::string, std::string> prefs) : prefs_(std::move(prefs)) {}

bool EffectRegistry::add(const std::string& id, const std::string& impl, Factory factory) {
  const std::string what = "effect " + id + "=" + impl;
  auto entry = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.id == id; });
  if (entry != entries_.end() &&
      std::any_of(entry->impls.begin(), entry->impls.end(), [&](const Impl& i) { return i.info.impl == impl; })) {
    warn(what + ": already registered");
    return false;
  }
  const std::unique_ptr<Effect> probe = factory ? factory() : nullptr;
  if (!probe) {
    warn(what + ": the factory returned nothing");
    return false;
  }
  if (probe->info().id != id || probe->info().impl != impl) {
    warn(what + ": the effect calls itself " + probe->info().id + "=" + probe->info().impl);
    return false;
  }
  if (entry == entries_.end()) entry = entries_.insert(entries_.end(), Entry{id, {}});
  entry->impls.push_back(Impl{probe->info(), std::move(factory)});
  return true;
}

std::unique_ptr<Effect> EffectRegistry::create(std::string_view id) {
  const Entry* entry = find(id);
  if (entry == nullptr) {
    warn("effect " + std::string(id) + ": unknown effect");
    return nullptr;
  }
  std::string missing;
  const Impl& impl = select(*entry, &missing);
  if (!missing.empty())
    warn("effect " + entry->id + "=" + missing + ": unknown implementation, using " + impl.info.impl);
  return impl.factory();
}

std::vector<EffectInfo> EffectRegistry::list() const {
  std::vector<EffectInfo> out;
  out.reserve(entries_.size());
  for (const Entry& e : entries_) out.push_back(select(e, nullptr).info);
  return out;
}

std::vector<std::string> EffectRegistry::impls(std::string_view id) const {
  std::vector<std::string> out;
  if (const Entry* entry = find(id))
    for (const Impl& i : entry->impls) out.push_back(i.info.impl);
  return out;
}

const EffectRegistry::Entry* EffectRegistry::find(std::string_view id) const {
  const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.id == id; });
  return it == entries_.end() ? nullptr : &*it;
}

const EffectRegistry::Impl& EffectRegistry::select(const Entry& entry, std::string* missing) const {
  const auto by_name = [&](std::string_view name) {
    return std::find_if(entry.impls.begin(), entry.impls.end(), [&](const Impl& i) { return i.info.impl == name; });
  };
  const auto pref = prefs_.find("effect." + entry.id);
  if (pref != prefs_.end() && !pref->second.empty()) {
    if (const auto it = by_name(pref->second); it != entry.impls.end()) return *it;
    if (missing != nullptr) *missing = pref->second;
  }
  const auto builtin = by_name("builtin");
  return builtin != entry.impls.end() ? *builtin : entry.impls.front();
}

void EffectRegistry::warn(std::string text) {
  if (std::find(warnings_.begin(), warnings_.end(), text) == warnings_.end()) warnings_.push_back(std::move(text));
}

}  // namespace modconductor
