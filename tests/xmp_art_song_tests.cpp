// "Cydonian Sky" by dubmood (XM): static instrument art must match the 18ch snapshots.
// Skips (exit 77) when MODCONDUCTOR_TEST_SONG is unset.

#include <cstddef>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/xmp_art.hpp"
#include "support/check.hpp"
#include "support/song.hpp"

using namespace modconductor;

namespace {
std::string u8(const std::u32string& s) {
  std::string o;
  for (char32_t c : s) {
    if (c < 0x80) {
      o.push_back(static_cast<char>(c));
    } else {
      o.push_back(static_cast<char>(0xE0 | (c >> 12)));
      o.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
      o.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
  }
  return o;
}
}  // namespace

int main() {
  const auto path = require_test_song();
  std::ifstream f(path, std::ios::binary);
  std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  std::vector<std::byte> bytes(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) bytes[i] = static_cast<std::byte>(raw[i]);

  auto art = extract_instrument_art(bytes);
  REQUIRE(art->inst.size() >= 8);

  const char* wave14[8] = {"▆▆▆▆▆▆▆▂▂▂▂▂▂▂", "████████▁▁▁▁▁▁", "▆▆▆▆▆▆▆▄▄▄▄▄▄▄", "▆▆▆▆▆▆▆▂▂▂▂▂▂▂",
                           "▅▇▇▆▅▄▃▃▃▂▂▁▁▁",   "▅▇▄▆▅▆▅▄▅▃▃▅▂▃",   "█████████▇███▇",   "▁▅▇▆▇▆▄▅▄▄▄▃▃▃"};
  const char* wave6[8] = {"▆▆▆▂▂▂", "████▁▁", "▆▆▆▄▄▄", "▆▆▆▂▂▂", "▅▆▄▃▁▁", "▅█▆▄▃▃", "█████▅", "▁▇▆▅▄▃"};
  const char* env8[8] = {"██▅▂▃▃▃▂", "██▅▂▃▃▃▂", "██▅▂▃▃▃▂", "██▅▂▃▃▃▂",
                         "────────", "▆█▅▂▃▃▃▂", "█▂▂▂▁▁▁▁", "────────"};
  const int frames[8] = {14, 14, 14, 14, 1962, 628, 1773, 1340};

  for (int i = 0; i < 8; ++i) {
    const auto& e = art->inst[static_cast<std::size_t>(i)];
    CHECK(e.has_art);
    CHECK_EQ(e.loop, i < 4);
    CHECK_EQ(e.frames, frames[i]);
    CHECK_EQ(e.bits, 8);
    CHECK_EQ(u8(wave_glyphs(e, 14)), std::string(wave14[i]));
    CHECK_EQ(u8(wave_glyphs(e, 6)), std::string(wave6[i]));
    CHECK_EQ(u8(env_glyphs(e, 8)), std::string(env8[i]));
  }
  CHECK_EQ(bits_label(*art), std::string("8-bit"));
  CHECK_EQ(kb_label(total_bytes(*art)), std::string("5.6 KB"));
  return check::report();
}
