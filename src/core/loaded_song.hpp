#pragma once

// A module loaded and analysed off the audio thread, ready for Player::swap().
//
// LoadedSong::open() reads the file, builds the libopenmpt module_ext, fetches
// the `interactive` (mute) and `interactive2` (pan) interfaces, extracts the
// InstrumentArt and then builds the SongInfo. It runs on any worker thread,
// never on the audio thread. Once swapped into the Player, the module belongs
// to the audio thread: nothing else may call it.

#include <cstddef>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include <libopenmpt/libopenmpt_ext.hpp>

#include "core/song_info.hpp"
#include "core/xmp_art.hpp"

namespace modconductor {

struct LoadedSong {
  std::string path;
  // File bytes, kept for stems (M8) and export (M9).
  std::shared_ptr<const std::vector<std::byte>> bytes;
  // Silent log stream for libopenmpt; declared before `module` so it outlives it.
  std::unique_ptr<std::ostream> log;
  std::unique_ptr<openmpt::module_ext> module;
  openmpt::ext::interactive* inter = nullptr;    // may be null: guard every use
  openmpt::ext::interactive2* inter2 = nullptr;  // may be null: guard every use
  std::shared_ptr<const SongInfo> info;
  std::shared_ptr<const InstrumentArt> art;
  // Read at load time so the UI never has to ask the module.
  int num_channels = 0;
  double duration_s = 0.0;
  // Where a looping song resumes after its last row (the selected subsong's
  // restart position) and the song time there, precomputed so the audio
  // thread never asks libopenmpt at a wrap. From get_restart_order/row on
  // libopenmpt 0.8+; before 0.8 from rendering the song's end once on a probe
  // module. -1/-1 (and 0) when it cannot be found.
  int restart_order = -1;
  int restart_row = -1;
  double restart_time_s = 0.0;

  // Throws std::runtime_error with a short message when the file cannot be
  // read or is not a supported module.
  static std::unique_ptr<LoadedSong> open(const std::string& path);

  // Same as open(), from bytes already in memory (`path` is only a label).
  static std::unique_ptr<LoadedSong> from_bytes(std::vector<std::byte> bytes, std::string path = {});
};

}  // namespace modconductor
