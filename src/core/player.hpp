#pragma once

// Playback engine: one audio output for the life of the process, an audio
// thread that renders the current LoadedSong, and a latency-aware snapshot()
// for the render path.
//
// Threading:
//   - Every public Player method is called from ONE thread (the UI/main
//     thread). The Player is not safe to share between UI threads.
//   - The audio thread owns the module while it is swapped in. Seek, mute,
//     solo, loop and pause reach it through a fixed-capacity SPSC command
//     queue, drained before each buffer (libopenmpt is not thread-safe).
//   - The audio thread never waits on the UI: it takes the graph and ring
//     locks with try_lock only. If the graph lock is busy (a swap in progress)
//     it writes one buffer of silence; if the ring lock is busy it keeps the
//     Frame/RowEvents in a fixed staging buffer and pushes them next buffer.
//   - The audio thread makes no heap allocation in steady state.
//   - Errors (Snapshot::error_kind). A failed output (write() returned false or
//     error() is set) freezes playback: the audio thread renders nothing, so
//     position, rows and meters stay put, keeps draining commands, and asks the
//     output to recover() every PlayerOptions::recover_interval_s. When that
//     succeeds playback continues from the frozen position. If render() or
//     idle() throws, the song is marked failed for its generation: it is not
//     rendered again (no repeated throws) until another song is swapped in. The
//     message is copied into a fixed buffer, with no allocation by the Player.
//   - snapshot(), song() and art() are all the render path uses. They never
//     call libopenmpt.
//
// Limits:
//   - Channels beyond kMaxChannels get no VU, pan or mute.
//   - Rows are sampled after every sub-block (128 frames, 2.7 ms at 48 kHz):
//     a row shorter than one sub-block can still be missed.
//   - Positions (Frame::pos_s, row_start_pos_s, seek_seconds) are song time,
//     within [0, duration]. libopenmpt's own position keeps counting across
//     loops, so it is rebased whenever the song wraps.
//   - The song's end (a wrap) is a backward (order,row) jump to the module's
//     restart position (LoadedSong::restart_order/row) within 50 ms of the
//     song duration. Any other backward jump (pattern loop, Bxx/Dxx back) is
//     an in-song jump, however close to the end. With loop off, libopenmpt
//     renders a short tail after the end while already reporting its restart
//     position; no row is logged from then on.
//   - If LoadedSong could not find the restart position, any backward jump
//     within 50 ms of the duration is the end, and a wrap rebases to 0.
//   - While paused or finished the audio thread writes silence and still
//     publishes one Frame per buffer: the current position and zero VU. A
//     seek while paused logs its discontinuity row at once.
//   - Re-enabling loop after the end resumes at the module's restart position
//     (as a natural loop does), not at order 0.
//   - Known exception to the no-allocation rule, accepted by the maintainer
//     (listed in docs/design/DEVIATIONS.md via #23): with loop on, libopenmpt
//     allocates inside read_interleaved_stereo each time the song wraps (it
//     reinitialises its row visitor, about one allocation per order). Player
//     code itself adds none at the wrap (the restart position's song time is
//     precomputed in LoadedSong); player_tests checks that the count equals
//     bare libopenmpt's, for restart positions 0:0 and 1:0. Every other
//     buffer is allocation-free.

#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "core/audio_output.hpp"
#include "core/frame_ring.hpp"
#include "core/loaded_song.hpp"
#include "core/snapshot.hpp"

