#pragma once

// LiveTracker: per-frame live state that libopenmpt does not expose (note-ons,
// instrument flashes, smoothed levels, the tick estimate, the effect log),
// derived from one Player Snapshot and the immutable SongInfo.
//
// The mechanics follow Engine.prototype.rowStart / frame / instLevel in
// docs/design/reference/engine.js; the playback simulation is not ported.
//
// Rules:
//   - Runs on the UI thread, once per frame: update(snapshot, song, now).
//     It never calls the Player or libopenmpt and never locks.
//   - Pattern cells come from SongInfo only.
//   - Steady-state update() allocates nothing: all state is fixed-size.
//     (One exception: effect_text's describe() returns a std::string, which
//     allocates for descriptions longer than the small-string buffer, for
//     example "vol slide down 6", on rows that carry such an effect.)
//   - No FTXUI, no libopenmpt, no drawing.

#include <array>
#include <chrono>
#include <memory>
#include <span>

#include "core/effect_text.hpp"
#include "core/snapshot.hpp"
#include "core/song_info.hpp"
#include "ui/event_log.hpp"

namespace modconductor::ui {

inline constexpr int kLiveMaxInstruments = 255;  // instrument numbers are 1-based, one byte

struct ChannelLive {
  int note = 0;          // last note-on, kept for display (0 = none yet)
  int ins = 0;           // current instrument, 1-based (0 = none)
  bool on = false;       // key down: set by a note-on, cleared by note-off / cut / fade
  float level = 0;       // smoothed vu_mono: instant attack, 150 ms release
  float pan01 = 0.5f;    // 0 = left, 1 = right
  int triggers = 0;      // note-ons since the song (or seek) reset
};

class LiveTracker {
 public:
  static constexpr double kFlashRowDecay = 0.8;    // per 50 ms, as the reference at 20 fps
  static constexpr double kFlashStepS = 0.05;
  static constexpr double kLevelReleaseS = 0.150;  // exponential release time constant

  LiveTracker();

  void update(const Snapshot& snap, const std::shared_ptr<const SongInfo>& song, TimePoint now);

  int nch() const { return nch_; }
  std::span<const ChannelLive> channels() const { return {ch_.data(), static_cast<std::size_t>(nch_)}; }
  // Out-of-range channels read as a default (silent, instrument 0) value.
  const ChannelLive& channel(int ch) const;
  float level(int ch) const { return channel(ch).level; }

  // n is the 1-based instrument number; 0 for out-of-range ones.
  float instFlash(int n) const;
  // Max level over the channels whose current instrument is n.
  float instLevel(int n) const;

  // Estimated tick within the current row, in [0, speed-1].
  int tick() const { return tick_; }

  const EventLog& log() const { return log_; }

 private:
  void reset_all();
  void reset_song_state();  // seek: everything but the levels
  void process_row(const SongInfo& song, const RowEvent& ev);

  std::array<ChannelLive, kMaxChannels> ch_{};
  std::array<FxMemory, kMaxChannels> mem_{};
  std::array<float, kLiveMaxInstruments + 1> flash_{};
  int nch_ = 0;
  int tick_ = 0;
  EventLog log_;

  bool have_gen_ = false;
  std::uint64_t gen_ = 0;
  const SongInfo* song_ptr_ = nullptr;
  bool have_now_ = false;
  TimePoint last_now_{};

  // Scratch for one row's effects (the descriptions live in desc_buf_).
  std::array<ChannelEffect, kMaxChannels> fx_{};
  std::array<std::array<char, 32>, kMaxChannels> desc_buf_{};
};

}  // namespace modconductor::ui
