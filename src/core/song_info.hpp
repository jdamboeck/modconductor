#pragma once

// Immutable per-song data read by the render path (issue 0.4).
// Built once on the loader thread from a fresh module; the render path reads
// pattern data only from here and never calls libopenmpt.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/effect_text.hpp"

namespace openmpt {
class module;
}

namespace modconductor {

struct InstrumentArt;

// libopenmpt note values beyond 1..120.
inline constexpr int kNoteFade = 253;
inline constexpr int kNoteCut = 254;
inline constexpr int kNoteOff = 255;

struct Cell {
  std::uint8_t note = 0, ins = 0, volcmd = 0, vol = 0;
  std::uint8_t fx = 0;  // libopenmpt's internal effect number: never classify by it
  std::uint8_t param = 0;
  char code[3] = {'.', '.', '.'};  // formatted effect char + 2 parameter chars, e.g. "A00"
};

struct Pattern {
  int rows = 0;
  std::vector<Cell> cells;  // row-major: cells[row * nch + ch]
};

struct TimelineRow {
  int order = 0, pattern = 0, row = 0, speed = 6;
  double tempo = 125, t_s = 0, tick_s = 0;  // tick_s = 2.5 / tempo; a row lasts speed * tick_s
};

struct Note {
  int ch = 0, note = 0, ins = 0;  // ch is 0-based
  int start = 0, end = 0;         // timeline indices, end exclusive
  bool drum = false;
};

struct Group {
  int from = 0, to = 0, ins = 0;  // 0-based channels, inclusive
  std::string label;              // "04" for one channel, "5-12" otherwise
};

struct InstStats {
  int hits = 0;
  std::vector<int> chans;  // 1-based, ascending
};

struct SongInfo {
  std::string title, artist, tracker, type;
  int nch = 0, nins = 0, npat = 0, norders = 0;
  double duration_s = 0;
  FxFamily family = FxFamily::ModXm;
  std::vector<std::string> inst_names;  // [0] = instrument 1; "" when unnamed

  std::vector<Pattern> patterns;  // by pattern number
  std::vector<int> order_pattern;  // as reported by libopenmpt (skip/stop entries are out of range)
  std::vector<int> order_first_row;  // timeline index of the order's first row, -1 if never played
  std::vector<double> order_start_s;  // one per order
  double timeline_total_s = 0;
  std::vector<TimelineRow> timeline;

  std::vector<Note> notes;
  std::vector<std::vector<int>> notes_by_start;  // per timeline row, indices into notes

  std::vector<std::vector<std::array<int, 16>>> fine;  // [order][ch][slice]
  std::vector<std::vector<int>> dom_ins;               // [order][ch], 0 = none
  std::vector<int> ch_ins;                             // [ch], 0 = none
  std::vector<Group> groups;
  std::vector<InstStats> inst;  // [0] = instrument 1
  std::vector<int> drums;       // 1-based, ascending
  std::array<int, 12> pc_hist{};
  std::string key;  // "A minor", or "" without pitched notes

  const Cell& cell(int pattern, int row, int ch) const {
    return patterns[static_cast<std::size_t>(pattern)]
        .cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(nch) +
               static_cast<std::size_t>(ch)];
  }
};

// Slice (0..15) of a row in a pattern of `rows` rows; row/4 for 64-row patterns.
int slice_of(int row, int rows);

// "1-3,13-14,17" from ascending channel numbers.
std::string chan_list(const std::vector<int>& chans);

std::shared_ptr<const SongInfo> build_song_info(openmpt::module& mod, const InstrumentArt* art);

// Test-only build options (the golden harness, 1.5). Production code never sets them.
struct SongInfoOptions {
  // 0-based source channels to keep, in output order (the CHANNEL_PICK block of the
  // reference Engine; {0,3,4,16} gives the 4ch snapshots). Applied right after the
  // pattern copy and before the timeline, notes and analysis, so `nch` and every
  // derived table describe the picked channels. Empty = keep all channels.
  // Out-of-range entries throw std::out_of_range.
  std::vector<int> channel_pick;
};

std::shared_ptr<const SongInfo> build_song_info(openmpt::module& mod, const InstrumentArt* art,
                                                const SongInfoOptions& options);

}  // namespace modconductor
