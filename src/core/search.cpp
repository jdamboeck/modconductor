// Playlist search matcher (plan 2.3).

#include "core/search.hpp"

#include <memory>
#include <utility>

namespace modconductor {
namespace {

bool allTerms(const std::string& hay, const SearchQuery& q) {
  for (const auto& t : q.terms)
    if (hay.find(t) == std::string::npos) return false;
  return true;
}

// Folded title, artist and file name joined with '\n', so a term (which never
// contains a newline) cannot match across fields.
std::string haystack(const Track& t) {
  std::string h = fold(t.title);
  h.push_back('\n');
  h += fold(t.artist);
  h.push_back('\n');
  h += fold(t.path.filename().string());
  return h;
}

}  // namespace

std::string fold(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c + 32));
    } else if (c == 0xC3 && i + 1 < s.size()) {
      const unsigned char d = static_cast<unsigned char>(s[i + 1]);
      // U+00C0..U+00DE are C3 80..C3 9E; U+00D7 (multiplication sign) is C3 97.
      if (d >= 0x80 && d <= 0x9E && d != 0x97) {
        out.push_back(static_cast<char>(0xC3));
        out.push_back(static_cast<char>(d + 0x20));
      } else {
        out.push_back(static_cast<char>(c));
        out.push_back(static_cast<char>(d));
      }
      ++i;
    } else {
      out.push_back(static_cast<char>(c));
    }
  }
  return out;
}

SearchQuery parse_query(std::string_view query) {
  SearchQuery q;
  std::size_t i = 0;
  while (i < query.size()) {
    while (i < query.size() && query[i] == ' ') ++i;
    const std::size_t b = i;
    while (i < query.size() && query[i] != ' ') ++i;
    if (i > b) q.terms.push_back(fold(query.substr(b, i - b)));
  }
  return q;
}

bool matches(const SearchQuery& query, const Track& track) {
  if (query.empty()) return true;
  return allTerms(haystack(track), query);
}

std::function<bool(const Track&)> make_filter(std::string_view query, std::span<const Track> tracks) {
  SearchQuery q = parse_query(query);
  if (q.empty()) return [](const Track&) { return true; };
  auto index = std::make_shared<std::vector<std::string>>();
  index->reserve(tracks.size());
  for (const Track& t : tracks) index->push_back(haystack(t));
  return [q = std::move(q), index = std::move(index)](const Track& t) {
    return t.id < index->size() && allTerms((*index)[t.id], q);
  };
}

}  // namespace modconductor
