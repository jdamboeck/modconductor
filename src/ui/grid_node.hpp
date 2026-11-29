#pragma once

// The only bridge between CellGrid and FTXUI: one node that copies a grid into the
// ftxui::Screen. FTXUI is used for terminal I/O only.

#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/node.hpp>

#include <functional>

#include "ui/cell_grid.hpp"

namespace modconductor::ui {

// The callback gets the node's size in cells and returns the grid to copy. It is
// called once per Render; the grid must stay valid until the call returns.
using GridProvider = std::function<const CellGrid&(int w, int h)>;

class GridNode : public ftxui::Node {
 public:
  explicit GridNode(GridProvider provider);

  void ComputeRequirement() override;
  void Render(ftxui::Screen& screen) override;

 private:
  GridProvider provider_;
};

ftxui::Element gridElement(GridProvider provider);

}  // namespace modconductor::ui
