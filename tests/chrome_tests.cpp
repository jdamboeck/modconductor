// Chrome (6.1): header and key-hint truncation against the snapshots, the
// ` modconductor ` header strings, robustness (long, empty, CJK, control-char
// metadata, the error chip), display-width-aware text and a size sweep.
// Needs no song file and runs on CI.

#include <algorithm>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/layout.hpp"
#include "ui/panels/chrome.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

using U32 = std::u32string;

U32 decode(std::string_view s) {
  U32 out;
  std::size_t i = 0;
  while (i < s.size()) out.push_back(decodeUtf8(s, i));
  return out;
}

std::string utf8(const U32& s) {
  std::string out;
  for (char32_t c : s) appendUtf8(out, c);
  return out;
}

U32 row(const CellGrid& g, int y, int x0 = 0, int x1 = -1) {
  if (x1 < 0) x1 = g.width() - 1;
  U32 s;
  for (int x = x0; x <= x1; ++x) s.push_back(g.get(x, y).ch);
  return s;
}

std::vector<U32> loadSnapshot(const std::string& variant, const std::string& name) {
  std::ifstream f(std::string(MODCONDUCTOR_SNAPSHOT_DIR) + "/" + variant + "/" + name + ".txt");
  REQUIRE(f.good());
  std::vector<U32> lines;
  std::string line;
  while (std::getline(f, line)) lines.push_back(decode(line));
  return lines;
}

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

std::string snapName(const Size& sz) {
  return std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
}

// Row 0 of a snapshot, as the header spec of the frozen golden state.
HeaderSpec snapshotSpec(int nch, std::string_view brand) {
  HeaderSpec s;
  s.brand = brand;
  s.fields = HeaderFields{"Cydonian Sky", "dubmood", "FastTracker v2.00", "xm", nch, 8, 12};
  s.pos = HeaderPos{7, 16, 0, 0x0B, 10, 125};
  return s;
}

U32 headerRow(int W, const HeaderSpec& spec) {
  CellGrid g(W, 1);
  drawHeaderRow(g, spec);
  return row(g, 0);
}

// The reference hint list.
const std::vector<KeyHint> kReferenceHints = {{"space", "play"}, {"←/→", "order"}, {"↑/↓", "track"},
                                              {"f", "fav"},      {"d", "delete"},  {"u", "undo"},
                                              {"m", "mute ch"},  {"tab", "view"},  {"q", "quit"}};

std::string tierLabel(const Size& sz) {
  const Layout L = computeLayout(sz.cols, sz.rows, 7);
  return std::string(L.tier->id) + " · " + L.tier->name;
}

// --- snapshots ----------------------------------------------------------------

void snapshotTests() {
  for (const char* variant : {"4ch", "18ch"}) {
    const int nch = std::string(variant) == "4ch" ? 4 : 18;
    for (const Size& sz : kSizes) {
      const std::vector<U32> snap = loadSnapshot(variant, snapName(sz));
      REQUIRE(static_cast<int>(snap.size()) == sz.rows);
      const std::string ctx = std::string(variant) + " " + snapName(sz);

      // Header row, with the reference brand: character for character.
      const U32 head = headerRow(sz.cols, snapshotSpec(nch, " cli-mod "));
      check::record(head == snap[0], "header row 0", __FILE__, __LINE__,
                    ctx + "\n  got  '" + utf8(head) + "'\n  want '" + utf8(snap[0]) + "'");

      // Hint row, with the reference hint list and tier label.
      CellGrid g(sz.cols, 1);
      drawHintRow(g, 0, tierLabel(sz), kReferenceHints);
      const U32 hints = row(g, 0);
      check::record(hints == snap[sz.rows - 1], "hint row H-1", __FILE__, __LINE__,
                    ctx + "\n  got  '" + utf8(hints) + "'\n  want '" + utf8(snap[sz.rows - 1]) + "'");

      // Static facts of the right side: button at W-10, head background across row 0.
      CellGrid h(sz.cols, 1);
      drawHeaderRow(h, snapshotSpec(nch, kBrand));
      CHECK(row(h, 0, sz.cols - 10, sz.cols - 5) == decode("[ || ]"));
      for (int x = 0; x < sz.cols; ++x) CHECK(h.get(x, 0).bg == (x < 14 ? pal::acc : pal::head));
      if (sz.cols >= 150) {
        CHECK(row(h, 0, sz.cols - 55, sz.cols - 12) == decode("ord 07/16  pat 00  row 0B  spd 10  bpm 125  "));
      }
    }
  }
}

