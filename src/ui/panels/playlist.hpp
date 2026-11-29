#pragma once

// Playlist panel (left column, full height, never removed): tabs, format
// groups, 2-line entries, scrollbar, footer with fav / delete / undo, search
// line, mouse and double-click play. It reserves the now-playing card area and
// calls drawNowPlaying (2.2) there. No FTXUI and no libopenmpt here; the render
// path reads only the FrameModel.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "ui/panel.hpp"

namespace modconductor::ui {

// Action::Kind::Panel codes of the playlist. One contiguous block.
enum PlaylistCode : int {
  kPlTab = 1,   // a = 0 all, 1 favs
  kPlSelect,    // a = track id
  kPlPlay,      // a = track id (double click)
  kPlFav,       // a = track id
  kPlDelete,    // a = track id
  kPlUndo,
  kPlScroll,    // a = delta lines (arrows, wheel)
  kPlPage,      // a = -1 / +1 pages
  kPlThumb,     // press on the thumb (captures the mouse)
  kPlScrollTo,  // a = absolute scroll offset (thumb drag)
  kPlSearch,    // open the search line
};

// One flattened line: a format-group header or one of the two lines of an entry.
struct PlLine {
  enum class Kind : std::uint8_t { Header, Line1, Line2 };
  Kind kind = Kind::Header;
  TrackId id = 0;    // entries
  std::string type;  // headers: the format ("xm"), shown upper-case
  int n = 0;         // headers: entries in the group
};

// Group headers and 2-line entries for the visible ids, which must already be
// in group order (Session guarantees it).
std::vector<PlLine> flattenPlaylist(std::span<const TrackId> visible, std::span<const Track> tracks);

// Visible list lines for a playlist rect of height h and a song with nch
// channels (0 without a song); 0 when fewer than 3.
int playlistVisibleLines(int h, int nch);

struct PlaylistBar {
  int maxS = 0;    // max(0, lines - vis)
  int trackH = 0;  // vis - 2
  int th = 0;      // thumb height
  int ty = 0;      // thumb offset in the track
};
PlaylistBar playlistBar(int vis, int lines, int scroll);

class PlaylistPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Playlist; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  Action hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const override;
  bool onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;
  void apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;
  void hints(const FrameModel& m, std::vector<KeyHint>& out) const override;

 private:
  // Lines of the visible list, rebuilt only when the visible ids change.
  struct Flat {
    std::uint64_t key = 0;
    bool valid = false;
    std::vector<PlLine> lines;
    std::vector<int> first_line;  // per visible index: line of the entry's first line
  };
  const Flat& flat(const FrameModel& m) const;
  mutable Flat flat_;
};

}  // namespace modconductor::ui
