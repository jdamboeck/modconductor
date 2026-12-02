#include "golden/compare.hpp"

#include <algorithm>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <set>

#include "ui/palette.hpp"

namespace modconductor::golden {

using ui::Rect;

std::u32string decodeLine(std::string_view s) {
  std::u32string out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(ui::decodeUtf8(s, i));
  return out;
}

std::string encodeLine(std::u32string_view line) {
  std::string out;
  for (char32_t c : line) ui::appendUtf8(out, c);
  return out;
}

Screen decodeScreen(std::string_view text) {
  Screen s;
  std::size_t pos = 0;
  while (pos < text.size()) {
    const std::size_t nl = text.find('\n', pos);
    const std::size_t end = nl == std::string_view::npos ? text.size() : nl;
    s.push_back(decodeLine(text.substr(pos, end - pos)));
    if (nl == std::string_view::npos) break;
    pos = nl + 1;
  }
  return s;
}

std::string encodeScreen(const Screen& s) {
  std::string out;
  for (const std::u32string& l : s) {
    out += encodeLine(l);
    out += '\n';
  }
  return out;
}

Screen screenOf(const ui::CellGrid& g) {
  Screen s(static_cast<std::size_t>(g.height()));
  for (int y = 0; y < g.height(); ++y) {
    std::u32string& l = s[static_cast<std::size_t>(y)];
    for (int x = 0; x < g.width(); ++x) l.push_back(g.get(x, y).ch);
  }
  return s;
}

std::string checkSnapshotShape(std::string_view text, int cols, int rows) {
  if (text.empty() || text.back() != '\n') return "does not end with a newline";
  const Screen s = decodeScreen(text);
  if (static_cast<int>(s.size()) != rows)
    return "has " + std::to_string(s.size()) + " lines, expected " + std::to_string(rows);
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (static_cast<int>(s[i].size()) != cols)
      return "line " + std::to_string(i) + " has " + std::to_string(s[i].size()) + " code points, expected " +
             std::to_string(cols);
  }
  return {};
}

// --- L1 -----------------------------------------------------------------------

namespace {

bool isDigit(char32_t c) { return c >= U'0' && c <= U'9'; }

// "d:dd" at x.
bool timeAt(const std::u32string& row, int x) {
  if (x < 0 || x + 4 > static_cast<int>(row.size())) return false;
  const auto at = [&](int i) { return row[static_cast<std::size_t>(x + i)]; };
  return isDigit(at(0)) && at(1) == U':' && isDigit(at(2)) && isDigit(at(3));
}

}  // namespace

std::vector<std::string> checkTransportRow(const std::u32string& row, const TransportExpect& e) {
  std::vector<std::string> bad;
  const int W = static_cast<int>(row.size());
  if (static_cast<int>(e.tick_x.size()) != e.norders)
    bad.push_back("expected " + std::to_string(e.norders) + " ticks, the frame has " + std::to_string(e.tick_x.size()));
  if (!timeAt(row, 1)) bad.push_back("no elapsed time (m:ss) at x=1");
  if (!timeAt(row, W - 6)) bad.push_back("no total time (m:ss) at x=" + std::to_string(W - 6));

  // Later orders overwrite earlier ones that share a column; the playhead covers its column.
  std::set<int> tick_cols;
  int heavy_col = -1;
  for (int o = 0; o < static_cast<int>(e.tick_x.size()); ++o) {
    const int c = e.tick_x[static_cast<std::size_t>(o)];
    tick_cols.insert(c);
    if (o == e.cur) heavy_col = c;
  }
  bool heavy_visible = heavy_col >= 0 && heavy_col != e.head_x;
  for (int o = e.cur + 1; o < static_cast<int>(e.tick_x.size()); ++o)
    if (e.tick_x[static_cast<std::size_t>(o)] == heavy_col) heavy_visible = false;
  tick_cols.erase(e.head_x);

  int light = 0, heavy = 0, blocks = 0;
  for (int x = 0; x < W; ++x) {
    const char32_t c = row[static_cast<std::size_t>(x)];
    const bool want_tick = tick_cols.count(x) > 0;
    if (c == U'╵' || c == U'┃') {
      (c == U'╵' ? light : heavy)++;
      if (!want_tick) bad.push_back("unexpected tick at x=" + std::to_string(x));
    } else if (want_tick) {
      bad.push_back("no tick at x=" + std::to_string(x));
    }
    if (c == U'█') {
      ++blocks;
      if (x != e.head_x) bad.push_back("playhead at x=" + std::to_string(x) + ", expected " + std::to_string(e.head_x));
    }
  }
  if (blocks != 1) bad.push_back("expected exactly one playhead block, found " + std::to_string(blocks));
  if (heavy != (heavy_visible ? 1 : 0))
    bad.push_back("expected " + std::to_string(heavy_visible ? 1 : 0) + " heavy tick(s), found " +
                  std::to_string(heavy));
  if (light + heavy != static_cast<int>(tick_cols.size()))
    bad.push_back("expected " + std::to_string(tick_cols.size()) + " tick glyphs, found " +
                  std::to_string(light + heavy));
  return bad;
}

