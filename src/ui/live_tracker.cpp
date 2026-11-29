#include "ui/live_tracker.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace modconductor::ui {

namespace {

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool has_effect(const Cell& c) { return c.code[0] != '.' && c.code[0] != ' '; }

}  // namespace

LiveTracker::LiveTracker() = default;

const ChannelLive& LiveTracker::channel(int ch) const {
  static const ChannelLive kNone{};
  return ch >= 0 && ch < nch_ ? ch_[static_cast<std::size_t>(ch)] : kNone;
}

float LiveTracker::instFlash(int n) const {
  return n >= 1 && n <= kLiveMaxInstruments ? flash_[static_cast<std::size_t>(n)] : 0.0f;
}

float LiveTracker::instLevel(int n) const {
  float m = 0;
  for (int c = 0; c < nch_; ++c) {
    const ChannelLive& l = ch_[static_cast<std::size_t>(c)];
    if (l.ins == n) m = std::max(m, l.level);
  }
  return m;
}

void LiveTracker::reset_song_state() {
  for (int c = 0; c < kMaxChannels; ++c) {
    ChannelLive& l = ch_[static_cast<std::size_t>(c)];
    l.note = 0;
    l.ins = 0;
    l.on = false;
    l.triggers = 0;
  }
  mem_.fill(FxMemory{});
  flash_.fill(0.0f);
  log_.clear();
}

void LiveTracker::reset_all() {
  reset_song_state();
  for (ChannelLive& l : ch_) {
    l.level = 0;
    l.pan01 = 0.5f;
  }
  nch_ = 0;
  tick_ = 0;
}

void LiveTracker::process_row(const SongInfo& song, const RowEvent& ev) {
  if (ev.pattern < 0 || static_cast<std::size_t>(ev.pattern) >= song.patterns.size()) return;
  const Pattern& pat = song.patterns[static_cast<std::size_t>(ev.pattern)];
  if (ev.row < 0 || ev.row >= pat.rows) return;
  if (pat.cells.size() < static_cast<std::size_t>(pat.rows) * static_cast<std::size_t>(song.nch)) return;

  std::size_t nfx = 0;
  for (int c = 0; c < nch_; ++c) {
    const Cell& cell = song.cell(ev.pattern, ev.row, c);
    ChannelLive& l = ch_[static_cast<std::size_t>(c)];

    if (cell.ins) l.ins = cell.ins;
    bool note_on = false;
    if (cell.note >= 1 && cell.note <= 120 && l.ins) {
      l.note = cell.note;
      l.on = true;
      ++l.triggers;
      note_on = true;
      if (l.ins <= kLiveMaxInstruments) flash_[static_cast<std::size_t>(l.ins)] = 1.0f;
    } else if (cell.note == kNoteOff || cell.note == kNoteCut || cell.note == kNoteFade) {
      l.on = false;
    }

    if (!has_effect(cell)) continue;
    const int h1 = hex_digit(cell.code[1]), h2 = hex_digit(cell.code[2]);
    const std::uint8_t param =
        h1 >= 0 && h2 >= 0 ? static_cast<std::uint8_t>(h1 * 16 + h2) : cell.param;
    // describe() also updates the channel's effect memory (A00, 200 ...).
    const std::string text = describe(song.family, cell.code[0], param, mem_[static_cast<std::size_t>(c)]);
    auto& buf = desc_buf_[nfx];
    const std::size_t n = std::min(text.size(), buf.size());
    std::memcpy(buf.data(), text.data(), n);
    fx_[nfx] = ChannelEffect{c, note_on, std::string_view(cell.code, 3), std::string_view(buf.data(), n), l.ins};
    ++nfx;
  }
  log_.onRow(ev.row_start_pos_s, std::span<const ChannelEffect>(fx_.data(), nfx));
}

void LiveTracker::update(const Snapshot& snap, const std::shared_ptr<const SongInfo>& song,
                         TimePoint now) {
  if (!song || !snap.has_song) {
    reset_all();
    have_gen_ = false;
    song_ptr_ = nullptr;
    have_now_ = false;
    return;
  }
  if (!have_gen_ || snap.song_generation != gen_ || song.get() != song_ptr_) {
    reset_all();
    have_gen_ = true;
    gen_ = snap.song_generation;
    song_ptr_ = song.get();
    have_now_ = false;
  }
  nch_ = std::clamp(song->nch, 0, kMaxChannels);

  double dt = 0;
  if (have_now_) dt = std::max(0.0, std::chrono::duration<double>(now - last_now_).count());
  have_now_ = true;
  last_now_ = now;

  // Flashes decay first, so a note-on in this frame reads exactly 1.
  const auto fdecay = static_cast<float>(std::pow(kFlashRowDecay, dt / kFlashStepS));
  for (float& f : flash_) f *= fdecay;

  // Rows heard since the last frame, in order.
  for (const RowEvent& ev : snap.rows) {
    if (ev.generation != snap.song_generation) continue;
    if (ev.discontinuity) reset_song_state();  // seek: the reference's seek -> reset
    process_row(*song, ev);
  }

  // Levels, pan.
  const bool fresh = snap.has_frame && snap.frame.generation == snap.song_generation;
  const auto release = static_cast<float>(std::exp(-dt / kLevelReleaseS));
  for (int c = 0; c < nch_; ++c) {
    ChannelLive& l = ch_[static_cast<std::size_t>(c)];
    const auto i = static_cast<std::size_t>(c);
    const bool muted = snap.mute[i];
    const float vu = fresh && c < snap.frame.nch ? snap.frame.vu_mono[i] : 0.0f;
    l.level = muted ? 0.0f : std::max(vu, l.level * release);
    if (fresh && c < snap.frame.nch) l.pan01 = std::clamp(snap.frame.pan[i], 0.0f, 1.0f);
  }

  // Tick estimate: where the row started, extrapolated to now while playing.
  tick_ = 0;
  if (fresh) {
    const Frame& f = snap.frame;
    double pos = f.pos_s;
    if (!snap.paused && !snap.finished) {
      pos += std::max(0.0, std::chrono::duration<double>(now - f.heard_at).count());
    }
    if (f.tempo > 0 && f.speed > 0) {
      const double tick_s = 2.5 / f.tempo;
      const double t = std::floor((pos - f.row_start_pos_s) / tick_s);
      tick_ = static_cast<int>(std::clamp(t, 0.0, static_cast<double>(f.speed - 1)));
    }
  }
}

}  // namespace modconductor::ui