namespace modconductor {

inline constexpr std::size_t kFrameRingCapacity = 64;
inline constexpr std::size_t kRowRingCapacity = 256;
inline constexpr std::size_t kCommandQueueCapacity = 256;
// Default trim added to every heard_at (seconds; PlayerOptions::heard_at_trim_s). Tune by ear.
inline constexpr double kHeardAtTrimS = 0.0;

struct PlayerOptions {
  int sub_block_frames = 128;
  // Clock read by the audio thread after each write; defaults to steady_clock.
  std::function<TimePoint()> clock;
  // Added to every heard_at; tune by ear.
  double heard_at_trim_s = kHeardAtTrimS;
  // How often a failed output is asked to recover (seconds, read from `clock`).
  double recover_interval_s = 2.0;
  // Test-only fault hook: called inside the audio thread's render()/idle()
  // guard; when it returns true the Player behaves as if libopenmpt threw.
  std::function<bool()> render_fault;
};

inline constexpr std::size_t kErrorMessageSize = 96;
struct ErrorText {
  char text[kErrorMessageSize] = {};
};

class Player {
 public:
  explicit Player(std::unique_ptr<AudioOutput> output, PlayerOptions options = {});
  ~Player();
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  // Replaces the current song (nullptr unloads it). Bumps song_generation,
  // resets mute/solo and the rings, reapplies loop and unpauses. Volume is
  // kept. The old song is destroyed on the calling thread after the lock is
  // released. The output stream stays open.
  void swap(std::unique_ptr<LoadedSong> next);

  Snapshot snapshot(TimePoint now);

  void toggle_pause();
  void seek_order(int order);
  void seek_seconds(double delta_s);  // current position + delta, clamped to [0, duration]
  void set_volume(float v);           // 0..1
  void set_loop(bool on);
  void set_mute(int ch, bool on);
  void solo(const std::vector<int>& chs);  // mutes every other channel; empty clears

  bool muted(int ch) const { return ch >= 0 && ch < kMaxChannels && mute_[static_cast<std::size_t>(ch)]; }
  bool paused() const { return paused_; }
  bool loop() const { return loop_; }
  float volume() const { return volume_.load(std::memory_order_relaxed); }
  std::uint64_t song_generation() const { return generation_; }
  bool error() const;

  std::shared_ptr<const SongInfo> song() const { return info_; }
  std::shared_ptr<const InstrumentArt> art() const { return art_; }

 private:
  // Only seeks travel through the queue (pause, loop and mute are state).
  enum class CmdType : std::uint8_t { SeekOrder, SeekSeconds };
  struct Command {
    CmdType type = CmdType::SeekOrder;
    std::uint64_t generation = 0;
    int value = 0;
    double seconds = 0;
  };
  struct EndState {
    std::uint64_t generation = 0;
    bool valid = false;
    TimePoint heard_at{};
  };
  struct RenderError {
    bool valid = false;
    std::uint64_t generation = 0;
    ErrorText msg;
  };
  struct PendingRow {
    RowEvent ev;
    int offset = 0;  // frame offset in the buffer
  };

  void push_command(Command c);  // seeks: the queue, or the pending slot when it is full
  void publish_mute();           // mute_ -> the atomic mask (seqlock)
  bool read_mute(std::bitset<kMaxChannels>& out) const;  // audio thread; false if a write raced
  void apply_state();            // audio thread, graph lock held: pause, loop, mute
  void apply_loop(bool on);      // audio thread, graph lock held
  void apply_mute(const std::bitset<kMaxChannels>& mask);
  void audio_main();
  void drain_commands();       // audio thread, graph lock held
  void apply_seek(const Command& c);
  int render(float* out, int frames, Frame& frame, PendingRow* rows, int& nrows);  // returns end offset or -1
  void note_row(int offset, double row_start_raw, PendingRow* rows, int& nrows, int cap);
  bool is_wrap(int order, int row, double row_start_raw) const;  // the jump to (order,row) is the song end
  double song_pos(openmpt::module_ext& m) const;  // song time, rebased after each wrap
  void seeked(openmpt::module_ext& m);             // state after any set_position_*
  void idle(Frame& frame, PendingRow* rows, int& nrows);  // paused or finished: silent Frame
  void publish(bool have_frame, const Frame& frame, const PendingRow* rows, int nrows, bool have_end,
               const EndState& end, bool have_error, const RenderError& error);
  void fail_render(const char* what);  // audio thread, graph lock held