std::vector<std::string> checkTransportTicksAgainstSnapshot(const std::u32string& want_row,
                                                           const TransportExpect& e) {
  std::vector<std::string> bad;
  const int W = static_cast<int>(want_row.size());
  const int tol = std::max(2, (W - 15) / 10);
  int want_head = -1;
  std::vector<int> want_ticks;
  for (int x = 0; x < W; ++x) {
    const char32_t c = want_row[static_cast<std::size_t>(x)];
    if (c == U'█') want_head = x;
    if (c == U'╵' || c == U'┃') want_ticks.push_back(x);
  }
  // A tick can sit under the playhead block, so the playhead column counts as a tick column.
  std::vector<int> want_cols = want_ticks, got_cols = e.tick_x;
  if (want_head >= 0) want_cols.push_back(want_head);
  if (e.head_x >= 0) got_cols.push_back(e.head_x);
  const auto near = [tol](const std::vector<int>& cols, int x) {
    return std::any_of(cols.begin(), cols.end(), [&](int c) { return std::abs(c - x) <= tol; });
  };
  for (int x : e.tick_x)
    if (!near(want_cols, x)) bad.push_back("frame tick at x=" + std::to_string(x) + " has no snapshot tick within " +
                                           std::to_string(tol) + " columns");
  for (int x : want_ticks)
    if (!near(got_cols, x)) bad.push_back("snapshot tick at x=" + std::to_string(x) + " has no frame tick within " +
                                          std::to_string(tol) + " columns");
  // The first order starts at 0 s: the first tick (or the playhead over it) is the bar's first column.
  if (!e.tick_x.empty() && !want_cols.empty()) {
    const int first_want = *std::min_element(want_cols.begin(), want_cols.end());
    if (first_want != e.tick_x.front())
      bad.push_back("first tick at x=" + std::to_string(e.tick_x.front()) + ", the snapshot has it at x=" +
                    std::to_string(first_want));
  }
  return bad;
}

// --- comparator ---------------------------------------------------------------

namespace {

bool isBorderGlyph(char32_t c) {
  return c == U'┌' || c == U'┐' || c == U'└' || c == U'┘' || c == U'─' || c == U'│';
}

// The cells a stub region compares: on the region's frame and either a plain border glyph in the
// snapshot or part of the left title (from x+2 to the first border run after it). What else
// sits on the frame (a right-aligned title, scroll markers) is panel content.
bool isFrameCell(const RegionCells& rc, const Screen& want, int x, int y) {
  if (!onFrame(rc, x, y)) return false;
  const std::u32string& line = want[static_cast<std::size_t>(y)];
  if (isBorderGlyph(line[static_cast<std::size_t>(x)])) return true;
  if (rc.region == Region::NowPlaying || y != rc.bounds.y) return false;
  const std::size_t first = static_cast<std::size_t>(rc.bounds.x + 2);
  const std::size_t dash = line.find(U'─', first);
  return x >= rc.bounds.x + 2 && dash != std::u32string::npos && static_cast<std::size_t>(x) < dash;
}

}  // namespace

