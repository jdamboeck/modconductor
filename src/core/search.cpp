// Search matcher: 1.3 stub (accepts every track). Issue 2.3 fills it.

#include "core/search.hpp"

namespace modconductor {

std::function<bool(const Track&)> make_filter(std::string_view /*query*/, std::span<const Track> /*tracks*/) {
  return [](const Track&) { return true; };
}

}  // namespace modconductor