  // --- fixed after construction
  std::unique_ptr<AudioOutput> out_;
  PlayerOptions opts_;
  int sample_rate_;
  int buffer_frames_;
  double latency_s_;

  // --- UI-thread state (mirrors what was requested)
  std::uint64_t generation_ = 0;
  bool paused_ = false;
  bool loop_ = false;
  int nch_ = 0;
  std::bitset<kMaxChannels> mute_;
  std::shared_ptr<const SongInfo> info_;
  std::shared_ptr<const InstrumentArt> art_;
  bool has_last_frame_ = false;
  Frame last_frame_;
  std::atomic<float> volume_{1.0f};

  SpscQueue<Command, kCommandQueueCapacity> commands_;

  // Desired state, written by the UI thread, applied by the audio thread at
  // the start of each buffer. Never dropped; the latest value wins.
  static constexpr std::size_t kMuteWords = (static_cast<std::size_t>(kMaxChannels) + 63) / 64;
  std::atomic<bool> want_paused_{false};
  std::atomic<bool> want_loop_{false};
  std::atomic<std::uint32_t> mute_seq_{0};  // odd while the UI thread writes the words
  std::array<std::atomic<std::uint64_t>, kMuteWords> want_mute_{};

  // The newest seek that did not fit the queue. Once it is set, later seeks
  // replace it (so seeks stay ordered); the audio thread applies it after
  // draining the queue. The audio thread only try_locks.
  std::mutex pending_mutex_;
  Command pending_seek_;
  std::atomic<bool> has_pending_{false};
  std::atomic<std::uint64_t> dropped_{0};  // queue entries that did not fit

  // --- guarded by graph_mutex_ (audio thread holds it for one render)
  std::mutex graph_mutex_;
  std::unique_ptr<LoadedSong> song_;
  std::uint64_t audio_gen_ = 0;
  bool audio_paused_ = false;
  bool audio_loop_ = false;
  bool audio_ended_ = false;
  bool end_dirty_ = false;     // the EndState changed and must be published
  bool pending_start_ = true;  // emit the start row (discontinuity) before the next render
  int last_order_ = -1, last_row_ = -1;
  double row_start_pos_ = 0;
  int last_pattern_ = 0;
  bool in_tail_ = false;  // loop off and the song is past its last row
  int restart_order_ = -1, restart_row_ = -1;  // where libopenmpt rewound at the end, if seen (pre-0.8 fallback)
  double pos_offset_ = 0;      // libopenmpt position minus song time (grows per loop)
  bool end_at_start_ = false;  // a seek reached the end: the end is heard at offset 0
  std::uint64_t seeks_ = 0;    // counts seeked(); copied into each Frame, never reset
  std::bitset<kMaxChannels> audio_mute_;
  std::array<float, kMaxChannels> pan_hold_{};
  bool render_failed_ = false;  // render()/idle() threw for audio_gen_: do not call them again
  bool error_dirty_ = false;    // render_error_ changed and must be published
  RenderError render_error_;

  // --- guarded by ring_mutex_
  std::mutex ring_mutex_;
  FixedRing<Frame, kFrameRingCapacity> frames_;
  FixedRing<RowEvent, kRowRingCapacity> rows_;
  EndState end_;
  RenderError error_;

  // --- audio thread only
  std::vector<float> buffer_;
  FixedRing<Frame, 8> stage_frames_;
  FixedRing<RowEvent, kRowRingCapacity> stage_rows_;
  bool stage_end_dirty_ = false;

  EndState stage_end_;
  RenderError stage_error_;
  bool stage_error_dirty_ = false;
  bool device_down_ = false;  // the output failed (written by the audio thread only)
  TimePoint next_recover_{};

  std::atomic<bool> device_failed_{false};  // mirrors device_down_ for the UI thread
  std::atomic<bool> running_{true};
  std::thread thread_;
};

}  // namespace modconductor