bool CaseResult::ok() const {
  if (!problems.empty()) return false;
  return std::all_of(regions.begin(), regions.end(),
                     [](const RegionResult& r) { return r.outcome != RegionResult::Outcome::Fail; });
}

std::string checkCardMetaLine(std::u32string_view want, std::u32string_view got) {
  const auto trim = [](std::u32string_view v) {
    while (!v.empty() && v.front() == U' ') v.remove_prefix(1);
    while (!v.empty() && v.back() == U' ') v.remove_suffix(1);
    return std::u32string(v);
  };
  std::u32string w = trim(want);
  const std::u32string g = trim(got);
  const std::u32string artist = U"dubmood · ";  // the snapshot's artist; the real app shows none for XM (D29)
  if (w.compare(0, artist.size(), artist) == 0) w.erase(0, artist.size());
  const bool cut = !w.empty() && w.back() == U'…';
  if (cut) w.pop_back();
  const bool ok = cut ? g.compare(0, w.size(), w) == 0 : g == w;
  if (ok) return {};
  return "card meta line: expected '" + encodeLine(w) + (cut ? "…" : "") + "' got '" + encodeLine(g) + "'";
}

std::string formatMismatch(const std::string& variant, int cols, int rows, int x, int y, char32_t want,
                           char32_t got) {
  return variant + "/" + sizeName(cols, rows) + " row " + std::to_string(y) + " col " + std::to_string(x) +
         ": expected '" + encodeLine(std::u32string(1, want)) + "' got '" + encodeLine(std::u32string(1, got)) + "'\n";
}

Screen annotateMasks(const Screen& got, const CaseResult& r) {
  Screen out = got;
  for (const auto& [x, y] : r.masked_cells)
    if (y >= 0 && y < static_cast<int>(out.size()) && x >= 0 && x < static_cast<int>(out[static_cast<std::size_t>(y)].size()))
      out[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] = U'?';
  return out;
}

