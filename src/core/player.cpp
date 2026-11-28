#include "core/player.hpp"

#include <algorithm>
#include <cmath>

#include <libopenmpt/libopenmpt.hpp>

namespace modconductor {
namespace {

// Upper bound of RowEvents one buffer can produce (one per sub-block + the start row).
constexpr int kMaxRowsPerBuffer = 64;

// A backward (order,row) jump this close to the song duration (or past it) is
// the song's end: libopenmpt jumped to its restart position. An in-song jump
// (pattern loop, Bxx/Dxx back) always leaves at least the rows after its
// target to play, so it happens earlier.
constexpr double kWrapToleranceS = 0.05;

PlayerClock::duration seconds(double s) {
  return std::chrono::duration_cast<PlayerClock::duration>(std::chrono::duration<double>(s));
}

// Song time at the start of (order,row); 0 when libopenmpt cannot tell.
double song_time_at(openmpt::module_ext& m, int order, int row) {
  if (order == 0 && row == 0) return 0.0;
#if OPENMPT_API_VERSION_AT_LEAST(0, 8, 0)
  const double t = m.get_time_at_position(order, row);
  if (std::isfinite(t) && t >= 0.0) return t;
#else
  (void)m;
#endif
  return 0.0;
}

// Where a looping song resumes after its last row; (0,0) when unknown.
void restart_position(openmpt::module_ext& m, int seen_order, int seen_row, int& order, int& row) {
  order = 0;
  row = 0;
#if OPENMPT_API_VERSION_AT_LEAST(0, 8, 0)
  const int sub = std::max(0, m.get_selected_subsong());
  if (sub < m.get_num_subsongs()) {
    order = m.get_restart_order(sub);
    row = m.get_restart_row(sub);
    if (order >= 0 && order < m.get_num_orders() && row >= 0) return;
  }
#endif
  // Older libopenmpt: the position it reported when it rewound at the end, if seen.
  if (seen_order >= 0 && seen_order < m.get_num_orders() && seen_row >= 0) {
    order = seen_order;
    row = seen_row;
  } else {
    order = 0;
    row = 0;
  }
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

bool Player::error() const { return out_->error(); }

// --- UI thread -------------------------------------------------------------

void Player::push_command(Command c) {
  c.generation = generation_;
  // The queue is drained every buffer; a full queue (256 pending commands)
  // means the audio thread is stalled, and the command is dropped.
  (void)commands_.try_push(c);
}

void Player::push_mute_mask() {
  Command c;
  c.type = CmdType::SetMuteMask;
  c.mask = mute_;
  push_command(c);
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
    pan_hold_.fill(0.5f);
  }
  generation_ = gen;
  paused_ = false;
  mute_.reset();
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
  s.error = error();
  for (int ch = 0; ch < kMaxChannels; ++ch) s.mute[static_cast<std::size_t>(ch)] = mute_[static_cast<std::size_t>(ch)];

  EndState end;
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
  }

