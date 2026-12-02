#pragma once

// Session: the playlist state behind the Conductor playlist panel. Pure logic,
// no Player and no FTXUI dependency.
//
// - The playlist is every track that has not been removed, in format-group
//   order. remove() never touches the disk; undo() puts the entry back at its
//   old position.
// - The visible list is the active tab (All | Favs), then the filter hook,
//   over the playlist.
// - Selection is held by track id: it survives filtering while the track stays
//   visible, else the selection index is clamped.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "core/library.hpp"

namespace modconductor {

enum class PlaylistTab { All, Favs };
enum class PlayMode { NextWrap, LoopSong };  // key-only, never saved

struct TabCounts {
  std::size_t all = 0;         // non-removed tracks passing the filter (tab label)
  std::size_t favs = 0;        // ... that are favourites (tab label)
  std::size_t all_total = 0;   // non-removed tracks, filter ignored ("N of T")
  std::size_t favs_total = 0;  // non-removed favourites, filter ignored
};

class Session {
 public:
  using Filter = std::function<bool(const Track&)>;

  // Tracks are renumbered so that id == index, then ordered by track_less.
  // Favourites are matched by path (absolute, lexically normal); favourite
  // paths not in the library are kept and returned by favourite_paths().
  explicit Session(std::vector<Track> tracks,
                   std::span<const std::filesystem::path> favourites = {});

  // All tracks, removed or not, in id order (for the search index).
  std::span<const Track> tracks() const { return tracks_; }
  const Track* track(TrackId id) const;

  // --- visible list ----------------------------------------------------------
  PlaylistTab tab() const { return tab_; }
  void set_tab(PlaylistTab tab);
  void set_filter(Filter filter);  // nullptr = accept all
  bool has_filter() const { return static_cast<bool>(filter_); }
  const std::vector<TrackId>& visible() const { return visible_; }
  std::optional<std::size_t> visible_index(TrackId id) const;
  const TabCounts& counts() const { return counts_; }  // cached, updated with visible()

  // The playlist (non-removed tracks) in order.
  const std::vector<TrackId>& playlist() const { return list_; }

  // --- selection -------------------------------------------------------------
  std::optional<TrackId> selected() const { return selected_; }
  std::optional<std::size_t> selected_index() const;
  bool select(TrackId id);                 // false if the track is not visible
  bool select_index(std::size_t index);    // false if out of range
  void move_selection(int delta);          // clamps at both ends

  // --- playback --------------------------------------------------------------
  std::optional<TrackId> playing() const { return playing_; }
  void set_playing(std::optional<TrackId> id);
  PlayMode mode() const { return mode_; }
  void set_mode(PlayMode mode) { mode_ = mode; }
  void toggle_mode();

  // Advance to the next / previous track, wrapping, and make it the playing
  // track. Walks the visible list when the playing track is in it, else the
  // playlist. A removed playing track continues from its old position.
  // Returns nullopt only when the playlist is empty.
  std::optional<TrackId> next();
  std::optional<TrackId> prev();

  // Called when the player reports `finished` for a song generation. Returns
  // the id to play next once per generation (nullopt for a repeat):
  // the same id in LoopSong, next() in NextWrap.
  std::optional<TrackId> on_finished(std::uint64_t generation);

  // --- favourites ------------------------------------------------------------
  bool is_fav(TrackId id) const;
  void toggle_fav(TrackId id);
  std::vector<std::filesystem::path> favourite_paths() const;  // sorted
  // Changes whenever the set of favourites does (for the debounced save).
  std::uint64_t fav_revision() const { return fav_revision_; }

  // --- remove / undo -----------------------------------------------------------
  bool is_removed(TrackId id) const;
  bool remove(TrackId id);  // false if unknown or already removed
  bool undo();              // false if the undo stack is empty
  std::size_t undo_depth() const { return undo_.size(); }

 private:
  struct Removed {
    TrackId id;
    std::size_t position;  // index in list_ at removal time
  };

  std::optional<std::size_t> list_index(TrackId id) const;
  bool list_less(TrackId a, TrackId b) const;  // list_ order: track_less, then id
  void rebuild_visible();
  std::optional<TrackId> step(int dir);

  std::vector<Track> tracks_;
  std::vector<char> fav_;
  std::uint64_t fav_revision_ = 0;
  std::vector<char> removed_;
  std::vector<std::filesystem::path> extra_favs_;  // favourites not in the library
  std::vector<TrackId> list_;
  std::vector<TrackId> visible_;
  std::vector<Removed> undo_;
  TabCounts counts_;

  PlaylistTab tab_ = PlaylistTab::All;
  Filter filter_;

  std::optional<TrackId> selected_;
  std::size_t selected_pos_ = 0;  // last known index, for clamping

  std::optional<TrackId> playing_;
  PlayMode mode_ = PlayMode::NextWrap;
  std::optional<std::uint64_t> finished_generation_;
};

}  // namespace modconductor
