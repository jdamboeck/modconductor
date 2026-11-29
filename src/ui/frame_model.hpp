#pragma once

// FrameModel: everything one Conductor frame is drawn from, handed read-only
// to the chrome and the panels. Built once per frame by ConductorApp (and by
// the golden harness and the tests, which need no Player). UiState is the
// mutable UI state the input dispatcher changes between frames; it is declared
// complete here so that stage C issues need no shared-header edits.
//
// No FTXUI and no direct libopenmpt include here. (core/player.hpp, which
// defines Snapshot, still pulls libopenmpt in transitively; see the 1.3 PR.)

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/library.hpp"
#include "core/player.hpp"
#include "core/session.hpp"
#include "core/song_info.hpp"
#include "ui/layout.hpp"
#include "ui/text_input.hpp"

namespace modconductor {
struct InstrumentArt;
}

namespace modconductor::ui {

// 1.4 adds src/ui/live_tracker.hpp; until then panels only see a null pointer.
class LiveTracker;

enum class PanelId : std::uint8_t { Playlist, SongMap, Instruments, Stage, Harmony, Pulse, Log, Chrome, None };
inline constexpr int kPanelCount = 7;  // Playlist..Log

enum class Focus : std::uint8_t { Playlist, SongMap };

// What the mouse is over: the owner plus the owner's own code and argument.
struct HitId {
  PanelId owner = PanelId::None;
  int code = 0;
  int a = 0;
  bool operator==(const HitId&) const = default;
};

// Mouse capture after a press that returned Action::capture.
struct DragState {
  PanelId owner = PanelId::None;  // None = no drag in progress
  int kind = 0;                   // the owner's own code (e.g. Chrome: seek bar)
  int last_x = -1, last_y = -1;   // last routed position
  bool active() const { return owner != PanelId::None; }
};

struct UiState {
  Focus focus = Focus::Playlist;

  // Playlist (2.1)
  PlaylistTab tab = PlaylistTab::All;
  std::optional<TrackId> pl_sel;  // selected track id
  int pl_scroll = 0;

  // Search (2.3; routing in input.cpp)
  bool search_editing = false;
  TextInput search;
  std::string search_query;  // the kept filter; empty = none

  // Song map (3.1)
  int map_sel_row = 0;
  int map_cursor = -1;  // order cursor; -1 = follow playback
  bool map_expand = false;

  // Mouse
  HitId hover;
  DragState drag;

  bool overlay_open = false;
};

// Read-only, null-safe view of the Session for the panels.
class SessionView {
 public:
  SessionView() = default;
  explicit SessionView(const Session* s) : s_(s) {}

  const Session* get() const { return s_; }
  explicit operator bool() const { return s_ != nullptr; }

  const std::vector<TrackId>& visible() const { return s_ ? s_->visible() : empty(); }
  const std::vector<TrackId>& playlist() const { return s_ ? s_->playlist() : empty(); }
  TabCounts counts() const { return s_ ? s_->counts() : TabCounts{}; }
  std::optional<TrackId> playing() const { return s_ ? s_->playing() : std::nullopt; }
  std::optional<TrackId> selected() const { return s_ ? s_->selected() : std::nullopt; }
  std::size_t undo_depth() const { return s_ ? s_->undo_depth() : 0; }
  PlaylistTab tab() const { return s_ ? s_->tab() : PlaylistTab::All; }
  bool has_filter() const { return s_ && s_->has_filter(); }
  const Track* track(TrackId id) const { return s_ ? s_->track(id) : nullptr; }
  bool is_fav(TrackId id) const { return s_ && s_->is_fav(id); }
  std::span<const Track> tracks() const { return s_ ? s_->tracks() : std::span<const Track>{}; }
  const Track* playingTrack() const {
    const auto id = playing();
    return id ? track(*id) : nullptr;
  }

 private:
  static const std::vector<TrackId>& empty() {
    static const std::vector<TrackId> e;
    return e;
  }
  const Session* s_ = nullptr;
};

struct FrameModel {
  Snapshot snap;                              // this frame's Player::snapshot()
  std::shared_ptr<const SongInfo> song;       // may be null
  std::shared_ptr<const InstrumentArt> art;   // may be null
  const LiveTracker* live = nullptr;          // may be null (1.4)
  SessionView session;
  // Track whose song is swapped into the player (set by the app on swap). While a
  // load is in flight the session already points at the new track, so the chrome
  // falls back to this one; unset = use the playing track.
  std::optional<TrackId> shown;
  UiState ui;
  Layout layout;                              // computeLayout for this frame
  TimePoint now{};
  float volume = 1.0f;
  bool loop = false;
  // Order start times (seconds). Empty = take them from SongInfo
  // (songOrderStarts); tests inject a synthetic table here.
  std::span<const double> order_start_s;
};

// --- SongInfo fields that issue 0.4 adds --------------------------------------
// SongInfo on main is still the 0.1 contract. These helpers read the fields
// 0.4 adds (`order_start_s`, `groups`) when they exist and return empty values
// until then, so the UI compiles either way. Replace them with direct field
// access once 0.4 has merged.
template <typename S>
std::span<const double> songOrderStarts(const S& s) {
  if constexpr (requires { std::span<const double>(s.order_start_s); }) {
    return std::span<const double>(s.order_start_s);
  } else {
    return {};
  }
}

template <typename S>
int songGroupCount(const S& s) {
  if constexpr (requires { s.groups.size(); }) {
    return static_cast<int>(s.groups.size());
  } else {
    return 0;
  }
}

// The map-row count computeLayout gets: mapRows(nch, ngroups, expand), or 4
// without a song (or while SongInfo has no channels/groups yet).
// TODO(0.4): until SongInfo has `groups`, a song with more than 8 channels gets
// the 4-row layout instead of the 7-row one. Remove songGroupCount and the
// `r > 0` fallback once 0.4 has merged.
inline int frameMapRows(const SongInfo* song, bool expand) {
  if (!song || song->nch <= 0) return 4;
  const int r = mapRows(song->nch, songGroupCount(*song), expand);
  return r > 0 ? r : 4;
}

}  // namespace modconductor::ui
