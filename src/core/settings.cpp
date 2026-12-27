#include "core/settings.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>
#include <thread>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace modconductor {
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kVolumeKey = "volume";

std::string_view trim(std::string_view s) {
  const auto ws = " \t\r\n";
  const auto first = s.find_first_not_of(ws);
  if (first == std::string_view::npos) return {};
  const auto last = s.find_last_not_of(ws);
  return s.substr(first, last - first + 1);
}

std::string format_volume(double v) {
  // to_chars is locale-independent, like from_chars in parse_volume.
  char buf[32];
  const auto res = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 6);
  return std::string(buf, res.ptr);
}

std::optional<std::string> read_text(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

template <typename Fn>
void for_each_line(std::string_view text, Fn&& fn) {
  while (!text.empty()) {
    const auto nl = text.find('\n');
    std::string_view line = text.substr(0, nl);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    fn(line);
    if (nl == std::string_view::npos) break;
    text.remove_prefix(nl + 1);
  }
}

// Parses config text into key -> value, volume included as a plain key.
std::map<std::string, std::string, std::less<>> parse_config(std::string_view text) {
  std::map<std::string, std::string, std::less<>> out;
  for_each_line(text, [&](std::string_view line) {
    line = trim(line);
    if (line.empty() || line.front() == '#') return;
    const auto eq = line.find('=');
    if (eq == std::string_view::npos) return;
    const std::string_view key = trim(line.substr(0, eq));
    if (key.empty()) return;
    out[std::string(key)] = std::string(trim(line.substr(eq + 1)));
  });
  return out;
}

std::vector<fs::path> parse_favorites(std::string_view text) {
  std::vector<fs::path> out;
  for_each_line(text, [&](std::string_view line) {
    // Paths may contain spaces; only strip the line ending and blank lines.
    if (trim(line).empty()) return;
    out.emplace_back(std::string(line));
  });
  return out;
}

bool favorite_line_ok(const std::string& s) { return !trim(s).empty() && s.find('\n') == std::string::npos; }

// Advisory lock on <dir>/.lock, held for one read-modify-write. Released (and
// the descriptor closed) on destruction; flock locks die with the process.
class DirLock {
 public:
  DirLock(const fs::path& dir, std::chrono::milliseconds wait, bool* busy) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    fd_ = ::open((dir / ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd_ < 0) return;
    const auto deadline = std::chrono::steady_clock::now() + wait;
    for (;;) {
      if (::flock(fd_, LOCK_EX | LOCK_NB) == 0) {
        locked_ = true;
        return;
      }
      if (errno != EWOULDBLOCK && errno != EINTR) break;
      if (std::chrono::steady_clock::now() >= deadline) {
        if (busy != nullptr && errno == EWOULDBLOCK) *busy = true;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  ~DirLock() {
    if (fd_ >= 0) ::close(fd_);  // closing releases the flock
  }
  DirLock(const DirLock&) = delete;
  DirLock& operator=(const DirLock&) = delete;
  bool locked() const { return locked_; }

 private:
  int fd_ = -1;
  bool locked_ = false;
};

}  // namespace

std::optional<fs::path> Settings::default_dir() {
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  if (xdg != nullptr && *xdg != '\0' && fs::path(xdg).is_absolute())
    return (fs::path(xdg) / "modconductor").lexically_normal();
  const char* home = std::getenv("HOME");
  if (home != nullptr && *home != '\0')
    return (fs::path(home) / ".config" / "modconductor").lexically_normal();
  return std::nullopt;
}

Settings Settings::load() {
  auto dir = default_dir();
  if (!dir) {
    static std::atomic<bool> warned{false};
    if (!warned.exchange(true))
      std::fputs("modconductor: HOME is not set; settings and favourites are not saved\n", stderr);
  }
  return load_from(std::move(dir));
}

Settings Settings::load_from(std::optional<fs::path> dir) {
  Settings s;
  s.dir_ = std::move(dir);
  s.values_[std::string(kVolumeKey)] = format_volume(s.volume_);
  if (!s.dir_) return s;

  if (auto text = read_text(*s.config_path())) {
    for (auto& [key, value] : parse_config(*text)) {
      if (key == kVolumeKey) {
        s.set_volume(parse_volume(value, s.volume_));
      } else {
        s.values_[key] = std::move(value);
      }
    }
  }
  if (auto text = read_text(*s.favorites_path())) s.favorites_ = parse_favorites(*text);
  s.base_values_ = s.values_;
  s.base_favorites_ = s.favorites_;
  return s;
}

std::optional<fs::path> Settings::config_path() const {
  if (!dir_) return std::nullopt;
  return *dir_ / "config";
}

std::optional<fs::path> Settings::favorites_path() const {
  if (!dir_) return std::nullopt;
  return *dir_ / "favorites";
}

std::optional<fs::path> Settings::effects_path() const {
  if (!dir_) return std::nullopt;
  return *dir_ / "effects";
}

double Settings::parse_volume(std::string_view text, double fallback) {
  text = trim(text);
  double v = 0.0;
  const auto res = std::from_chars(text.data(), text.data() + text.size(), v);
  if (res.ec != std::errc() || res.ptr != text.data() + text.size() || !std::isfinite(v)) return fallback;
  return std::clamp(v, 0.0, 1.0);
}

void Settings::set_volume(double v) {
  if (!std::isfinite(v)) return;
  volume_ = std::clamp(v, 0.0, 1.0);
  values_[std::string(kVolumeKey)] = format_volume(volume_);
}

std::optional<std::string> Settings::get(std::string_view key) const {
  auto it = values_.find(key);
  if (it == values_.end()) return std::nullopt;
  return it->second;
}

void Settings::set(std::string_view key, std::string_view value) {
  key = trim(key);
  if (key.empty() || key.find('=') != std::string_view::npos || key.front() == '#') return;
  // A line break (or any other control byte) in a key would split it across
  // lines in the config file and could override another key on reload.
  for (char c : key) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F) return;
  }
  if (key == kVolumeKey) {
    set_volume(parse_volume(value, volume_));
    return;
  }
  std::string v(value);
  std::replace(v.begin(), v.end(), '\n', ' ');
  std::replace(v.begin(), v.end(), '\r', ' ');
  values_[std::string(key)] = std::move(v);
}

std::map<std::string, std::string> Settings::effect_impls() const {
  constexpr std::string_view prefix = "effect.";
  std::map<std::string, std::string> out;
  for (auto it = values_.lower_bound(prefix); it != values_.end() && it->first.starts_with(prefix); ++it)
    if (it->first.size() > prefix.size()) out.insert(*it);
  return out;
}

void Settings::set_favorites(std::vector<fs::path> paths) { favorites_ = std::move(paths); }

bool Settings::write_atomic(const fs::path& path, std::string_view contents) {
  static std::atomic<unsigned> counter{0};
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (ec) return false;
  // Unique per process and per call; a stale file from a crashed process with
  // the same pid is skipped by trying the next counter value.
  int fd = -1;
  fs::path tmp;
  for (int attempt = 0; attempt < 32 && fd < 0; ++attempt) {
    tmp = path;
    tmp += "." + std::to_string(static_cast<long long>(::getpid())) + "." + std::to_string(counter.fetch_add(1)) +
           ".tmp";
    fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0 && errno != EEXIST) return false;
  }
  if (fd < 0) return false;
  bool ok = true;
  const char* p = contents.data();
  std::size_t left = contents.size();
  while (left > 0 && ok) {
    const ssize_t n = ::write(fd, p, left);
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
    } else {
      p += n;
      left -= static_cast<std::size_t>(n);
    }
  }
  if (ok && ::fsync(fd) != 0) ok = false;
  if (::close(fd) != 0) ok = false;
  if (ok) {
    fs::rename(tmp, path, ec);
    if (ec) ok = false;
  }
  if (!ok) {
    std::error_code ignore;
    fs::remove(tmp, ignore);
  }
  return ok;
}

