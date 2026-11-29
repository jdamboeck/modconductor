#pragma once

// Harmony panel (plan 5.4): the chord sounding now in the block font, its
// quality line, optional pitch-class bars and the song key on the top border.
// Port of `pHarmony` in docs/design/reference/panels.js. No FTXUI and no
// libopenmpt here.

#include <optional>
#include <string_view>

#include "ui/harmony.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {

// Draws the box and contents into `r`. `chord` empty = "(no pitched notes)". `key` may be empty.
void drawHarmony(CellGrid& g, const Rect& r, const std::optional<harmony::Chord>& chord,
                 std::string_view key);

class HarmonyPanel final : public Panel {
 public:
  PanelId id() const override { return PanelId::Harmony; }
  void draw(CellGrid& g, const Rect& r, const FrameModel& m) const override;
  Action hitTest(const Rect&, const MouseEvent&, const FrameModel&) const override { return {}; }
};

}  // namespace modconductor::ui