CaseResult compareCase(const Screen& want, const Screen& got, const CaseSpec& spec) {
  CaseResult res;
  res.variant = spec.variant;
  res.cols = spec.cols;
  res.rows = spec.rows;

  const auto shape = [&](const Screen& s, const char* what) {
    bool ok = static_cast<int>(s.size()) == spec.rows;
    for (const auto& l : s) ok = ok && static_cast<int>(l.size()) == spec.cols;
    if (!ok) res.problems.push_back(std::string(what) + " screen is not " + sizeName(spec.cols, spec.rows));
    return ok;
  };
  const bool shapes_ok = shape(want, "snapshot") & shape(got, "render");
  if (!shapes_ok) return res;

  const std::vector<Mask>& table = spec.mask_table ? *spec.mask_table : masks();
  const auto status_of = spec.status_fn ? spec.status_fn : &regionStatus;

  for (const RegionCells& rc : regionCells(spec.layout, spec.nch)) {
    RegionResult rr;
    rr.region = rc.region;
    rr.status = status_of(rc.region);
    rr.bounds = rc.bounds;
    if (!rc.present) {
      rr.outcome = RegionResult::Outcome::Absent;
      res.regions.push_back(rr);
      continue;
    }
    std::vector<ui::Rect> masked;
    for (const Mask& m : table)
      if (maskApplies(m, rc.region, spec.variant, spec.cols, spec.rows)) masked.push_back(resolveMask(m, rc.bounds));
    const auto is_masked = [&](int x, int y) {
      return std::any_of(masked.begin(), masked.end(), [&](const ui::Rect& r) { return r.contains(x, y); });
    };

    for (int y = rc.bounds.y; y < rc.bounds.bottom(); ++y) {
      for (int x = rc.bounds.x; x < rc.bounds.right(); ++x) {
        if (!rc.contains(x, y)) continue;
        if (rr.status == Status::Stub && !isFrameCell(rc, want, x, y)) {
          ++rr.interior_skipped;
          continue;
        }
        if (is_masked(x, y)) {
          ++rr.masked;
          res.masked_cells.emplace_back(x, y);
          continue;
        }
        ++rr.compared;
        const std::u32string& wl = want[static_cast<std::size_t>(y)];
        const std::u32string& gl = got[static_cast<std::size_t>(y)];
        if (wl[static_cast<std::size_t>(x)] == gl[static_cast<std::size_t>(x)]) continue;
        ++rr.mismatches;
        rr.details.push_back(formatMismatch(spec.variant, spec.cols, spec.rows, x, y,
                                            wl[static_cast<std::size_t>(x)], gl[static_cast<std::size_t>(x)]));
      }
    }
    if (rr.mismatches > 0) rr.outcome = RegionResult::Outcome::Fail;

    // L1: the transport row is masked above; check its structure instead.
    if (rc.region == Region::Chrome && spec.transport && spec.rows >= 3) {
      const std::u32string& row = got[static_cast<std::size_t>(spec.rows - 2)];
      for (const std::string& p : checkTransportRow(row, *spec.transport))
        res.problems.push_back("L1 transport row " + std::to_string(spec.rows - 2) + ": " + p);
      for (const std::string& p : checkTransportTicksAgainstSnapshot(want[static_cast<std::size_t>(spec.rows - 2)],
                                                                      *spec.transport))
        res.problems.push_back("L1 transport row " + std::to_string(spec.rows - 2) + " vs snapshot: " + p);
    }
    res.regions.push_back(rr);
  }
  return res;
}

namespace {

std::string rgbText(const ui::Rgb& c) {
  char b[16];
  std::snprintf(b, sizeof b, "#%02X%02X%02X", c.r, c.g, c.b);
  return b;
}

}  // namespace

