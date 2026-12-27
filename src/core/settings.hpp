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
// <file>.<pid>.<counter>.tmp, fsync, then rename. No migration from the old
// cli-modplayer config.
//
// Several instances may run on one directory. Settings remembers what it
// loaded (or last saved); a save re-reads the files under an flock on
// <dir>/.lock and writes the on-disk state plus only this instance's own
// changes (see save_config / save_favorites).

#include <chrono>
#include <cstdint>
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
  // The "effect.<id>" keys (full key -> implementation), for EffectRegistry.
  std::map<std::string, std::string> effect_impls() const;

  const std::vector<std::filesystem::path>& favorites() const { return favorites_; }
  void set_favorites(std::vector<std::filesystem::path> paths);

  // Write the files (creating the directory). In memory these succeed and do
  // nothing. They return false and leave the old file intact on failure.
  //
  // Merge: the files are re-read under an advisory lock and
  //  - config: the on-disk value wins, except for keys this instance changed
  //    since it loaded or last saved;
  //  - favourites: the on-disk list (its order) plus this instance's additions
  //    (appended) minus its removals.
  // If the lock is not obtained within `lock_wait` the file is written from
  // this instance's state without merging. This instance's own view is not
  // changed by a save.
  bool save_config(std::chrono::milliseconds lock_wait = std::chrono::milliseconds(1000)) const;
  bool save_favorites(std::chrono::milliseconds lock_wait = std::chrono::milliseconds(1000)) const;
  bool save() const { return save_config() && save_favorites(); }

  // Like save() but never waits: if another process holds the lock nothing is
  // written and false is returned, so the caller retries later.
  bool try_save() const;

  // Helpers, exposed for tests.
  static double parse_volume(std::string_view text, double fallback = 1.0);
  static bool write_atomic(const std::filesystem::path& path, std::string_view contents);

 private:
  std::optional<std::filesystem::path> dir_;
  double volume_ = 1.0;
  std::map<std::string, std::string, std::less<>> values_;  // every key, including volume
  std::vector<std::filesystem::path> favorites_;

  // What this instance last loaded or saved: the base for "what did I change".
  mutable std::map<std::string, std::string, std::less<>> base_values_;
  mutable std::vector<std::filesystem::path> base_favorites_;

  bool save_config_impl(std::chrono::milliseconds lock_wait, bool fail_if_locked) const;
  bool save_favorites_impl(std::chrono::milliseconds lock_wait, bool fail_if_locked) const;
};

// Debounced autosave, driven from the UI thread once per frame. Not thread
// safe; the audio thread never touches it. `tick` copies the observed state
// into Settings when it differs from the last observation, and writes it at
// most once per `delay` after the last change. A save that finds the lock busy
// is retried on the next tick.
class SettingsAutosave {
 public:
  using Clock = std::chrono::steady_clock;

  explicit SettingsAutosave(Settings& settings, std::chrono::milliseconds delay = std::chrono::milliseconds(1000));

  // `fav_revision` changes whenever the favourites do; the list is read
  // through `favourites` only then. Returns true when a save was attempted
  // and succeeded on this tick.
  template <typename FavFn>
  bool tick(Clock::time_point now, double volume, bool hide_empty, std::uint64_t fav_revision, FavFn&& favourites) {
    if (!seen_) {  // the first observation is the loaded state: nothing to save
      seen_ = true;
      volume_ = volume;
      hide_empty_ = hide_empty;
      fav_revision_ = fav_revision;
      return false;
    }
    bool changed = false;
    if (volume != volume_) {
      volume_ = volume;
      settings_.set_volume(volume);
      changed = true;
    }
    if (hide_empty != hide_empty_) {
      hide_empty_ = hide_empty;
      settings_.set("instruments.hide_empty", hide_empty ? "1" : "0");
      changed = true;
    }
    if (fav_revision != fav_revision_) {
      fav_revision_ = fav_revision;
      settings_.set_favorites(favourites());
      changed = true;
    }
    return finish(now, changed);
  }

  bool pending() const { return pending_; }

 private:
  bool finish(Clock::time_point now, bool changed);

  Settings& settings_;
  std::chrono::milliseconds delay_;
  bool seen_ = false;
  bool pending_ = false;
  Clock::time_point due_{};
  Clock::time_point first_change_{};
  static constexpr std::chrono::milliseconds kMaxWait{5000};  // cap for a held key
  double volume_ = 1.0;
  bool hide_empty_ = false;
  std::uint64_t fav_revision_ = 0;
};

}  // namespace modconductor
