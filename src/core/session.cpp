#include "core/session.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace modconductor {
namespace fs = std::filesystem;

Session::Session(std::vector<Track> tracks, std::span<const fs::path> favourites)
    : tracks_(std::move(tracks)) {
  for (std::size_t i = 0; i < tracks_.size(); ++i) tracks_[i].id = i;
  fav_.assign(tracks_.size(), 0);
  removed_.assign(tracks_.size(), 0);

  std::set<std::string> fav_set;
  for (const fs::path& p : favourites) fav_set.insert(p.lexically_normal().string());
  for (const Track& t : tracks_) {
    auto it = fav_set.find(t.path.lexically_normal().string());
    if (it != fav_set.end()) {
      fav_[t.id] = 1;
      fav_set.erase(it);
    }
  }
  for (const std::string& p : fav_set) extra_favs_.emplace_back(p);

  list_.resize(tracks_.size());
  for (std::size_t i = 0; i < list_.size(); ++i) list_[i] = i;
  std::stable_sort(list_.begin(), list_.end(),
                   [this](TrackId a, TrackId b) { return track_less(tracks_[a], tracks_[b]); });
  rebuild_visible();
}

const Track* Session::track(TrackId id) const {
  return id < tracks_.size() ? &tracks_[id] : nullptr;
}

// --- visible list -------------------------------------------------------------

void Session::set_tab(PlaylistTab tab) {
  if (tab == tab_) return;
  tab_ = tab;
  rebuild_visible();
}

void Session::set_filter(Filter filter) {
  filter_ = std::move(filter);
  rebuild_visible();
}

std::optional<std::size_t> Session::visible_index(TrackId id) const {
  auto it = std::find(visible_.begin(), visible_.end(), id);
  if (it == visible_.end()) return std::nullopt;
  return static_cast<std::size_t>(it - visible_.begin());
}

std::optional<std::size_t> Session::list_index(TrackId id) const {
  auto it = std::find(list_.begin(), list_.end(), id);
  if (it == list_.end()) return std::nullopt;
  return static_cast<std::size_t>(it - list_.begin());
}

TabCounts Session::counts() const {
  TabCounts c;
  for (TrackId id : list_) {
    const bool fav = fav_[id] != 0;
    const bool pass = !filter_ || filter_(tracks_[id]);
    ++c.all_total;
    if (fav) ++c.favs_total;
    if (pass) {
      ++c.all;
      if (fav) ++c.favs;
    }
  }
  return c;
}

void Session::rebuild_visible() {
  visible_.clear();
  for (TrackId id : list_) {
    if (tab_ == PlaylistTab::Favs && fav_[id] == 0) continue;
    if (filter_ && !filter_(tracks_[id])) continue;
    visible_.push_back(id);
  }
  if (selected_) {
    if (auto idx = visible_index(*selected_)) {
      selected_pos_ = *idx;
      return;
    }
  }
  if (visible_.empty()) {
    selected_.reset();
    return;
  }
  selected_pos_ = std::min(selected_pos_, visible_.size() - 1);
  selected_ = visible_[selected_pos_];
}

// --- selection ----------------------------------------------------------------

std::optional<std::size_t> Session::selected_index() const {
  if (!selected_) return std::nullopt;
  return selected_pos_;
}

bool Session::select(TrackId id) {
  auto idx = visible_index(id);
  if (!idx) return false;
  selected_ = id;
  selected_pos_ = *idx;
  return true;
}

bool Session::select_index(std::size_t index) {
  if (index >= visible_.size()) return false;
  selected_ = visible_[index];
  selected_pos_ = index;
  return true;
}

void Session::move_selection(int delta) {
  if (visible_.empty()) return;
  const long long last = static_cast<long long>(visible_.size()) - 1;
  const long long from = selected_ ? static_cast<long long>(selected_pos_) : 0;
  const long long to = std::clamp(from + delta, 0LL, last);
  select_index(static_cast<std::size_t>(to));
}

// --- playback -----------------------------------------------------------------

void Session::set_playing(std::optional<TrackId> id) {
  if (id && *id >= tracks_.size()) id.reset();
  playing_ = id;
  removed_playing_pos_.reset();
}

void Session::toggle_mode() {
  mode_ = mode_ == PlayMode::NextWrap ? PlayMode::LoopSong : PlayMode::NextWrap;
}

std::optional<TrackId> Session::step(int dir) {
  if (list_.empty()) return std::nullopt;
  auto wrap = [dir](const std::vector<TrackId>& v, std::size_t idx) {
    const std::size_t n = v.size();
    return v[(idx + n + static_cast<std::size_t>(dir > 0 ? 1 : n - 1)) % n];
  };

  std::optional<TrackId> target;
  if (playing_) {
    if (auto vi = visible_index(*playing_)) {
      target = wrap(visible_, *vi);
    } else if (auto li = list_index(*playing_)) {
      target = wrap(list_, *li);
    } else if (removed_playing_pos_) {
      // The removed track sat just before list_[pos].
      const std::size_t n = list_.size();
      const std::size_t pos = std::min(*removed_playing_pos_, n);
      target = dir > 0 ? list_[pos % n] : list_[(pos + n - 1) % n];
    }
  }
  if (!target) {
    const std::vector<TrackId>& v = visible_.empty() ? list_ : visible_;
    target = dir > 0 ? v.front() : v.back();
  }
  set_playing(target);
  return target;
}

std::optional<TrackId> Session::next() { return step(+1); }
std::optional<TrackId> Session::prev() { return step(-1); }

std::optional<TrackId> Session::on_finished(std::uint64_t generation) {
  if (finished_generation_ && *finished_generation_ == generation) return std::nullopt;
  finished_generation_ = generation;
  if (mode_ == PlayMode::LoopSong && playing_) return playing_;
  return next();
}

// --- favourites ---------------------------------------------------------------

bool Session::is_fav(TrackId id) const { return id < fav_.size() && fav_[id] != 0; }

void Session::toggle_fav(TrackId id) {
  if (id >= fav_.size()) return;
  fav_[id] = fav_[id] != 0 ? 0 : 1;
  rebuild_visible();
}

std::vector<fs::path> Session::favourite_paths() const {
  std::vector<fs::path> out = extra_favs_;
  for (const Track& t : tracks_)
    if (fav_[t.id] != 0) out.push_back(t.path);
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

// --- remove / undo --------------------------------------------------------------

bool Session::is_removed(TrackId id) const { return id < removed_.size() && removed_[id] != 0; }

bool Session::remove(TrackId id) {
  if (id >= tracks_.size() || removed_[id] != 0) return false;
  auto pos = list_index(id);
  if (!pos) return false;
  list_.erase(list_.begin() + static_cast<std::ptrdiff_t>(*pos));
  removed_[id] = 1;
  undo_.push_back({id, *pos});
  if (playing_ && *playing_ == id) {
    removed_playing_pos_ = *pos;
  } else if (removed_playing_pos_ && *pos < *removed_playing_pos_) {
    --*removed_playing_pos_;
  }
  rebuild_visible();
  return true;
}

bool Session::undo() {
  if (undo_.empty()) return false;
  const Removed r = undo_.back();
  undo_.pop_back();
  const std::size_t pos = std::min(r.position, list_.size());
  list_.insert(list_.begin() + static_cast<std::ptrdiff_t>(pos), r.id);
  removed_[r.id] = 0;
  if (playing_ && *playing_ == r.id) {
    removed_playing_pos_.reset();
  } else if (removed_playing_pos_ && pos < *removed_playing_pos_) {
    ++*removed_playing_pos_;
  }
  rebuild_visible();
  return true;
}

}  // namespace modconductor
