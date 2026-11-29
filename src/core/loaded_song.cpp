#include "core/loaded_song.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include <libopenmpt/libopenmpt.hpp>
#include <iterator>
#include <span>
#include <stdexcept>
#include <streambuf>

namespace modconductor {
namespace {

// A streambuf that discards everything, so libopenmpt never writes to the terminal.
class NullBuf final : public std::streambuf {
 protected:
  int_type overflow(int_type c) override { return traits_type::not_eof(c); }
  std::streamsize xsputn(const char_type* /*s*/, std::streamsize n) override { return n; }
};

class NullStream final : public std::ostream {
 public:
  NullStream() : std::ostream(&buf_) {}

 private:
  NullBuf buf_;
};

// Before 0.8 libopenmpt has no get_restart_order/row. MODCONDUCTOR_RESTART_API
// can be set to 0 to build and test that path on a newer libopenmpt.
#ifndef MODCONDUCTOR_RESTART_API
#define MODCONDUCTOR_RESTART_API OPENMPT_API_VERSION_AT_LEAST(0, 8, 0)
#endif

// Fills restart_order/row/time_s. Runs at load time, off the audio thread.
void find_restart(LoadedSong& song, const std::vector<std::byte>& bytes) {
  song.restart_order = song.restart_row = -1;
  song.restart_time_s = 0.0;
  try {
#if MODCONDUCTOR_RESTART_API
    (void)bytes;
    openmpt::module_ext& m = *song.module;
    const int sub = std::max(0, m.get_selected_subsong());
    if (sub >= m.get_num_subsongs()) return;
    const int order = m.get_restart_order(sub);
    const int row = m.get_restart_row(sub);
    if (order < 0 || order >= m.get_num_orders() || row < 0) return;
    double t = 0.0;
    if (order != 0 || row != 0) {
      t = m.get_time_at_position(order, row);
      if (!std::isfinite(t) || t < 0.0) t = 0.0;
    }
#else
    // Render the end of the song once on a probe module with repeat count 0:
    // during the tail libopenmpt already reports its restart position.
    NullStream log;
    openmpt::module probe(static_cast<const void*>(bytes.data()), bytes.size(), log);
    const double dur = probe.get_duration_seconds();
    probe.set_repeat_count(0);
    probe.set_position_seconds(std::max(0.0, dur - 0.25));
    constexpr int kRate = 8000, kBlock = 128;
    float buf[kBlock];
    for (int i = 0; i < 60 * kRate / kBlock; ++i) {  // at most 60 s of tail
      if (probe.read(kRate, kBlock, buf) < static_cast<std::size_t>(kBlock)) break;
    }
    const int order = probe.get_current_order();
    const int row = probe.get_current_row();
    if (order < 0 || order >= probe.get_num_orders() || row < 0) return;
    probe.set_position_order_row(order, row);  // computes the song time there
    double t = probe.get_position_seconds();
    if (!std::isfinite(t) || t < 0.0 || (order == 0 && row == 0)) t = 0.0;
#endif
    song.restart_order = order;
    song.restart_row = row;
    song.restart_time_s = t;
  } catch (const std::exception&) {
    song.restart_order = song.restart_row = -1;  // unknown: Player falls back
    song.restart_time_s = 0.0;
  }
}

}  // namespace

std::unique_ptr<LoadedSong> LoadedSong::open(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot open file");
  std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (f.bad()) throw std::runtime_error("cannot read file");
  std::vector<std::byte> bytes(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) bytes[i] = static_cast<std::byte>(raw[i]);
  return from_bytes(std::move(bytes), path);
}

std::unique_ptr<LoadedSong> LoadedSong::from_bytes(std::vector<std::byte> bytes, std::string path) {
  if (bytes.empty()) throw std::runtime_error("empty file");

  auto song = std::make_unique<LoadedSong>();
  song->path = std::move(path);
  auto shared_bytes = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
  song->bytes = shared_bytes;
  song->log = std::make_unique<NullStream>();

  try {
    song->module = std::make_unique<openmpt::module_ext>(static_cast<const void*>(shared_bytes->data()),
                                                         shared_bytes->size(), *song->log);
  } catch (const std::exception&) {
    throw std::runtime_error("unsupported module");
  }

  song->inter = static_cast<openmpt::ext::interactive*>(song->module->get_interface(openmpt::ext::interactive_id));
  song->inter2 =
      static_cast<openmpt::ext::interactive2*>(song->module->get_interface(openmpt::ext::interactive2_id));

  song->num_channels = song->module->get_num_channels();
  song->duration_s = song->module->get_duration_seconds();
  find_restart(*song, *shared_bytes);

  // Art first, then SongInfo (it may read the art), before the module ever
  // reaches the audio thread.
  try {
    song->art = extract_instrument_art(std::span<const std::byte>(shared_bytes->data(), shared_bytes->size()));
  } catch (const std::exception&) {
    song->art = nullptr;  // art is decoration: a libxmp failure must not stop playback
  }
  if (!song->art) song->art = std::make_shared<const InstrumentArt>();
  song->info = build_song_info(*song->module, song->art.get());
  if (!song->info) song->info = std::make_shared<const SongInfo>();
  return song;
}

}  // namespace modconductor