// --- ` modconductor ` header strings --------------------------------------------

// Independent reference: the info string truncated to maxw cells.
std::string truncated(const std::string& s, int maxw) {
  const U32 u = decode(s);
  if (static_cast<int>(u.size()) <= maxw) return s;
  if (maxw <= 0) return "";
  if (maxw == 1) return utf8(u.substr(0, 1));
  return utf8(u.substr(0, maxw - 1)) + "…";
}

void modconductorHeaderTests() {
  for (int nch : {4, 18}) {
    const std::string full =
        "· dubmood · FastTracker v2.00 · xm · " + std::to_string(nch) + " ch · 8 ins · 12 pat";
    for (const Size& sz : kSizes) {
      const int W = sz.cols;
      const int x = kTitleX + 12 + 1;  // title "Cydonian Sky" is 12 cells
      const int maxw = std::max(0, W - x - (W >= 150 ? 76 : 12));
      const U32 line = headerRow(W, snapshotSpec(nch, kBrand));
      const std::string got = utf8(line.substr(x, maxw));
      std::string want = truncated(full, maxw);
      while (static_cast<int>(decode(want).size()) < maxw) want += ' ';
      const std::string ctx = std::to_string(nch) + "ch W=" + std::to_string(W);
      check::record(got == want, "info string", __FILE__, __LINE__, ctx + "\n  got  '" + got + "'\n  want '" + want + "'");
      CHECK(utf8(line.substr(kTitleX, 12)) == "Cydonian Sky");
      CHECK(utf8(line.substr(0, 14)) == " modconductor ");
    }
    // The values the issue spells out (18 ch).
    if (nch == 18) {
      auto info = [&](int W) {
        const int x = kTitleX + 13;
        const int maxw = std::max(0, W - x - (W >= 150 ? 76 : 12));
        const U32 line = headerRow(W, snapshotSpec(18, kBrand));
        std::string s = utf8(line.substr(x, maxw));
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
      };
      CHECK_EQ(info(44), std::string("· d…"));
      CHECK_EQ(info(64), std::string("· dubmood · FastTracker…"));
      CHECK_EQ(info(96), std::string("· dubmood · FastTracker v2.00 · xm · 18 ch · 8 ins · 12…"));
      CHECK_EQ(info(160), std::string("· dubmood · FastTracker v2.00 · xm · 18 ch · 8 ins · 12…"));
      CHECK_EQ(info(120), full);
      CHECK_EQ(info(140), full);
      CHECK_EQ(info(180), full);
    }
  }
}

// --- robustness -----------------------------------------------------------------

bool hasDoubleSeparator(const U32& s) { return s.find(decode("·  ·")) != U32::npos; }

// Cells right of the info limit: untouched by the title length.
void longTitleTests() {
  const std::string longTitle(200, 'x');
  for (int W = 20; W <= 300; ++W) {
    for (int variant = 0; variant < 3; ++variant) {
      HeaderSpec shortSpec = snapshotSpec(18, kBrand);
      shortSpec.fields.title = "t";
      HeaderSpec longSpec = shortSpec;
      longSpec.fields.title = longTitle;
      if (variant == 1) longSpec.fields.artist = longSpec.fields.tracker = shortSpec.fields.artist = shortSpec.fields.tracker = "";
      if (variant == 2) {
        longSpec.error = shortSpec.error = PlaybackError::device;
        longSpec.loop = shortSpec.loop = true;
      }
      const U32 a = headerRow(W, shortSpec), b = headerRow(W, longSpec);
      const int from = W >= 150 ? W - 76 : W - 12;
      const std::string ctx = "W=" + std::to_string(W) + " variant " + std::to_string(variant);
      // Everything from the info limit on is identical: button, block, marker.
      if (variant != 2) {
        check::record(a.substr(from) == b.substr(from), "right side untouched", __FILE__, __LINE__, ctx);
      } else {
        const int chipFrom = W - 12 - (W >= 150 ? 44 : 0);  // the button and block
        check::record(a.substr(chipFrom + 1) == b.substr(chipFrom + 1), "right side untouched", __FILE__, __LINE__, ctx);
      }
      CHECK(b.substr(W - 10, 6) == decode("[ || ]"));
      check::record(!hasDoubleSeparator(a) && !hasDoubleSeparator(b), "no double separator", __FILE__, __LINE__, ctx);
      // The title keeps its cells up to the limit, with an ellipsis when cut.
      const int titleCells = std::max(0, from - kTitleX);
      if (titleCells > 1 && titleCells < 200 && variant != 2)
        check::record(b[kTitleX + titleCells - 1] == U'…', "ellipsis", __FILE__, __LINE__, ctx + " got '" + utf8(b) + "'");
    }
  }
}