bool Settings::save_config_impl(std::chrono::milliseconds lock_wait, bool fail_if_locked) const {
  if (!dir_) return true;
  bool busy = false;
  DirLock lock(*dir_, lock_wait, &busy);
  if (!lock.locked() && fail_if_locked && busy) return false;

  std::map<std::string, std::string, std::less<>> out;
  if (lock.locked()) {
    if (auto text = read_text(*config_path())) out = parse_config(*text);
    for (const auto& [k, v] : values_) {
      const auto it = base_values_.find(k);
      if (it == base_values_.end() || it->second != v) out[k] = v;  // changed by this instance
    }
  } else {
    out = values_;  // no lock: save as is, without merging
  }
  std::string text = "# modconductor settings\n";
  for (const auto& [k, v] : out) text += k + "=" + v + "\n";
  if (!write_atomic(*config_path(), text)) return false;
  base_values_ = values_;
  return true;
}

bool Settings::save_favorites_impl(std::chrono::milliseconds lock_wait, bool fail_if_locked) const {
  if (!dir_) return true;
  bool busy = false;
  DirLock lock(*dir_, lock_wait, &busy);
  if (!lock.locked() && fail_if_locked && busy) return false;

  std::vector<fs::path> out;
  if (lock.locked()) {
    const std::set<fs::path> mine(favorites_.begin(), favorites_.end());
    const std::set<fs::path> base(base_favorites_.begin(), base_favorites_.end());
    std::set<fs::path> seen;
    if (auto text = read_text(*favorites_path())) {
      for (fs::path& p : parse_favorites(*text)) {
        const bool removed = base.count(p) != 0 && mine.count(p) == 0;  // removed by this instance
        if (!removed && seen.insert(p).second) out.push_back(std::move(p));
      }
    }
    for (const fs::path& p : favorites_)  // additions, appended
      if (base.count(p) == 0 && seen.insert(p).second) out.push_back(p);
  } else {
    out = favorites_;
  }
  std::string text;
  for (const fs::path& p : out) {
    const std::string s = p.string();
    if (favorite_line_ok(s)) text += s + "\n";
  }
  if (!write_atomic(*favorites_path(), text)) return false;
  base_favorites_ = favorites_;
  return true;
}

bool Settings::save_config(std::chrono::milliseconds lock_wait) const { return save_config_impl(lock_wait, false); }
bool Settings::save_favorites(std::chrono::milliseconds lock_wait) const {
  return save_favorites_impl(lock_wait, false);
}

bool Settings::try_save() const {
  return save_config_impl(std::chrono::milliseconds(0), true) && save_favorites_impl(std::chrono::milliseconds(0), true);
}

// --- SettingsAutosave -------------------------------------------------------------

SettingsAutosave::SettingsAutosave(Settings& settings, std::chrono::milliseconds delay)
    : settings_(settings), delay_(delay) {}

bool SettingsAutosave::finish(Clock::time_point now, bool changed) {
  if (changed) {
    // Debounce: the save is due `delay_` after the last change, but never
    // later than `kMaxWait` after the first, so a held volume key cannot
    // postpone it forever.
    if (!pending_) first_change_ = now;
    due_ = std::min(now + delay_, first_change_ + kMaxWait);
    pending_ = true;
  }
  if (!pending_ || now < due_) return false;
  if (!settings_.try_save()) {  // busy lock or failed write: try again after a pause
    due_ = now + std::chrono::milliseconds(200);
    return false;
  }
  pending_ = false;
  return true;
}

}  // namespace modconductor
