#pragma once

// Plain playback-state structs shared by the Player (producer) and the UI
// (consumer): Frame, RowEvent and Snapshot. No libopenmpt include, so UI
// headers can use them without pulling in libopenmpt_ext.hpp.

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace modconductor {

inline constexpr int kMaxChannels = 128;

using PlayerClock = std::chrono::steady_clock;
using TimePoint = PlayerClock::time_point;

// Playback state at the end of one rendered buffer.
struct Frame {
  std::uint64_t generation = 0;
  int order = 0, pattern = 0, row = 0;
  int speed = 0;
  double tempo = 0;
  double pos_s = 0;            // module position at the end of the buffer
  double row_start_pos_s = 0;  // module position where the current row started
  int nch = 0;                 // min(channels, kMaxChannels)
  std::array<float, kMaxChannels> vu_mono{};
  std::array<float, kMaxChannels> vu_l{};
  std::array<float, kMaxChannels> vu_r{};
  std::array<float, kMaxChannels> pan{};  // 0 = left, 0.5 = centre, 1 = right
  TimePoint heard_at{};        // when the end of this buffer reaches the listener
  std::uint64_t seeks = 0;     // position jumps by command so far; a change marks the first Frame after one
};

// One (order,row) change, sampled after a sub-block.
struct RowEvent {
  std::uint64_t generation = 0;
  int order = 0, pattern = 0, row = 0;
  double row_start_pos_s = 0;
  bool discontinuity = false;  // first row after a swap or a seek
  TimePoint heard_at{};
};

// What went wrong with playback, if anything.
enum class PlaybackError : std::uint8_t {
  none,
  device,  // the audio output failed; playback is frozen while the Player retries
  render,  // rendering the song threw; the song stays stopped until another is loaded
};

struct Snapshot {
  bool has_song = false;
  bool has_frame = false;          // false until the first Frame is heard
  Frame frame;                     // the newest Frame with heard_at <= now
  std::vector<RowEvent> rows;      // rows heard since the previous snapshot(), in order
  bool paused = false;
  bool finished = false;           // the last audio of the song has been heard (loop off)
  bool loop = false;
  bool error = false;              // error_kind != none
  PlaybackError error_kind = PlaybackError::none;
  std::string error_message;       // short, for the log; empty when there is no error
  std::uint64_t error_generation = 0;  // the song generation the error belongs to
  std::uint64_t song_generation = 0;
  int nch = 0;
  std::array<bool, kMaxChannels> mute{};
  float volume = 1.0f;
  std::uint64_t dropped_commands = 0;  // seeks that did not fit the command queue (diagnostics only)
};

}  // namespace modconductor