void emptyFieldTests() {
  HeaderSpec s = snapshotSpec(4, kBrand);
  s.fields.artist = "";
  s.fields.tracker = "";
  CHECK_EQ(headerInfoText(s.fields), std::string("· xm · 4 ch · 8 ins · 12 pat"));
  s.fields.type = "";
  CHECK_EQ(headerInfoText(s.fields), std::string("· 4 ch · 8 ins · 12 pat"));
  for (int W = 20; W <= 300; W += 7) CHECK(!hasDoubleSeparator(headerRow(W, s)));

  // Metadata that shows nothing (control characters, zero-width marks) counts as empty.
  FrameModel m;
  auto song = std::make_shared<SongInfo>();
  song->title = "t";
  song->artist = "\x01\x1b \xC2\x85";
  song->tracker = "\xE2\x80\x8B";  // zero-width space
  song->type = "mod";
  song->nch = 4;
  m.song = song;
  m.snap.has_song = true;
  m.layout = computeLayout(120, 30, 4);
  CellGrid g(120, 30);
  std::vector<Hit> hits;
  drawHeader(g, m, hits);
  const U32 line = row(g, 0);
  CHECK(!hasDoubleSeparator(line));
  CHECK(line.find(decode("· mod · 4 ch")) != U32::npos);
}

void wideTitleTests() {
  const std::string cjk = "日本語のタイトル e\xCC\x81 a\x01\x1b" "b \xC2\x85 z";
  for (int W = 20; W <= 220; ++W) {
    HeaderSpec s = snapshotSpec(18, kBrand);
    s.fields.title = cjk;
    HeaderSpec base = s;
    base.fields.title = "t";
    const U32 a = headerRow(W, s);
    CellGrid g(W, 1);
    drawHeaderRow(g, s);
    CellGrid gb(W, 1);
    drawHeaderRow(gb, base);
    const int from = W >= 150 ? W - 76 : W - 12;
    const std::string ctx = "W=" + std::to_string(W);
    check::record(a.substr(from) == headerRow(W, base).substr(from), "wide title stays in its region", __FILE__,
                  __LINE__, ctx);
    for (int x = 0; x < W; ++x) {
      const char32_t c = g.get(x, 0).ch;
      check::record(c >= 0x20 && !(c >= 0x7F && c <= 0x9F), "no control character in a cell", __FILE__, __LINE__, ctx);
      if (c == kCellCont) check::record(x > 0 && cellWidth(g.get(x - 1, 0).ch) == 2, "continuation follows a wide glyph", __FILE__, __LINE__, ctx);
      if (cellWidth(c) == 2 && c != kCellCont)
        check::record(g.get(x + 1, 0).ch == kCellCont, "wide glyph has its continuation", __FILE__, __LINE__, ctx);
    }
  }
}

