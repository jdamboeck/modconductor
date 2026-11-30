#pragma once

// FrameModel: everything one Conductor frame is drawn from, handed read-only
// to the chrome and the panels. Built once per frame by ConductorApp (and by
// the golden harness and the tests, which need no Player). UiState is the
// mutable UI state the input dispatcher changes between frames; it is declared
// complete here so that stage C issues need no shared-header edits.
//
// No FTXUI and no libopenmpt include here (Snapshot, Frame and RowEvent live in
// core/snapshot.hpp).

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/library.hpp"
#include "core/session.hpp"
#include "core/snapshot.hpp"
#include "core/song_info.hpp"
#include "ui/layout.hpp"
#include "ui/text_input.hpp"

namespace modconductor {
struct InstrumentArt;
}

namespace modconductor::ui {

// Defined in ui/live_tracker.hpp (1.4); null when no song is tracked.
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
  int map_sel_mode = -1;  // MapMode map_sel_row was last expressed in; -1 = the current one
  int map_cursor = -1;  // order cursor; -1 = follow playback
  bool map_expand = false;

  // Instruments (#58). Mode and scroll are per song (reset on a new song); hide_empty
  // is the remembered option ("instruments.hide_empty").
  int inst_mode = 0;  // 0 automatic, 1 full cards, 2 compact rows
  int inst_scroll = 0;
  bool inst_hide_empty = false;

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
  // (order_start_s); tests inject a synthetic table here.
  std::span<const double> order_start_s;
};

// The map-row count computeLayout gets: mapRows(nch, ngroups, expand), or 4
// without a song (or a song without channels or groups).
inline int frameMapRows(const SongInfo* song, bool expand) {
  if (!song || song->nch <= 0) return 4;
  const int r = mapRows(song->nch, static_cast<int>(song->groups.size()), expand);
  return r > 0 ? r : 4;
}

}  // namespace modconductor::ui
