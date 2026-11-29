// drawFrame with no song (1.3): at the 7 snapshot sizes x mapRows {4, 7},
// every box corner, border and title, and the hint-row tier label, match
// docs/design/snapshots/{4ch,18ch}/*.txt. Tiny terminals never crash or draw
// outside the grid. Needs no song.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

using Screen = std::vector<std::u32string>;

std::u32string decode(const std::string& s) {
  std::u32string out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(decodeUtf8(s, i));
  return out;
}

Screen loadSnapshot(const std::string& path) {
  std::ifstream f(path);
  REQUIRE(f.good());
  Screen lines;
  std::string line;
  while (std::getline(f, line)) lines.push_back(decode(line));
  return lines;
}

Screen gridLines(const CellGrid& g) {
  Screen lines;
  std::istringstream in(g.toString());
  std::string line;
  while (std::getline(in, line)) lines.push_back(decode(line));
  return lines;
}

char32_t at(const Screen& s, int x, int y) {
  if (y < 0 || y >= static_cast<int>(s.size()) || x < 0 || x >= static_cast<int>(s[y].size())) return U'\0';
  return s[y][x];
}

std::u32string span(const Screen& s, int x, int y, int n) {
  std::u32string out;
  for (int i = 0; i < n; ++i) out.push_back(at(s, x + i, y));
  return out;
}

std::string utf8(const std::u32string& s) {
  std::string out;
  for (char32_t c : s) appendUtf8(out, c);
  return out;
}

std::set<std::pair<int, int>> find(const Screen& s, char32_t c) {
  std::set<std::pair<int, int>> out;
  for (int y = 0; y < static_cast<int>(s.size()); ++y)
    for (int x = 0; x < static_cast<int>(s[y].size()); ++x)
      if (s[y][x] == c) out.insert({x, y});
  return out;
}

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

const char* titleOf(PanelId id) {
  switch (id) {
    case PanelId::Playlist: return "Playlist";
    case PanelId::SongMap: return "Song map";
    case PanelId::Instruments: return "Instruments";
    case PanelId::Stage: return "Stereo stage";
    case PanelId::Harmony: return "Harmony";
    case PanelId::Pulse: return "Pulse";
    case PanelId::Log: return "Event log";
    default: return "";
  }
}

void checkSize(const std::string& dir, int mr, const Size& sz) {
  const std::string name = std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
  const std::string ctx = dir + " " + name;
  const Screen file = loadSnapshot(std::string(MODCONDUCTOR_SNAPSHOT_DIR) + "/" + dir + "/" + name + ".txt");
  REQUIRE(static_cast<int>(file.size()) == sz.rows);

  FrameModel m;  // no song, no session, no live tracker
  m.layout = computeLayout(sz.cols, sz.rows, mr);
  CHECK_EQ(std::string(m.layout.tier->id), std::string(sz.tier));
  CellGrid g(sz.cols, sz.rows);
  const FrameLayout L = drawFrame(g, m);
  const Screen out = gridLines(g);
  REQUIRE(static_cast<int>(out.size()) == sz.rows);

  // Corners: every ┌ ┐ └ ┘ position.
  for (char32_t c : {U'┌', U'┐', U'└', U'┘'}) {
    if (!check::record(find(out, c) == find(file, c), "corner set matches", __FILE__, __LINE__, ctx))
      std::cerr << "  corner " << utf8(std::u32string(1, c)) << "\n";
  }

  // Borders and titles of each box.
  auto box = [&](PanelId id, const Rect& r) {
    const std::string bctx = ctx + " " + titleOf(id);
    for (int y = r.y + 1; y < r.bottom() - 1; ++y) {
      check::record(at(out, r.x, y) == U'│' && at(file, r.x, y) == U'│', "left border", __FILE__, __LINE__, bctx);
      check::record(at(out, r.right() - 1, y) == U'│' && at(file, r.right() - 1, y) == U'│', "right border",
                    __FILE__, __LINE__, bctx);
    }
    for (int x = r.x + 1; x < r.right() - 1; ++x) {
      // Top and bottom borders: wherever the snapshot shows ─, so do we. The
      // snapshot covers some cells with panel content (right labels, the
      // map's [g] label, the map playhead ▲ on its bottom border).
      if (at(file, x, r.bottom() - 1) == U'─')
        check::record(at(out, x, r.bottom() - 1) == U'─', "bottom border", __FILE__, __LINE__,
                      bctx + " x=" + std::to_string(x));
      else
        check::record(at(file, x, r.bottom() - 1) == U'▲', "only the playhead covers a bottom border", __FILE__,
                      __LINE__, bctx + " x=" + std::to_string(x));
      if (at(file, x, r.y) == U'─')
        check::record(at(out, x, r.y) == U'─', "top border", __FILE__, __LINE__, bctx + " x=" + std::to_string(x));
    }
    const std::u32string title = decode(std::string(" ") + titleOf(id) + " ");
    const int n = static_cast<int>(title.size());
    check::record(span(out, r.x + 2, r.y, n) == title, "title drawn at x+2", __FILE__, __LINE__, bctx);
    check::record(span(file, r.x + 2, r.y, n) == title, "title in snapshot at x+2", __FILE__, __LINE__, bctx);
  };
  box(PanelId::Playlist, m.layout.playlist);
  for (int b = 0; b < kBoxCount; ++b)
    if (m.layout.boxes[b]) box(panelFor(static_cast<BoxId>(b)), *m.layout.boxes[b]);

  // Tier label on the hint row, ending at W-2.
  const std::u32string label = decode(std::string(m.layout.tier->id) + " · " + m.layout.tier->name);
  const int lx = sz.cols - 2 - static_cast<int>(label.size()) + 1;
  check::record(span(out, lx, sz.rows - 1, static_cast<int>(label.size())) == label, "tier label drawn", __FILE__,
                __LINE__, ctx);
  check::record(span(file, lx, sz.rows - 1, static_cast<int>(label.size())) == label, "tier label in snapshot",
                __FILE__, __LINE__, ctx);
  CHECK(at(out, sz.cols - 1, sz.rows - 1) == U' ');

  // Hit list: one rect per drawn panel, no chrome regions without a song.
  CHECK_EQ(static_cast<int>(L.hits.size()),
           1 + static_cast<int>(std::count_if(m.layout.boxes.begin(), m.layout.boxes.end(),
                                              [](const auto& b) { return b.has_value(); })));
}

