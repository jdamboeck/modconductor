#pragma once

// Instruments panel (plan 4.1). Port of `pInstruments` / `drawInstruments` in
// docs/design/reference/panels.js and engine.js: three-line cards when the box is
// tall enough, one-line compact rows otherwise, a live meter, a number highlight and
// a note-on flash per instrument, and a footer with the total sample size.
// The static strings are built once per song (buildInstData); drawing only adds the
// live values. No FTXUI, no libopenmpt, no libxmp calls.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/song_info.hpp"
#include "core/xmp_art.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// Static, per-instrument strings (UTF-8).
struct InstRow {
  int n = 0;                  // 1-based instrument number
  bool art = false;           // false: compact-style row, even in full mode
  bool unnamed = false;
  std::string name;           // "(unnamed)" when unnamed
  bool wave_empty = false;    // no waveform source: "·" cells in faint
  std::string wave14, wave6;  // waveform sparklines
  std::string env8;           // envelope sparkline, or 8 x U+2500
  std::string loop;           // "loop" / "1-shot"
  std::string smp;            // "<frames> smp"
  bool used = false;          // channels non-empty
  std::string chans;          // "ch 1-3,13-14,17-18" or "not used"
  std::string hits;           // "<hits>×"
};

struct InstData {
  std::vector<InstRow> rows;
  int with_art = 0;
  std::string bits;  // "8-bit", "16-bit" or "mixed" (instruments with art only)
  std::string kb;    // "5.6 KB"
};

// Matches the art to the instrument list by index. Null song: no rows.
InstData buildInstData(const SongInfo* song, const InstrumentArt* art);

// Live values indexed by instrument number - 1; missing entries read as 0.
struct InstLive {
  std::span<const float> level;
  std::span<const float> flash;
};

// Full cards when h >= 3 + (3 x instruments with art + 1 x without) and at least one
// instrument has art; compact rows otherwise.
bool instFullMode(const InstData& d, int h);

void drawInstruments(CellGrid& g, const Rect& r, const InstData& d, const InstLive& live);

class InstrumentsPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Instruments; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  // No actions: click-to-focus is handled for Playlist and Song map only.
  Action hitTest(const Rect&, const MouseEvent&, const FrameModel&) const override { return {}; }

 private:
  // Rebuilt when the song generation (or the song / art object) changes.
  mutable InstData data_;
  mutable std::uint64_t gen_ = 0;
  mutable const SongInfo* song_key_ = nullptr;
  mutable const InstrumentArt* art_key_ = nullptr;
  mutable bool have_ = false;
};

}  // namespace modconductor::ui
