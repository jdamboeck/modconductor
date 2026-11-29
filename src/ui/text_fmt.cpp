#include "ui/text_fmt.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace modconductor::ui {

std::string pad2(int v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%s%d", v >= 0 && v < 10 ? "0" : "", v);
  return buf;
}

std::string hex1(int v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%X", static_cast<unsigned>(v));
  return buf;
}

std::string hex2(int v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02X", static_cast<unsigned>(v));
  return buf;
}

std::string fmtTime(double seconds) {
  const long s = std::isfinite(seconds) && seconds > 0 ? static_cast<long>(std::floor(std::min(seconds, 1e9))) : 0;
  char buf[32];
  std::snprintf(buf, sizeof buf, "%ld:%02ld", s / 60, s % 60);
  return buf;
}

std::string_view spark(double v) {
  static constexpr std::string_view kSpark[8] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
  int i = 0;
  if (std::isfinite(v)) i = static_cast<int>(clamp(std::floor(v * 7.0 + 0.5), 0.0, 7.0));
  return kSpark[i];
}

std::string noteName(int n) {
  static constexpr const char* kNames[12] = {"C-", "C#", "D-", "D#", "E-", "F-",
                                             "F#", "G-", "G#", "A-", "A#", "B-"};
  if (n <= 0) return "···";
  if (n == 97) return "===";
  n -= 1;
  return std::string(kNames[n % 12]) + std::to_string(n / 12);
}

std::string chanList(const std::vector<int>& cs) {
  std::string out;
  std::size_t i = 0;
  while (i < cs.size()) {
    std::size_t j = i;
    while (j + 1 < cs.size() && cs[j + 1] == cs[j] + 1) ++j;
    if (!out.empty()) out += ',';
    out += std::to_string(cs[i]);
    if (j > i) out += '-' + std::to_string(cs[j]);
    i = j + 1;
  }
  return out;
}

}  // namespace modconductor::ui
