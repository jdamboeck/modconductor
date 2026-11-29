#pragma once

// Playlist search matcher: live, case-insensitive substring match on title,
// artist and file name; a space between terms means AND. No FTXUI here.

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/library.hpp"

namespace modconductor {

struct SearchQuery {
  std::vector<std::string> terms;  // folded, never empty strings
  bool empty() const { return terms.empty(); }
};

// Splits on spaces and drops empty terms. Terms are returned folded.
SearchQuery parse_query(std::string_view query);

// Folds ASCII and the Latin-1 upper-case letters U+00C0..U+00DE (except U+00D7)
// to lower case. Other code points are copied unchanged (invalid UTF-8 bytes too).
std::string fold(std::string_view utf8);

// Every term must be a substring of the folded title, artist or file name
// (basename with extension). An empty query matches everything.
bool matches(const SearchQuery& query, const Track& track);

// The filter for Session::set_filter. `tracks` is Session::tracks(); a folded
// index is built once and the predicate looks a track up by id. An empty or
// space-only query returns an accept-all predicate.
std::function<bool(const Track&)> make_filter(std::string_view query, std::span<const Track> tracks);

}  // namespace modconductor
