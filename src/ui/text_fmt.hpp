#pragma once

// Shared text helpers (reference: clamp, pad2, hex1, hex2, fmtTime, spark, noteName,
// chanList in docs/design/reference/engine.js). No FTXUI here.

#include <string>
#include <string_view>
#include <vector>

namespace modconductor::ui {

template <typename T>
constexpr T clamp(T v, T a, T b) {
  return v < a ? a : v > b ? b : v;
}

std::string pad2(int v);              // zero-padded to two digits
std::string hex1(int v);              // upper-case hex
std::string hex2(int v);              // upper-case hex, at least two digits
std::string fmtTime(double seconds);  // m:ss, seconds floored, negative -> 0:00

// One of the eight block glyphs for v in 0..1: index clamp(round(v*7), 0, 7).
std::string_view spark(double v);

// Pattern note (1 = C-0) as "A-3"; 0 -> "···", 97 -> "===".
std::string noteName(int n);

// Channel numbers as ranges: {1,2,3,13,14,17} -> "1-3,13-14,17".
std::string chanList(const std::vector<int>& cs);

}  // namespace modconductor::ui