void textTests() {
  CHECK_EQ(displayWidth("abc"), 3);
  CHECK_EQ(displayWidth("日本"), 4);
  CHECK_EQ(displayWidth("e\xCC\x81"), 1);  // combining acute dropped
  CHECK_EQ(displayWidth("a\x01z"), 3);       // control -> space
  CHECK_EQ(displayWidth("←/→"), 3);
  CHECK_EQ(displayWidth("· … ‹ › ▲ ▼ × ↻"), 15);
  CHECK_EQ(cleanCells(" \x01 a\xE2\x80\x8B b \x1b"), std::string("a b"));
  CHECK_EQ(cleanCells("\xC2\x85"), std::string());

  CellGrid g(8, 2);
  CHECK_EQ(g.text(0, 0, "日本語", pal::hi), 6);
  CHECK(g.get(0, 0).ch == U'日' && g.get(1, 0).ch == kCellCont && g.get(2, 0).ch == U'本');
  CHECK_EQ(g.toString().substr(0, 12), std::string("日本語  \n"));
  // Truncation never splits a wide glyph: 5 cells = 日本 would need 4 + ellipsis.
  g.clear();
  CHECK_EQ(g.text(0, 0, "日本語", pal::hi, {}, 5), 5);
  CHECK(g.get(0, 0).ch == U'日' && g.get(2, 0).ch == U'本' && g.get(4, 0).ch == U'…');
  g.clear();
  CHECK_EQ(g.text(0, 0, "日本語", pal::hi, {}, 4), 3);  // 日 + gap + …, not half of 本
  CHECK(g.get(0, 0).ch == U'日' && g.get(2, 0).ch == U'…');
  {  // the cell left by the wide glyph that did not fit is blanked, not left stale
    CellGrid h(8, 1);
    h.text(0, 0, "XXXXXXXX", pal::hi);
    CHECK_EQ(h.text(0, 0, "日本語", pal::hi, {}, 4), 3);
    CHECK(h.get(2, 0).ch == U'…' && h.get(3, 0).ch == U' ' && h.get(4, 0).ch == U'X');
  }
  g.clear();
  CHECK_EQ(g.text(0, 0, "日本語", pal::hi, {}, 1), 1);
  CHECK(g.get(0, 0).ch == U'…');
  // ASCII is unchanged.
  g.clear();
  CHECK_EQ(g.text(0, 0, "abcdefghij", pal::hi, {}, 5), 5);
  CHECK(row(g, 0, 0, 4) == decode("abcd…"));
  // A wide glyph at the right edge or the clip edge becomes a space.
  g.clear();
  g.text(7, 0, "日", pal::hi);
  CHECK(g.get(7, 0).ch == U' ');
  // Overwriting half of a wide glyph blanks the other half.
  g.clear();
  g.text(0, 0, "日", pal::hi);
  g.set(1, 0, U'x');
  CHECK(g.get(0, 0).ch == U' ' && g.get(1, 0).ch == U'x');
  g.clear();
  g.text(0, 0, "日", pal::hi);
  g.set(0, 0, U'x');
  CHECK(g.get(0, 0).ch == U'x' && g.get(1, 0).ch == U' ');
  // rtext aligns by display width.
  g.clear();
  g.rtext(7, 0, "日本", pal::hi);
  CHECK(g.get(4, 0).ch == U'日' && g.get(6, 0).ch == U'本');
}

// --- key hints ----------------------------------------------------------------

void hintTests() {
  // Never overlap the label; skip-and-continue; the label wins.
  const std::string label = "T0 · full";
  for (int W = 1; W <= 300; ++W) {
    HintPlan plan;
    hintLayout(W, label, kReferenceHints, plan);
    int prevEnd = 0;
    for (const PlacedHint& p : plan.hints) {
      const int end = p.x + displayWidth(p.hint.key) + 1 + displayWidth(p.hint.action);
      CHECK(p.x >= 1 && p.x >= prevEnd);
      if (plan.labelX >= 0) check::record(end <= plan.labelX - 2, "hint clears the label", __FILE__, __LINE__, "W=" + std::to_string(W));
      check::record(end <= W - 3, "hint inside the row", __FILE__, __LINE__, "W=" + std::to_string(W));
      prevEnd = end;
    }
    // `space play` is first whenever it fits. When the label (or the row end) leaves no
    // room for it, the skip-and-continue rule places the next pair that fits (DEVIATIONS D2).
    if (!plan.hints.empty()) {
      if (plan.hints.front().hint.key == "space") {
        CHECK(plan.hints.front().x == 1);
      } else {
        const int spaceEnd = 1 + displayWidth("space") + 1 + displayWidth("play");
        const int lim = plan.labelX >= 0 ? plan.labelX - 2 : W - 3;
        check::record(spaceEnd > lim, "space play first whenever it fits", __FILE__, __LINE__,
                      "W=" + std::to_string(W));
      }
    }
    CellGrid g(W, 1);
    drawHintRow(g, 0, label, kReferenceHints);  // no crash at any width
    if (plan.labelX >= 0) CHECK(row(g, 0, plan.labelX, W - 2) == decode(label));
  }
  // The reference skip rule: at 96 columns `q quit` stays after `m mute ch` and `tab view` drop.
  {
    HintPlan plan;
    hintLayout(96, "T4 · no stereo stage", kReferenceHints, plan);
    CHECK(plan.hints.back().hint.key == "q");
    bool mute = false;
    for (const PlacedHint& p : plan.hints) mute = mute || p.hint.key == "m";
    CHECK(!mute);
  }

  // Focus-dependent table.
  auto collect = [](Focus f, bool searching, const std::string& query, int nch) {
    FrameModel m;
    auto song = std::make_shared<SongInfo>();
    song->nch = nch;
    m.song = song;
    m.layout = computeLayout(180, 54, 7);
    m.ui.focus = f;
    m.ui.search_editing = searching;
    m.ui.search_query = query;
    std::vector<KeyHint> out;
    collectHints(m, defaultPanels().get(focusedPanel(m)), out);
    std::vector<std::string> keys;
    for (const KeyHint& k : out) keys.push_back(std::string(k.key) + " " + std::string(k.action));
    return keys;
  };
  auto has = [](const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
  };
  const auto pl = collect(Focus::Playlist, false, "", 4);
  CHECK(pl.front() == "space play" && pl.back() == "q quit");
  CHECK(has(pl, "f fav") && has(pl, "d delete") && has(pl, "u undo") && has(pl, "enter play"));
  CHECK(!has(pl, "m mute") && has(pl, "/ search") && has(pl, "r loop") && has(pl, "tab focus"));
  CHECK(has(pl, "shift+↑/↓ vol") && has(pl, "shift+←/→ seek"));
  const auto mp = collect(Focus::SongMap, false, "", 4);
  CHECK(mp.front() == "space play" && mp.back() == "q quit");
  CHECK(has(mp, "m mute") && has(mp, "s solo") && has(mp, "enter jump") && !has(mp, "f fav"));
  CHECK(!has(mp, "g expand") && !has(mp, "g group"));
  const auto big = collect(Focus::SongMap, false, "", 18);
  CHECK(has(big, "g group") || has(big, "g expand"));
  CHECK(has(collect(Focus::Playlist, false, "abc", 4), "esc clear"));
  const auto se = collect(Focus::Playlist, true, "ab", 4);
  CHECK(has(se, "enter keep") && has(se, "esc clear") && has(se, "ctrl+u erase"));
  CHECK(!has(se, "q quit") && !has(se, "space play"));  // typing: both are letters
}

