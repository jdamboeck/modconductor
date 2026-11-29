// Harmony panel (plan 5.4). Port of `pHarmony` in docs/design/reference/panels.js.

#include "ui/panels/harmony.hpp"

#include <algorithm>
#include <array>

#include "ui/live_tracker.hpp"

namespace modconductor::ui {

void drawHarmony(CellGrid& g, const Rect& r, const std::optional<harmony::Chord>& chord,
                 std::string_view key) {
  if (!drawable(r)) return;
  g.box(r.x, r.y, r.w, r.h, "Harmony", pal::line, pal::acc, key);
  const ClipScope clip(g, ClipRect{r.x + 1, r.y + 1, r.w - 2, r.h - 2});
  if (!chord) {
    g.text(r.x + 3, r.y + 2, "(no pitched notes)", pal::dim);
    return;
  }
  const harmony::Chord& c = *chord;
  harmony::drawBigText(g, r.x + 3, r.y + 2, harmony::chordName(c), pal::hi);
  g.text(r.x + 3, r.y + 8, harmony::chordLine(c), pal::dim, {}, r.w - 6);
  if (r.h < 15) return;

  const int pcw = std::max(2, (r.w - 4) / 12);
  for (int p = 0; p < 12; ++p) {
    const double v = c.w[static_cast<std::size_t>(p)] / std::max(0.3, c.tot);
    const int x = r.x + 2 + p * pcw;
    const bool in_chord = c.isTone(p);
    for (int row = 0; row < 3; ++row) {
      const double lvl = std::clamp(v * 3 - (2 - row), 0.0, 1.0);
      const char* bar = lvl > 0.66 ? "██" : lvl > 0.33 ? "▄▄" : lvl > 0 ? "▁▁" : "  ";
      g.text(x, r.y + r.h - 5 + row, bar, in_chord ? pal::acc : pal::dim);
    }
    g.text(x, r.y + r.h - 2, harmony::kPitchNames[static_cast<std::size_t>(p)],
           in_chord ? pal::hi : pal::dim);
  }
}

void HarmonyPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  std::array<harmony::ChordVoice, kMaxChannels> voices;
  std::size_t n = 0;
  if (m.live) {
    for (const ChannelLive& ch : m.live->channels()) {
      if (n >= voices.size()) break;
      const bool drum =
          m.song && std::binary_search(m.song->drums.begin(), m.song->drums.end(), ch.ins);
      voices[n++] = {ch.note, ch.level, drum};
    }
  }
  const auto chord = harmony::detectChord(std::span<const harmony::ChordVoice>(voices.data(), n));
  drawHarmony(g, r, chord, m.song ? std::string_view(m.song->key) : std::string_view());
}

}  // namespace modconductor::ui
