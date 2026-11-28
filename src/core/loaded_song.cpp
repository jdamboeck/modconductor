#include "core/loaded_song.hpp"

#include <fstream>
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