std::vector<std::string> checkColours(const std::string& variant, const ui::CellGrid& got, const Screen& want,
                                      const ui::Layout& L, bool playlist_focused) {
  std::vector<std::string> bad;
  const auto expect = [&](int x, int y, const ui::Rgb& fg, const char* what) {
    const ui::Rgb have = got.get(x, y).fg;
    if (have == fg) return;
    bad.push_back(variant + "/" + sizeName(L.cols, L.rows) + " row " + std::to_string(y) + " col " +
                  std::to_string(x) + ": " + what + " colour expected " + rgbText(fg) + " got " + rgbText(have) + "\n");
  };

  struct Box {
    Rect r;
    bool playlist;
  };
  std::vector<Box> boxes;
  if (L.playlist.w > 0 && L.playlist.h > 0) boxes.push_back({L.playlist, true});
  for (const auto& b : L.boxes)
    if (b) boxes.push_back({*b, false});

  for (const Box& bx : boxes) {
    const Rect& r = bx.r;
    const ui::Rgb frame = bx.playlist && playlist_focused ? ui::pal::acc : ui::pal::line;
    const std::u32string& top = want[static_cast<std::size_t>(r.y)];
    // Border cells.
    for (int y = r.y; y < r.bottom(); ++y)
      for (int x = r.x; x < r.right(); ++x) {
        const bool edge = x == r.x || x == r.right() - 1 || y == r.y || y == r.bottom() - 1;
        if (!edge || (bx.playlist && x == r.right() - 1 && y != r.y && y != r.bottom() - 1)) continue;
        const char32_t c = want[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
        if (c == U'┌' || c == U'┐' || c == U'└' || c == U'┘' || c == U'│' || c == U'─') expect(x, y, frame, "border");
      }
    // The left title: from x+2 to the first `─` after it.
    const std::size_t first = static_cast<std::size_t>(r.x + 2), dash = top.find(U'─', first);
    if (dash != std::u32string::npos)
      for (std::size_t x = first; x < dash; ++x)
        if (top[x] != U' ') expect(static_cast<int>(x), r.y, ui::pal::acc, "title");
    // The right label: the text between the last two `─` runs, when it sits after the title.
    int end = r.right() - 2;
    while (end > r.x + 1 && top[static_cast<std::size_t>(end)] == U'─') --end;
    if (dash != std::u32string::npos && end > static_cast<int>(dash)) {
      int start = end;
      while (start > static_cast<int>(dash) && top[static_cast<std::size_t>(start)] != U'─') --start;
      for (int x = start + 1; x <= end; ++x)
        if (top[static_cast<std::size_t>(x)] != U' ') expect(x, r.y, ui::pal::dim, "right label");
    }
  }

  // `(unnamed)` instrument names (follow-up #63/#64): closer to faint than to dim.
  if (const auto& ib = L.box(ui::BoxId::Inst)) {
    const std::u32string needle = U"(unnamed)";
    constexpr ui::Rgb kUnnamed = ui::mix(ui::pal::dim, ui::pal::faint, 0.65);
    for (int y = ib->y + 1; y < ib->bottom() - 1; ++y) {
      const std::u32string& row = want[static_cast<std::size_t>(y)];
      for (std::size_t at = row.find(needle); at != std::u32string::npos; at = row.find(needle, at + 1))
        for (std::size_t i = 0; i < needle.size(); ++i) expect(static_cast<int>(at + i), y, kUnnamed, "(unnamed)");
    }
  }

  // The header row (row 0) paints the `head` background across the screen, except the brand chip
  // (the leading run of `acc` background; its text is MD1).
  int x0 = 0;
  while (x0 < got.width() && got.get(x0, 0).bg == ui::pal::acc) ++x0;
  if (x0 == 0 || x0 >= got.width())
    bad.push_back(variant + "/" + sizeName(L.cols, L.rows) + " row 0: brand chip run is " + std::to_string(x0) +
                  " cells wide (expected 1.." + std::to_string(got.width() - 1) + ")\n");
  for (int x = x0; x < got.width(); ++x)
    if (!(got.get(x, 0).bg == ui::pal::head))
      bad.push_back(variant + "/" + sizeName(L.cols, L.rows) + " row 0 col " + std::to_string(x) +
                    ": header bg expected " + rgbText(ui::pal::head) + " got " + rgbText(got.get(x, 0).bg) + "\n");
  return bad;
}

std::string formatReport(const CaseResult& r) {
  std::string s;
  char line[160];
  for (const RegionResult& rr : r.regions) {
    const char* outcome = rr.outcome == RegionResult::Outcome::Pass     ? "pass"
                          : rr.outcome == RegionResult::Outcome::Fail ? "FAIL"
                                                                      : "skipped";
    if (rr.outcome == RegionResult::Outcome::Absent) {
      std::snprintf(line, sizeof line, "  %-12s %-5s %-8s not in this tier\n", regionName(rr.region),
                    statusName(rr.status), outcome);
    } else if (rr.interior_skipped > 0) {
      std::snprintf(line, sizeof line, "  %-12s %-5s %-8s frame only: %d cells compared, interior skipped (%d cells)\n",
                    regionName(rr.region), statusName(rr.status), outcome, rr.compared, rr.interior_skipped);
    } else {
      std::snprintf(line, sizeof line, "  %-12s %-5s %-8s %d cells compared, %d masked\n", regionName(rr.region),
                    statusName(rr.status), outcome, rr.compared, rr.masked);
    }
    s += line;
    if (rr.outcome != RegionResult::Outcome::Absent) {
      s.pop_back();
      std::snprintf(line, sizeof line, "  [x=%d y=%d w=%d h=%d]\n", rr.bounds.x, rr.bounds.y, rr.bounds.w, rr.bounds.h);
      s += line;
    }
  }
  return s;
}

}  // namespace modconductor::golden
