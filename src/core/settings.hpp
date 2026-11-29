#pragma once

// Settings: the config directory and the two small files in it.
//
//   $XDG_CONFIG_HOME/modconductor/   (else $HOME/.config/modconductor/)
//     config      key=value lines, '#' comments; volume=<0..1>; unknown keys
//                 are kept and written back (later: effect.<id>=<impl>)
//     favorites   one absolute path per line
//     effects     reserved for effects persistence (7.2)
//
// The directory is created only when saving. Without a usable HOME the
// settings live in memory only (one warning on stderr). Writes are atomic:
// <file>.tmp, then rename. No migration from the old cli-modplayer config.

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modconductor {

class Settings {
 public:
  // The directory from the environment, or nullopt when neither
  // XDG_CONFIG_HOME (absolute) nor HOME is set.
  static std::optional<std::filesystem::path> default_dir();

  // Loads from default_dir(); warns once on stderr when running in memory.
  static Settings load();
  // Loads from an explicit directory (nullopt = in memory). Never creates it.
  static Settings load_from(std::optional<std::filesystem::path> dir);

  Settings() = default;  // in memory, defaults

  bool in_memory() const { return !dir_; }
  const std::optional<std::filesystem::path>& dir() const { return dir_; }
  std::optional<std::filesystem::path> config_path() const;
  std::optional<std::filesystem::path> favorites_path() const;
  std::optional<std::filesystem::path> effects_path() const;

  double volume() const { return volume_; }
  void set_volume(double v);

  // Raw key access (volume is also stored as a key). set() ignores keys that are
  // empty, start with '#', or contain '=' or control bytes (line breaks
  // included); line breaks in values become spaces.
  std::optional<std::string> get(std::string_view key) const;
  void set(std::string_view key, std::string_view value);
  const std::map<std::string, std::string, std::less<>>& values() const { return values_; }

  const std::vector<std::filesystem::path>& favorites() const { return favorites_; }
  void set_favorites(std::vector<std::filesystem::path> paths);

  // Write the files (creating the directory). In memory these succeed and do
  // nothing. They return false and leave the old file intact on failure.
  bool save_config() const;
  bool save_favorites() const;
  bool save() const { return save_config() && save_favorites(); }

  // Helpers, exposed for tests.
  static double parse_volume(std::string_view text, double fallback = 1.0);
  static bool write_atomic(const std::filesystem::path& path, std::string_view contents);

 private:
  std::optional<std::filesystem::path> dir_;
  double volume_ = 1.0;
  std::map<std::string, std::string, std::less<>> values_;  // every key, including volume
  std::vector<std::filesystem::path> favorites_;
};

}  // namespace modconductor