// --- size sweep -----------------------------------------------------------------

std::shared_ptr<SongInfo> sweepSong(int norders) {
  auto s = std::make_shared<SongInfo>();
  s->title = std::string(200, 'T');
  s->artist = "日本語";
  s->tracker = "tracker";
  s->type = "xm";
  s->nch = 18;
  s->nins = 8;
  s->npat = 12;
  s->norders = norders;
  s->duration_s = 180;
  for (int i = 0; i < norders; ++i) s->order_start_s.push_back(180.0 * i / std::max(1, norders));
  return s;
}

void sweep(int W, int H, int norders, bool loop, PlaybackError err) {
  FrameModel m;
  m.song = sweepSong(norders);
  m.snap.has_song = true;
  m.snap.has_frame = true;
  m.snap.frame.order = norders / 2;
  m.snap.frame.pos_s = 90;
  m.snap.frame.speed = 6;
  m.snap.frame.tempo = 125;
  m.snap.error_kind = err;
  m.loop = loop;
  m.layout = computeLayout(W, H, 7);
  CellGrid g(W, H);
  const FrameLayout L = drawFrame(g, m);
  const std::string ctx = std::to_string(W) + "x" + std::to_string(H) + " orders " + std::to_string(norders);
  for (const Hit& h : L.hits)
    if (h.r.w > 0 && h.r.h > 0)
      check::record(h.r.x >= 0 && h.r.y >= 0 && h.r.x + h.r.w <= W && h.r.y + h.r.h <= H, "hit inside the grid",
                    __FILE__, __LINE__, ctx);
  // Wide glyphs and continuation cells stay paired.
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const char32_t c = g.get(x, y).ch;
      if (c == kCellCont && !(x > 0 && cellWidth(g.get(x - 1, y).ch) == 2))
        check::record(false, "orphan continuation", __FILE__, __LINE__, ctx);
    }
}

void sweepTests() {
  // Every size up to 64x40, then coarser to 300x100.
  for (int W = 1; W <= 64; ++W)
    for (int H = 1; H <= 40; ++H) sweep(W, H, 16, W % 2 == 0, PlaybackError::none);
  for (int W = 1; W <= 300; W += (W < 120 ? 1 : 7))
    for (int H : {1, 2, 3, 6, 10, 18, 30, 54, 100}) {
      sweep(W, H, 16, true, W % 3 == 0 ? PlaybackError::device : PlaybackError::none);
      sweep(W, H, 400, false, PlaybackError::render);  // more orders than bar cells
    }
  sweep(300, 100, 0, false, PlaybackError::none);
  sweep(7, 5, 400, false, PlaybackError::none);  // the bar is 0 or negative
  sweep(15, 6, 400, false, PlaybackError::none);  // the bar is 0 or negative
}

}  // namespace

int main() {
  textTests();
  snapshotTests();
  modconductorHeaderTests();
  longTitleTests();
  emptyFieldTests();
  wideTitleTests();
  hintTests();
  sweepTests();
  return check::report();
}
