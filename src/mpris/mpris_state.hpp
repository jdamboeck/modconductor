#pragma once

// What crosses between the UI thread and the MPRIS server thread: the state
// the UI publishes (MprisState) and the requests clients send back
// (MprisCommand). Plain data and a few pure string helpers; no sd-bus, no FTXUI.

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace modconductor {

enum class MprisStatus : std::uint8_t { Stopped, Paused, Playing };

struct MprisState {
  MprisStatus status = MprisStatus::Stopped;
  bool loop_track = false;  // LoopStatus: Track, else Playlist
  double volume = 1.0;      // 0..1
  bool has_song = false;    // CanPlay, CanPause, CanSeek; Metadata is empty without it
  bool can_go = false;      // CanGoNext, CanGoPrevious
  std::uint64_t generation = 0;  // the song generation: mpris:trackid
  std::string title;             // valid UTF-8
  std::string artist;            // valid UTF-8; empty = unknown
  std::string url;               // file:// URL; empty = unknown
  std::int64_t length_us = 0;    // <= 0 = unknown
  std::int64_t position_us = 0;  // never announced by PropertiesChanged
  std::uint64_t seek_serial = 0;  // grows with every position jump: Seeked

  // Everything except the position, i.e. whether the server has to be woken.
  bool same_but_position(const MprisState& o) const {
    return status == o.status && loop_track == o.loop_track && volume == o.volume && has_song == o.has_song &&
           can_go == o.can_go && generation == o.generation && title == o.title && artist == o.artist &&
           url == o.url && length_us == o.length_us && seek_serial == o.seek_serial;
  }
};

struct MprisCommand {
  enum class Type : std::uint8_t {
    Next,
    Previous,
    SetPaused,  // flag
    PlayPause,
    Stop,
    SeekRel,    // us = offset
    SeekAbs,    // us = position, generation = the track id it was sent for
    SetLoop,    // flag = loop the current song
    SetVolume,  // value
    Quit,
  };
  Type type = Type::Next;
  bool flag = false;
  double value = 0;
  std::int64_t us = 0;
  std::uint64_t generation = 0;
};

inline constexpr std::string_view kMprisTrackPrefix = "/org/modconductor/track/";

inline std::string mpris_track_path(std::uint64_t generation) {
  return std::string(kMprisTrackPrefix) + std::to_string(generation);
}

// The generation of a track id made by mpris_track_path, else nullopt.
inline std::optional<std::uint64_t> mpris_track_generation(std::string_view path) {
  if (!path.starts_with(kMprisTrackPrefix)) return std::nullopt;
  path.remove_prefix(kMprisTrackPrefix.size());
  std::uint64_t gen = 0;
  const char* end = path.data() + path.size();
  const auto [ptr, ec] = std::from_chars(path.data(), end, gen);
  if (path.empty() || ec != std::errc{} || ptr != end) return std::nullopt;
  return gen;
}

// Valid UTF-8 with every Unicode noncharacter (U+FDD0..U+FDEF and U+xxFFFE,
// U+xxFFFF) replaced by '?': sd-bus refuses to send a string holding one.
inline std::string mpris_text(std::string_view utf8) {
  std::string out;
  out.reserve(utf8.size());
  for (std::size_t i = 0; i < utf8.size();) {
    const auto lead = static_cast<unsigned char>(utf8[i]);
    const std::size_t len = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    char32_t cp = len == 1 ? lead : lead & (0x7Fu >> len);
    for (std::size_t k = 1; k < len && i + k < utf8.size(); ++k)
      cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3Fu);
    if ((cp >= 0xFDD0 && cp <= 0xFDEF) || (cp & 0xFFFE) == 0xFFFE) {
      out += '?';
    } else {
      out += utf8.substr(i, len);
    }
    i += len;
  }
  return out;
}

// "file://" + the absolute path with every byte outside the RFC 3986
// unreserved set (and '/') percent-encoded. Works on bytes, so names that are
// not valid UTF-8 still open.
inline std::string mpris_file_url(std::string_view absolute_path) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out = "file://";
  for (const char c : absolute_path) {
    const auto u = static_cast<unsigned char>(c);
    if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || c == '-' || c == '.' ||
        c == '_' || c == '~' || c == '/') {
      out += c;
    } else {
      out += '%';
      out += kHex[u >> 4];
      out += kHex[u & 15];
    }
  }
  return out;
}

}  // namespace modconductor