  if (s.has_song && has_last_frame_ && last_frame_.heard_at <= now) {
    s.has_frame = true;
    s.frame = last_frame_;
  }
  s.finished = s.has_song && !loop_ && end.valid && end.generation == generation_ && now >= end.heard_at;
  return s;
}

void Player::toggle_pause() {
  paused_ = !paused_;
  Command c;
  c.type = CmdType::SetPaused;
  c.flag = paused_;
  push_command(c);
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
  Command c;
  c.type = CmdType::SetLoop;
  c.flag = on;
  push_command(c);
}

void Player::set_mute(int ch, bool on) {
  if (ch < 0 || ch >= nch_) return;
  mute_[static_cast<std::size_t>(ch)] = on;
  push_mute_mask();
}

void Player::solo(const std::vector<int>& chs) {
  mute_.reset();
  if (!chs.empty()) {
    for (int ch = 0; ch < nch_; ++ch) mute_[static_cast<std::size_t>(ch)] = true;
    for (int ch : chs) {
      if (ch >= 0 && ch < nch_) mute_[static_cast<std::size_t>(ch)] = false;
    }
  }
  push_mute_mask();
}

// --- audio thread ----------------------------------------------------------

double Player::song_pos(openmpt::module_ext& m) const { return m.get_position_seconds() - pos_offset_; }

void Player::seeked(openmpt::module_ext& m) {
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

void Player::drain_commands() {
  Command c;
  while (commands_.try_pop(c)) {
    if (c.generation != audio_gen_) continue;  // issued for a song that was swapped out
    openmpt::module_ext* m = song_ ? song_->module.get() : nullptr;
    try {
      switch (c.type) {
        case CmdType::SetPaused:
          audio_paused_ = c.flag;
          break;
        case CmdType::SeekOrder:
          if (m != nullptr && c.value >= 0 && c.value < m->get_num_orders()) {
            m->set_position_order_row(c.value, 0);
            seeked(*m);
          }
          break;
        case CmdType::SeekSeconds:
          if (m != nullptr) {
            const double dur = std::max(0.0, song_->duration_s);
            const double target = std::clamp(song_pos(*m) + c.seconds, 0.0, dur);
            m->set_position_seconds(target);
            seeked(*m);
          }
          break;
        case CmdType::SetLoop:
          audio_loop_ = c.flag;
          if (m != nullptr) {
            m->set_repeat_count(c.flag ? -1 : 0);
            if (c.flag && (audio_ended_ || in_tail_)) {  // the song already ended: loop it as it would have
              int order = 0, row = 0;
              restart_position(*m, restart_order_, restart_row_, order, row);
              m->set_position_order_row(order, row);
              seeked(*m);
            }
          }
          break;
        case CmdType::SetMuteMask: {
          audio_mute_ = c.mask;
          if (m != nullptr && song_->inter != nullptr) {
            const int n = std::min(song_->num_channels, kMaxChannels);
            for (int ch = 0; ch < n; ++ch) song_->inter->set_channel_mute_status(ch, c.mask[static_cast<std::size_t>(ch)]);
          }
          break;
        }
      }
    } catch (const std::exception&) {
      // libopenmpt rejected the command; ignore it.
    }
  }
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
    if (backward && song_pos(m) >= song_->duration_s - kWrapToleranceS) {
      if (!audio_loop_) {
        in_tail_ = true;  // libopenmpt rewound to its restart point while rendering the tail
        restart_order_ = order;
        restart_row_ = row;
        return;
      }
      // The song looped: libopenmpt's position keeps counting, so rebase it.
      pos_offset_ = row_start_raw - song_time_at(m, order, row);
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

void Player::publish(bool have_frame, const Frame& frame, const PendingRow* rows, int nrows, bool have_end,
                     const EndState& end) {
  if (have_frame) stage_frames_.push(frame);
  for (int i = 0; i < nrows; ++i) stage_rows_.push(rows[i].ev);
  if (have_end) {
    stage_end_ = end;
    stage_end_dirty_ = true;
  }

  std::unique_lock<std::mutex> lk(ring_mutex_, std::try_to_lock);
  if (!lk.owns_lock()) return;  // the UI is reading: push next buffer
  for (std::size_t i = 0; i < stage_frames_.size(); ++i) frames_.push(stage_frames_[i]);
  for (std::size_t i = 0; i < stage_rows_.size(); ++i) rows_.push(stage_rows_[i]);
  if (stage_end_dirty_) end_ = stage_end_;
  stage_frames_.clear();
  stage_rows_.clear();
  stage_end_dirty_ = false;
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
    {
      std::unique_lock<std::mutex> lk(graph_mutex_, std::try_to_lock);
      if (lk.owns_lock()) {
        drain_commands();
        if (end_at_start_) {
          end_offset = 0;
          end_at_start_ = false;
        }
        if (song_ && song_->module && !audio_paused_ && !audio_ended_) {
          try {
            end_offset = render(buffer_.data(), frames, frame, rows, nrows);
            rendered = true;
            have_frame = true;
          } catch (const std::exception&) {
            nrows = 0;
          }
        } else if (song_ && song_->module) {
          // Paused or finished: silence, but keep the position (and any seek) and zero VU current.
          try {
            idle(frame, rows, nrows);
            have_frame = true;
          } catch (const std::exception&) {
            nrows = 0;
          }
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

    if (!out_->write(buffer_.data(), frames)) {
      std::this_thread::sleep_for(seconds(buffer_s));  // device failed: do not spin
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
    publish(have_frame, frame, rows, nrows, have_end, end);
  }
}

}  // namespace modconductor
