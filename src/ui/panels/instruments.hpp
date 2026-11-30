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
// instrument has art; compact rows otherwise (the automatic rule, every slot shown).
bool instFullMode(const InstData& d, int h);

// --- Mode, scrolling and hidden slots (#58) -------------------------------------------
// The per-song override and scroll offset live in UiState; these pure helpers resolve
// them. Mode values: 0 = automatic, 1 = full cards, 2 = compact rows.
inline constexpr int kInstModeAuto = 0, kInstModeFull = 1, kInstModeCompact = 2;

struct InstOpts {
  int mode = kInstModeAuto;
  int scroll = 0;            // first visible content line
  bool hide_empty = false;   // leave out slots with no sample data and no name
};

// A row with no sample data and no name ("(unnamed)" after the sample-name fallback).
bool instHidden(const InstRow& row, bool hide_empty);
int instVisibleCount(const InstData& d, bool hide_empty);
// The automatic rule over the visible rows only. h = the box height.
bool instAutoFull(const InstData& d, int h, bool hide_empty);
// Effective mode of the box: the override, else the automatic rule.
bool instEffectiveFull(const InstData& d, int h, const InstOpts& o);
// Lines the visible rows need: 3 per card, 1 per fallback / compact row.
int instContentLines(const InstData& d, bool full, bool hide_empty);
// The override that makes the effective mode flip; back to automatic when that is
// what automatic would show anyway.
int instToggledMode(const InstData& d, int h, const InstOpts& o);
int instMaxScroll(int lines, int inner_h);
int instScrollStep(bool full);  // lines per wheel step: a card (3) or a row (1)
int instClampScroll(int scroll, int lines, int inner_h);

struct InstBar {
  bool shown = false;
  int track_h = 0, ty = 0, th = 0;  // track rows below the up arrow; thumb offset and size
};
// Scrollbar of the box's inner rows: shown only when the content overflows them (and
// at least 3 rows are there for the arrows and a track cell). `scroll` is clamped.
InstBar instScrollbar(int lines, int inner_h, int scroll);

// The right label of the box ("compact" or "N · bits"; empty without rows).
std::string instLabel(const InstData& d, bool full, bool hide_empty);
// True when (x, y) is on the right label of the box at `r` (spaces around it included).
bool instLabelHit(const Rect& r, const std::string& label, int x, int y);

void drawInstruments(CellGrid& g, const Rect& r, const InstData& d, const InstLive& live,
                     const InstOpts& opts = {});

class InstrumentsPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Instruments; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  // Left click on the right label toggles the mode; the wheel scrolls on overflow.
  Action hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const override;
  bool onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;
  void apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) override;

  static constexpr int kToggleMode = 1;  // Action::code
  static constexpr int kScroll = 2;      // Action::code, a = -1 (up) / +1 (down)

 private:
  const InstData& dataFor(const FrameModel& m) const;
  void toggleMode(const Rect& r, const FrameModel& m, UiState& ui) const;

  // Rebuilt when the song generation (or the song / art object) changes.
  mutable InstData data_;
  mutable std::uint64_t gen_ = 0;
  mutable const SongInfo* song_key_ = nullptr;
  mutable const InstrumentArt* art_key_ = nullptr;
  mutable bool have_ = false;
};

}  // namespace modconductor::ui
