#include "core/settings.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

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
    for_each_line(*text, [&](std::string_view line) {
      line = trim(line);
      if (line.empty() || line.front() == '#') return;
      const auto eq = line.find('=');
      if (eq == std::string_view::npos) return;
      const std::string_view key = trim(line.substr(0, eq));
      const std::string_view value = trim(line.substr(eq + 1));
      if (key.empty()) return;
      if (key == kVolumeKey) {
        s.set_volume(parse_volume(value, s.volume_));
      } else {
        s.values_[std::string(key)] = std::string(value);
      }
    });
  }

  if (auto text = read_text(*s.favorites_path())) {
    for_each_line(*text, [&](std::string_view line) {
      // Paths may contain spaces; only strip the line ending and blank lines.
      if (trim(line).empty()) return;
      s.favorites_.emplace_back(std::string(line));
    });
  }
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

void Settings::set_favorites(std::vector<fs::path> paths) { favorites_ = std::move(paths); }

bool Settings::write_atomic(const fs::path& path, std::string_view contents) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (ec) return false;
  fs::path tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    f.flush();
    if (!f) {
      f.close();
      fs::remove(tmp, ec);
      return false;
    }
  }
  fs::rename(tmp, path, ec);
  if (ec) {
    std::error_code ignore;
    fs::remove(tmp, ignore);
    return false;
  }
  return true;
}

bool Settings::save_config() const {
  if (!dir_) return true;
  std::string out = "# modconductor settings\n";
  for (const auto& [k, v] : values_) out += k + "=" + v + "\n";
  return write_atomic(*config_path(), out);
}

bool Settings::save_favorites() const {
  if (!dir_) return true;
  std::string out;
  for (const fs::path& p : favorites_) {
    const std::string s = p.string();
    if (trim(s).empty() || s.find('\n') != std::string::npos) continue;
    out += s + "\n";
  }
  return write_atomic(*favorites_path(), out);
}

}  // namespace modconductor
