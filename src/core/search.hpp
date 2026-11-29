#pragma once

// Playlist search matcher. Contract fixed by 1.3; issue 2.3 fills the body
// (live, case-insensitive substring match on title / artist / file name, a
// space means AND). No FTXUI here.

#include <functional>
#include <span>
#include <string_view>

#include "core/library.hpp"

namespace modconductor {

// The filter for Session::set_filter. `tracks` is Session::tracks() (for an
// index the matcher may build once). 1.3 stub: accepts every track.
std::function<bool(const Track&)> make_filter(std::string_view query, std::span<const Track> tracks);

}  // namespace modconductor
