#include "core/player.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include <libopenmpt/libopenmpt.hpp>

namespace modconductor {
namespace {

// Upper bound of RowEvents one buffer can produce (one per sub-block + the start row).
constexpr int kMaxRowsPerBuffer = 64;

// A jump to the restart position this close to the song duration (or past
// it) is the song's end. The restart position itself tells it apart from an
// in-song backward jump (pattern loop, Bxx/Dxx back), which can land just as
// close to the end when rows are short.
// When the restart position is unknown, any backward jump this close to the
// end is taken for it.
constexpr double kWrapToleranceS = 0.05;

PlayerClock::duration seconds(double s) {
  return std::chrono::duration_cast<PlayerClock::duration>(std::chrono::duration<double>(s));
}

}  // namespace

Player::Player(std::unique_ptr<AudioOutput> output, PlayerOptions options)
    : out_(std::move(output)), opts_(std::move(options)) {
  if (!out_) out_ = std::make_unique<NullAudioOutput>();
  sample_rate_ = std::max(1, out_->sample_rate());
  buffer_frames_ = std::max(1, out_->buffer_frames());
  latency_s_ = out_->latency_s();
  if (!opts_.clock) opts_.clock = [] { return PlayerClock::now(); };
  // Keep the per-buffer row list within kMaxRowsPerBuffer.
  const int min_sub = (buffer_frames_ + kMaxRowsPerBuffer - 2) / (kMaxRowsPerBuffer - 1);
  opts_.sub_block_frames = std::clamp(opts_.sub_block_frames, std::max(1, min_sub), buffer_frames_);
  buffer_.assign(static_cast<std::size_t>(buffer_frames_) * 2, 0.0f);
  pan_hold_.fill(0.5f);
  thread_ = std::thread(&Player::audio_main, this);
}

Player::~Player() {
  running_.store(false, std::memory_order_release);
  out_->interrupt();
  if (thread_.joinable()) thread_.join();
}

bool Player::error() const { return device_failed_.load(std::memory_order_acquire) || out_->error(); }

// --- UI thread -------------------------------------------------------------

void Player::push_command(Command c) {
  c.generation = generation_;
  // The queue is drained every buffer; it is full only while the audio thread
  // is stalled. Then the newest seek waits in one pending slot (later seeks
  // replace it, so the order is kept and the newest is never lost).
  std::lock_guard<std::mutex> lk(pending_mutex_);
  if (!has_pending_.load(std::memory_order_relaxed) && commands_.try_push(c)) return;
  dropped_.fetch_add(1, std::memory_order_relaxed);
  pending_seek_ = c;
  has_pending_.store(true, std::memory_order_release);
}

void Player::publish_mute() {
  const std::uint32_t seq = mute_seq_.load(std::memory_order_relaxed);
  mute_seq_.store(seq + 1, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  for (std::size_t w = 0; w < kMuteWords; ++w) {
    std::uint64_t bits = 0;
    for (std::size_t b = 0; b < 64 && w * 64 + b < kMaxChannels; ++b) {
      if (mute_[w * 64 + b]) bits |= std::uint64_t{1} << b;
    }
    want_mute_[w].store(bits, std::memory_order_relaxed);
  }
  mute_seq_.store(seq + 2, std::memory_order_release);
}

bool Player::read_mute(std::bitset<kMaxChannels>& out) const {
  for (int attempt = 0; attempt < 4; ++attempt) {
    const std::uint32_t s1 = mute_seq_.load(std::memory_order_acquire);
    if ((s1 & 1u) != 0) continue;
    std::array<std::uint64_t, kMuteWords> words{};
    for (std::size_t w = 0; w < kMuteWords; ++w) words[w] = want_mute_[w].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (mute_seq_.load(std::memory_order_relaxed) != s1) continue;
    out.reset();
    for (std::size_t ch = 0; ch < kMaxChannels; ++ch) {
      if ((words[ch / 64] >> (ch % 64)) & 1u) out[ch] = true;
    }
    return true;
  }
  return false;  // the UI thread was mid-write; the next buffer reads it
}

void Player::swap(std::unique_ptr<LoadedSong> next) {
  if (next && next->module) {
    try {
      next->module->set_repeat_count(loop_ ? -1 : 0);
    } catch (const std::exception&) {
    }
  }
  const bool has_song = next && next->module;
  std::shared_ptr<const SongInfo> info = next ? next->info : nullptr;
  std::shared_ptr<const InstrumentArt> art = next ? next->art : nullptr;
  const int nch = next ? std::clamp(next->num_channels, 0, kMaxChannels) : 0;
  const std::uint64_t gen = generation_ + 1;
  {
    std::lock_guard<std::mutex> lk(graph_mutex_);  // held only for the exchange
    {
      // Cleared under the graph lock: the audio thread cannot publish rows of
      // the new generation before it takes that lock.
      std::lock_guard<std::mutex> rk(ring_mutex_);
      frames_.clear();
      rows_.clear();
      end_ = EndState{};
      error_ = RenderError{};
    }
    song_.swap(next);
    audio_gen_ = gen;
    audio_paused_ = false;
    audio_loop_ = loop_;
    audio_ended_ = false;
    end_dirty_ = false;
    pending_start_ = true;
    last_order_ = -1;
    last_row_ = -1;
    row_start_pos_ = 0;
    last_pattern_ = 0;
    in_tail_ = false;
    restart_order_ = -1;
    restart_row_ = -1;
    pos_offset_ = 0;
    end_at_start_ = false;
    audio_mute_.reset();
    want_paused_.store(false, std::memory_order_relaxed);  // a swap resets pause and mute
    // Published under the graph lock too, so the audio thread never reads the
    // old song's mask once it has taken the new song.
    mute_.reset();
    publish_mute();
    {
      std::lock_guard<std::mutex> pk(pending_mutex_);
      has_pending_.store(false, std::memory_order_relaxed);  // seeks of the old song
    }
    pan_hold_.fill(0.5f);
    render_failed_ = false;  // a new song clears a render error
    error_dirty_ = false;
    render_error_ = RenderError{};
  }
  generation_ = gen;
  paused_ = false;
  nch_ = has_song ? nch : 0;
  info_ = std::move(info);
  art_ = std::move(art);
  has_last_frame_ = false;
  next.reset();  // the old song dies here, on the caller's thread
}

Snapshot Player::snapshot(TimePoint now) {
  Snapshot s;
  s.has_song = nch_ > 0 || info_ != nullptr;
  s.paused = paused_;
  s.loop = loop_;
  s.song_generation = generation_;
  s.nch = nch_;
  s.volume = volume();
  s.dropped_commands = dropped_.load(std::memory_order_relaxed);
  const bool device = error();
  for (int ch = 0; ch < kMaxChannels; ++ch) s.mute[static_cast<std::size_t>(ch)] = mute_[static_cast<std::size_t>(ch)];

  EndState end;
  std::string render_msg;
  {
    std::lock_guard<std::mutex> lk(ring_mutex_);
    while (!frames_.empty()) {
      const Frame& f = frames_.front();
      if (f.generation != generation_) {
        frames_.pop_front();
      } else if (f.heard_at <= now) {
        last_frame_ = f;
        has_last_frame_ = true;
        frames_.pop_front();
      } else {
        break;
      }
    }
    while (!rows_.empty()) {
      const RowEvent& r = rows_.front();
      if (r.generation != generation_) {
        rows_.pop_front();
      } else if (r.heard_at <= now) {
        s.rows.push_back(r);
        rows_.pop_front();
      } else {
        break;
      }
    }
    end = end_;
    if (error_.valid && error_.generation == generation_) render_msg = error_.msg.text;
  }
  if (device) {
    s.error_kind = PlaybackError::device;
    s.error_generation = generation_;
    s.error_message = out_->error_message();
    if (s.error_message.empty()) s.error_message = "audio device error";
  } else if (!render_msg.empty()) {
    s.error_kind = PlaybackError::render;
    s.error_generation = generation_;
    s.error_message = std::move(render_msg);
  }
  s.error = s.error_kind != PlaybackError::none;

  if (s.has_song && has_last_frame_ && last_frame_.heard_at <= now) {
    s.has_frame = true;
    s.frame = last_frame_;
  }
  s.finished = s.has_song && !loop_ && end.valid && end.generation == generation_ && now >= end.heard_at;
  return s;
}

void Player::toggle_pause() {
  paused_ = !paused_;
  want_paused_.store(paused_, std::memory_order_release);
}

void Player::seek_order(int order) {
  Command c;
  c.type = CmdType::SeekOrder;
  c.value = order;
  push_command(c);
}

void Player::seek_seconds(double delta_s) {
  Command c;
  c.type = CmdType::SeekSeconds;
  c.seconds = delta_s;
  push_command(c);
}

void Player::set_volume(float v) {
  if (!std::isfinite(v)) return;
  volume_.store(std::clamp(v, 0.0f, 1.0f), std::memory_order_relaxed);
}

void Player::set_loop(bool on) {
  loop_ = on;
  want_loop_.store(on, std::memory_order_release);
}

void Player::set_mute(int ch, bool on) {
  if (ch < 0 || ch >= nch_) return;
  mute_[static_cast<std::size_t>(ch)] = on;
  publish_mute();
}

void Player::solo(const std::vector<int>& chs) {
  mute_.reset();
  if (!chs.empty()) {
    for (int ch = 0; ch < nch_; ++ch) mute_[static_cast<std::size_t>(ch)] = true;
    for (int ch : chs) {
      if (ch >= 0 && ch < nch_) mute_[static_cast<std::size_t>(ch)] = false;
    }
  }
  publish_mute();
}

// --- audio thread ----------------------------------------------------------

double Player::song_pos(openmpt::module_ext& m) const { return m.get_position_seconds() - pos_offset_; }

void Player::seeked(openmpt::module_ext& m) {
  ++seeks_;
  pos_offset_ = 0;
  end_at_start_ = false;  // libopenmpt's position is song time again after a seek
  in_tail_ = false;
  end_dirty_ = true;
  const int order = m.get_current_order();
  if (order >= 0 && order < m.get_num_orders()) {
    audio_ended_ = false;
    pending_start_ = true;
    return;
  }
  // The seek landed on the song end (libopenmpt reports order == num_orders).
  if (audio_loop_) {
    m.set_position_order_row(0, 0);
    audio_ended_ = false;
    pending_start_ = true;
  } else {
    audio_ended_ = true;
    end_at_start_ = true;  // the end is heard at the start of the next buffer
  }
}

void Player::apply_loop(bool on) {
  audio_loop_ = on;
  openmpt::module_ext* m = song_ ? song_->module.get() : nullptr;
  if (m == nullptr) return;
  m->set_repeat_count(on ? -1 : 0);
  if (on && (audio_ended_ || in_tail_)) {  // the song already ended: loop it as it would have
    int order = 0, row = 0;
    if (song_->restart_order >= 0) {
      order = song_->restart_order;
      row = song_->restart_row;
    } else if (restart_order_ >= 0 && restart_order_ < m->get_num_orders() && restart_row_ >= 0) {
      order = restart_order_;  // restart unknown: where libopenmpt rewound at the end
      row = restart_row_;
    }
    m->set_position_order_row(order, row);
    seeked(*m);
  }
}

void Player::apply_mute(const std::bitset<kMaxChannels>& mask) {
  audio_mute_ = mask;
  if (song_ && song_->module && song_->inter != nullptr) {
    const int n = std::min(song_->num_channels, kMaxChannels);
    for (int ch = 0; ch < n; ++ch) song_->inter->set_channel_mute_status(ch, mask[static_cast<std::size_t>(ch)]);
  }
}

void Player::apply_state() {
  audio_paused_ = want_paused_.load(std::memory_order_acquire);
  const bool loop = want_loop_.load(std::memory_order_acquire);
  if (loop != audio_loop_) {
    try {
      apply_loop(loop);
    } catch (const std::exception&) {
      // libopenmpt rejected it; the flag is kept.
    }
  }
  std::bitset<kMaxChannels> mask;
  if (read_mute(mask) && mask != audio_mute_) {
    try {
      apply_mute(mask);
    } catch (const std::exception&) {
    }
  }
}

void Player::apply_seek(const Command& c) {
  if (c.generation != audio_gen_) return;  // issued for a song that was swapped out
  openmpt::module_ext* m = song_ ? song_->module.get() : nullptr;
  if (m == nullptr) return;
  try {
    if (c.type == CmdType::SeekOrder) {
      if (c.value >= 0 && c.value < m->get_num_orders()) {
        m->set_position_order_row(c.value, 0);
        seeked(*m);
      }
    } else {
      const double dur = std::max(0.0, song_->duration_s);
      const double target = std::clamp(song_pos(*m) + c.seconds, 0.0, dur);
      m->set_position_seconds(target);
      seeked(*m);
    }
  } catch (const std::exception&) {
    // libopenmpt rejected the command; ignore it.
  }
}

void Player::drain_commands() {
  apply_state();
  Command c;
  while (commands_.try_pop(c)) apply_seek(c);
  if (has_pending_.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> lk(pending_mutex_, std::try_to_lock);
    if (lk.owns_lock() && has_pending_.load(std::memory_order_relaxed)) {
      const Command p = pending_seek_;
      has_pending_.store(false, std::memory_order_relaxed);
      lk.unlock();
      apply_seek(p);
    }
  }
}

bool Player::is_wrap(int order, int row, double row_start_raw) const {
  const double pos = row_start_raw - pos_offset_;  // song time where the new row was first seen
  if (pos < song_->duration_s - kWrapToleranceS) return false;
  if (song_->restart_order < 0) return true;  // restart position unknown
  return order == song_->restart_order && row == song_->restart_row;
}

void Player::note_row(int offset, double row_start_raw, PendingRow* rows, int& nrows, int cap) {
  openmpt::module_ext& m = *song_->module;
  const int order = m.get_current_order();
  const int row = m.get_current_row();
  if (order < 0 || order >= m.get_num_orders()) return;  // at the song end: not a row
  const bool start = pending_start_;
  if (!start) {
    if (in_tail_ || (order == last_order_ && row == last_row_)) return;
    const bool backward = order < last_order_ || (order == last_order_ && row < last_row_);
    if (backward && is_wrap(order, row, row_start_raw)) {
      if (!audio_loop_) {
        in_tail_ = true;  // libopenmpt rewound to its restart point while rendering the tail
        restart_order_ = order;
        restart_row_ = row;
        return;
      }
      // The song looped: libopenmpt's position keeps counting, so rebase it.
      // restart_time_s is precomputed off the audio thread: no libopenmpt query here.
      pos_offset_ = row_start_raw - song_->restart_time_s;
    }
  }
  const double row_start = std::max(0.0, row_start_raw - pos_offset_);
  pending_start_ = false;
  in_tail_ = false;
  last_order_ = order;
  last_row_ = row;
  last_pattern_ = m.get_current_pattern();
  row_start_pos_ = row_start;
  if (nrows >= cap) return;
  PendingRow& p = rows[nrows++];
  p.offset = offset;
  p.ev.generation = audio_gen_;
  p.ev.order = order;
  p.ev.pattern = last_pattern_;
  p.ev.row = row;
  p.ev.row_start_pos_s = row_start;
  p.ev.discontinuity = start;
}

int Player::render(float* out, int frames, Frame& f, PendingRow* rows, int& nrows) {
  openmpt::module_ext& m = *song_->module;
  int end_offset = -1;
  if (pending_start_) note_row(0, m.get_position_seconds(), rows, nrows, kMaxRowsPerBuffer);

  const int sub = opts_.sub_block_frames;
  for (int off = 0; off < frames;) {
    const int n = std::min(sub, frames - off);
    const double pos_before = m.get_position_seconds();
    const std::size_t got =
        m.read_interleaved_stereo(sample_rate_, static_cast<std::size_t>(n), out + static_cast<std::size_t>(off) * 2);
    if (got < static_cast<std::size_t>(n)) {
      // The song (and its tail) ended inside this sub-block.
      const int done = off + static_cast<int>(got);
      std::fill(out + static_cast<std::size_t>(done) * 2, out + static_cast<std::size_t>(frames) * 2, 0.0f);
      audio_ended_ = true;  // repeat count 0 and the song is over
      end_dirty_ = true;
      end_offset = done;
      break;
    }
    note_row(off, pos_before, rows, nrows, kMaxRowsPerBuffer);
    off += n;
  }

  f.generation = audio_gen_;
  f.order = m.get_current_order();
  f.pattern = m.get_current_pattern();
  f.row = m.get_current_row();
  f.speed = m.get_current_speed();
#if OPENMPT_API_VERSION_AT_LEAST(0, 7, 0)
  f.tempo = m.get_current_tempo2();
#else
  f.tempo = m.get_current_tempo();
#endif
  f.pos_s = std::clamp(song_pos(m), 0.0, std::max(0.0, song_->duration_s));
  f.row_start_pos_s = row_start_pos_;
  f.seeks = seeks_;
  const bool off_song = f.order < 0 || f.order >= m.get_num_orders();
  if (in_tail_ || end_offset >= 0 || off_song) {  // past the end the module reports its restart position
    f.order = last_order_;
    f.pattern = last_pattern_;
    f.row = last_row_;
  }
  f.nch = std::clamp(song_->num_channels, 0, kMaxChannels);
  for (int ch = 0; ch < f.nch; ++ch) {
    const auto i = static_cast<std::size_t>(ch);
    if (audio_mute_[i]) {
      f.vu_mono[i] = f.vu_l[i] = f.vu_r[i] = 0.0f;
    } else {
      f.vu_mono[i] = m.get_current_channel_vu_mono(ch);
      f.vu_l[i] = m.get_current_channel_vu_left(ch);
      f.vu_r[i] = m.get_current_channel_vu_right(ch);
    }
    if (song_->inter2 != nullptr) {
      pan_hold_[i] = static_cast<float>((song_->inter2->get_channel_panning(ch) + 1.0) / 2.0);
    } else {
      const float sum = f.vu_l[i] + f.vu_r[i];
      if (sum > 1e-4f) pan_hold_[i] = f.vu_r[i] / sum;  // hold the last value while silent
    }
    f.pan[i] = std::clamp(pan_hold_[i], 0.0f, 1.0f);
  }
  for (int ch = f.nch; ch < kMaxChannels; ++ch) {
    const auto i = static_cast<std::size_t>(ch);
    f.vu_mono[i] = f.vu_l[i] = f.vu_r[i] = 0.0f;
    f.pan[i] = 0.5f;
  }
  return end_offset;
}

void Player::idle(Frame& f, PendingRow* rows, int& nrows) {
  openmpt::module_ext& m = *song_->module;
  const int order = m.get_current_order();
  const bool on_song = !audio_ended_ && !in_tail_ && order >= 0 && order < m.get_num_orders();
  // A seek while paused: log its discontinuity row now (it is heard at the start of this buffer).
  if (on_song && pending_start_) note_row(0, m.get_position_seconds(), rows, nrows, kMaxRowsPerBuffer);
  const double dur = std::max(0.0, song_->duration_s);
  const bool same_song = f.generation == audio_gen_;
  f.generation = audio_gen_;
  f.seeks = seeks_;
  if (on_song) {
    f.order = order;
    f.pattern = m.get_current_pattern();
    f.row = m.get_current_row();
    f.speed = m.get_current_speed();
#if OPENMPT_API_VERSION_AT_LEAST(0, 7, 0)
    f.tempo = m.get_current_tempo2();
#else
    f.tempo = m.get_current_tempo();
#endif
    f.pos_s = std::clamp(song_pos(m), 0.0, dur);
    f.row_start_pos_s = row_start_pos_;
  } else {
    // Past the end: keep the last row; the module reports its restart position.
    if (!same_song || audio_ended_) {
      f.order = std::max(0, last_order_);
      f.pattern = last_pattern_;
      f.row = std::max(0, last_row_);
      f.row_start_pos_s = row_start_pos_;
    }
    if (audio_ended_) f.pos_s = dur;
  }
  f.nch = std::clamp(song_->num_channels, 0, kMaxChannels);
  for (int ch = 0; ch < kMaxChannels; ++ch) {
    const auto i = static_cast<std::size_t>(ch);
    f.vu_mono[i] = f.vu_l[i] = f.vu_r[i] = 0.0f;  // silent
    f.pan[i] = ch < f.nch ? std::clamp(pan_hold_[i], 0.0f, 1.0f) : 0.5f;
  }
}

void Player::fail_render(const char* what) {
  render_failed_ = true;
  render_error_.valid = true;
  render_error_.generation = audio_gen_;
  std::size_t n = 0;
  if (what != nullptr) {
    while (n + 1 < kErrorMessageSize && what[n] != '\0') {
      const char ch = what[n];
      render_error_.msg.text[n] = (static_cast<unsigned char>(ch) < 0x20) ? ' ' : ch;
      ++n;
    }
  }
  if (n == 0) {
    static constexpr char kFallback[] = "render failed";
    for (; n + 1 < sizeof kFallback; ++n) render_error_.msg.text[n] = kFallback[n];
  }
  render_error_.msg.text[n] = '\0';
  error_dirty_ = true;
}

void Player::publish(bool have_frame, const Frame& frame, const PendingRow* rows, int nrows, bool have_end,
                     const EndState& end, bool have_error, const RenderError& error) {
  if (have_frame) stage_frames_.push(frame);
  for (int i = 0; i < nrows; ++i) stage_rows_.push(rows[i].ev);
  if (have_end) {
    stage_end_ = end;
    stage_end_dirty_ = true;
  }
  if (have_error) {
    stage_error_ = error;
    stage_error_dirty_ = true;
  }

  std::unique_lock<std::mutex> lk(ring_mutex_, std::try_to_lock);
  if (!lk.owns_lock()) return;  // the UI is reading: push next buffer
  for (std::size_t i = 0; i < stage_frames_.size(); ++i) frames_.push(stage_frames_[i]);
  for (std::size_t i = 0; i < stage_rows_.size(); ++i) rows_.push(stage_rows_[i]);
  if (stage_end_dirty_) end_ = stage_end_;
  if (stage_error_dirty_) error_ = stage_error_;
  stage_frames_.clear();
  stage_rows_.clear();
  stage_end_dirty_ = false;
  stage_error_dirty_ = false;
}

void Player::audio_main() {
  const int frames = buffer_frames_;
  const double buffer_s = static_cast<double>(frames) / sample_rate_;
  PendingRow rows[kMaxRowsPerBuffer];
  Frame frame;

  while (running_.load(std::memory_order_acquire)) {
    int nrows = 0;
    bool rendered = false;
    bool have_frame = false;
    int end_offset = -1;
    bool have_end = false;
    EndState end;
    bool have_error = false;
    RenderError error;
    {
      std::unique_lock<std::mutex> lk(graph_mutex_, std::try_to_lock);
      if (lk.owns_lock()) {
        drain_commands();
        if (end_at_start_) {
          end_offset = 0;
          end_at_start_ = false;
        }
        if (device_down_ || render_failed_) {
          // Frozen: the device failed or the song's render threw. Nothing is
          // rendered (position, rows and meters stay), commands keep draining.
        } else if (song_ && song_->module && !audio_paused_ && !audio_ended_) {
          try {
            if (opts_.render_fault && opts_.render_fault()) throw std::runtime_error("injected render fault");
            end_offset = render(buffer_.data(), frames, frame, rows, nrows);
            rendered = true;
            have_frame = true;
          } catch (const std::exception& e) {
            nrows = 0;
            fail_render(e.what());
            // Like a pause: publish one silent frame (zero VU) so the meters fall.
            try {
              idle(frame, rows, nrows);
              have_frame = true;
            } catch (...) {
            }
            nrows = 0;
          }
        } else if (song_ && song_->module) {
          // Paused or finished: silence, but keep the position (and any seek) and zero VU current.
          try {
            if (opts_.render_fault && opts_.render_fault()) throw std::runtime_error("injected render fault");
            idle(frame, rows, nrows);
            have_frame = true;
          } catch (const std::exception& e) {
            nrows = 0;
            fail_render(e.what());
          }
        }
        if (error_dirty_) {
          have_error = true;
          error = render_error_;
          error_dirty_ = false;
        }
        if (end_dirty_) {
          have_end = true;
          end.generation = audio_gen_;
          end.valid = audio_ended_;
          end_dirty_ = false;
        }
      }
    }

    if (rendered) {
      const float gain = volume_.load(std::memory_order_relaxed);
      if (gain != 1.0f) {
        for (float& v : buffer_) v *= gain;
      }
    } else {
      std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    }

    const bool wrote = out_->write(buffer_.data(), frames);
    if (!wrote || out_->error()) {
      if (!device_down_) {
        device_down_ = true;
        device_failed_.store(true, std::memory_order_release);
        next_recover_ = opts_.clock() + seconds(opts_.recover_interval_s);
      }
      if (!wrote) {
        // This buffer was never heard: do not publish its frame or rows.
        have_frame = false;
        nrows = 0;
        std::this_thread::sleep_for(seconds(buffer_s));  // device failed: do not spin
      }
    }
    if (device_down_ && opts_.clock() >= next_recover_) {
      if (out_->recover()) {
        device_down_ = false;
        latency_s_ = out_->latency_s();  // the reopened device may differ
        device_failed_.store(false, std::memory_order_release);
      } else {
        next_recover_ = opts_.clock() + seconds(opts_.recover_interval_s);
      }
    }

    // heard_at of the end of this buffer; offsets inside it count back from there.
    const TimePoint base = opts_.clock() + seconds(latency_s_ + opts_.heard_at_trim_s);
    frame.heard_at = base;
    for (int i = 0; i < nrows; ++i) {
      rows[i].ev.heard_at = base + seconds(static_cast<double>(rows[i].offset - frames) / sample_rate_);
    }
    if (have_end && end.valid && end_offset >= 0) {
      end.heard_at = base + seconds(static_cast<double>(end_offset - frames) / sample_rate_);
    }
    publish(have_frame, frame, rows, nrows, have_end, end, have_error, error);
  }
}

}  // namespace modconductor
