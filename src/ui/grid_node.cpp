#include "ui/grid_node.hpp"

#include <ftxui/dom/node.hpp>
#include <ftxui/screen/color.hpp>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/terminal.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

namespace modconductor::ui {
namespace {

// UTF-8 of a code point, cached so a frame does not rebuild strings per cell.
// Render runs on the UI thread only.
const std::string& glyph(char32_t cp) {
  thread_local std::unordered_map<char32_t, std::string> cache;
  auto it = cache.find(cp);
  if (it == cache.end()) {
    std::string s;
    appendUtf8(s, cp == 0 ? U' ' : cp);
    it = cache.emplace(cp, std::move(s)).first;
  }
  return it->second;
}

// FTXUI's own constructor downgrades RGB by a nearest search that merges the dark
// tokens (bg and head both land on 233); in 256-colour mode our own table is used.
ftxui::Color toColor(Rgb c, bool palette256) {
  if (palette256) return ftxui::Color::Palette256(xterm256Cached(c));
  return ftxui::Color::RGB(c.r, c.g, c.b);
}

}  // namespace

GridNode::GridNode(GridProvider provider) : provider_(std::move(provider)) {}

void GridNode::ComputeRequirement() {
  requirement_.min_x = 0;
  requirement_.min_y = 0;
  requirement_.flex_grow_x = 1;
  requirement_.flex_grow_y = 1;
  requirement_.flex_shrink_x = 1;
  requirement_.flex_shrink_y = 1;
}

void GridNode::Render(ftxui::Screen& screen) {
  const int w = box_.x_max - box_.x_min + 1;
  const int h = box_.y_max - box_.y_min + 1;
  if (w <= 0 || h <= 0) return;
  const CellGrid& grid = provider_(w, h);
  const int cw = std::min(w, grid.width());
  const int ch = std::min(h, grid.height());
  const bool palette256 = ftxui::Terminal::ColorSupport() == ftxui::Terminal::Color::Palette256;
  for (int y = 0; y < ch; ++y) {
    for (int x = 0; x < cw; ++x) {
      const Cell& c = grid.get(x, y);
      ftxui::Pixel& px = screen.PixelAt(box_.x_min + x, box_.y_min + y);
      if (c.ch == kCellCont) {
        px.character = "";  // FTXUI's convention: the cell after a full-width glyph is empty
      } else if (cellWidth(c.ch) == 2 && !(x + 1 < cw && grid.get(x + 1, y).ch == kCellCont)) {
        px.character = " ";  // its continuation lies outside the node
      } else {
        px.character = glyph(c.ch);
      }
      px.foreground_color = toColor(c.fg, palette256);
      px.background_color = toColor(c.bg, palette256);
      px.bold = false;
      px.dim = false;
      px.italic = false;
      px.underlined = false;
      px.underlined_double = false;
      px.strikethrough = false;
      px.blink = false;
      px.inverted = false;
      px.automerge = false;
    }
  }
}

ftxui::Element gridElement(GridProvider provider) {
  return std::make_shared<GridNode>(std::move(provider));
}

}  // namespace modconductor::ui