// Tiny terminals: no crash, exactly W x H cells, no hit areas for empty rects.
void tinyTests() {
  const std::pair<int, int> sizes[] = {{1, 1}, {10, 3}, {30, 5}, {2, 2}, {44, 3}, {0, 0}, {5, 1}};
  for (auto [w, h] : sizes) {
    for (int withSong = 0; withSong < 2; ++withSong) {
      FrameModel m;
      if (withSong) {
        auto s = std::make_shared<SongInfo>();
        s->title = "A rather long song title for a tiny terminal";
        s->artist = "someone";
        s->nch = 18;
        s->norders = 16;
        s->duration_s = 180;
        m.song = s;
        m.snap.has_song = true;
        m.snap.has_frame = true;
        m.snap.frame.pos_s = 67;
        m.loop = true;
      }
      m.layout = computeLayout(w, h, 7);
      m.ui.focus = Focus::SongMap;  // forced to the playlist where there is no map
      CellGrid g(w, h);
      const FrameLayout L = drawFrame(g, m);
      const Screen lines = gridLines(g);
      if (w > 0 && h > 0) CHECK_EQ(static_cast<int>(lines.size()), h);
      for (const auto& line : lines) CHECK_EQ(static_cast<int>(line.size()), w);
      for (const Hit& hit : L.hits) {
        CHECK(hit.r.w > 0 && hit.r.h > 0);
        CHECK(hit.r.y >= 0 && hit.r.y < h);
      }
    }
  }
}

// The render path stays free of FTXUI and libopenmpt: no direct include in
// the panels, drawFrame, the model, the panel interface, events or TextInput.
void includeTests() {
  namespace fs = std::filesystem;
  const fs::path ui = fs::path(MODCONDUCTOR_SOURCE_DIR) / "src" / "ui";
  std::vector<fs::path> files = {ui / "frame_model.hpp", ui / "panel.hpp", ui / "frame.hpp", ui / "frame.cpp",
                                 ui / "events.hpp",      ui / "text_input.hpp", ui / "text_input.cpp",
                                 ui / "input.hpp",       ui / "harmony.hpp",    ui / "harmony.cpp"};
  for (const auto& e : fs::directory_iterator(ui / "panels")) files.push_back(e.path());
  for (const auto& f : files) {
    std::ifstream in(f);
    check::record(in.good(), "source readable", __FILE__, __LINE__, f.filename().string());
    std::string line;
    while (std::getline(in, line)) {
      if (line.find("#include") == std::string::npos) continue;
      const bool bad = line.find("ftxui") != std::string::npos || line.find("libopenmpt") != std::string::npos;
      check::record(!bad, "no FTXUI / libopenmpt include", __FILE__, __LINE__, f.filename().string() + ": " + line);
    }
  }
}

}  // namespace

int main() {
  includeTests();
  for (auto [dir, mr] : {std::pair{std::string("4ch"), 4}, std::pair{std::string("18ch"), 7}})
    for (const Size& sz : kSizes) checkSize(dir, mr, sz);
  tinyTests();
  return check::report();
}
