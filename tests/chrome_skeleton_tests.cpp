// Chrome (1.3): header right block, play/pause button and truncation, the
// transport with a synthetic order-start table (ticks, bar, playhead, hit
// spans), and key-hint dropping. Checked against the snapshots where the
// handoff fixes the output. Needs no song file: SongInfo is built by hand.

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/input.hpp"
#include "ui/layout.hpp"
#include "ui/panels/chrome.hpp"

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

std::string utf8(const std::u32string& s) {
  std::string out;
  for (char32_t c : s) appendUtf8(out, c);
  return out;
}

Screen loadSnapshot(const std::string& dir, const std::string& name) {
  std::ifstream f(std::string(MODCONDUCTOR_SNAPSHOT_DIR) + "/" + dir + "/" + name + ".txt");
  REQUIRE(f.good());
  Screen lines;
  std::string line;
  while (std::getline(f, line)) lines.push_back(decode(line));
  return lines;
}

std::u32string row(const CellGrid& g, int y, int x0 = 0, int x1 = -1) {
  if (x1 < 0) x1 = g.width() - 1;
  std::u32string s;
  for (int x = x0; x <= x1; ++x) s.push_back(g.get(x, y).ch);
  return s;
}

std::u32string sub(const Screen& s, int y, int x0, int x1) { return s[y].substr(x0, x1 - x0 + 1); }

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

std::string snapName(const Size& sz) {
  return std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
}

// "m:ss" -> seconds.
double parseTime(const std::u32string& s) {
  const std::string t = utf8(s);
  const auto colon = t.find(':');
  return std::stoi(t.substr(0, colon)) * 60.0 + std::stoi(t.substr(colon + 1));
}

// The song behind the snapshots, as far as the header shows it.
std::shared_ptr<SongInfo> cydonian(int nch, double duration) {
  auto s = std::make_shared<SongInfo>();
  s->title = "Cydonian Sky";
  s->artist = "dubmood";
  s->tracker = "FastTracker v2.00";
  s->type = "xm";
  s->nch = nch;
  s->nins = 8;
  s->npat = 12;
  s->norders = 16;
  s->duration_s = duration;
  return s;
}

// The synthetic frame of the snapshots: order 07 (index 6), pattern 0,
// row 0B, speed 10, 125 bpm.
void snapshotFrame(FrameModel& m, double pos) {
  m.snap.has_song = true;
  m.snap.has_frame = true;
  m.snap.frame.order = 6;
  m.snap.frame.pattern = 0;
  m.snap.frame.row = 11;
  m.snap.frame.speed = 10;
  m.snap.frame.tempo = 125;
  m.snap.frame.pos_s = pos;
}

// --- header -------------------------------------------------------------------

// The playback error chip: warn colour, right part of the header, before the
// right-side items, never outside the header row, and absent without an error.
void errorChipTests() {
  for (const Size& sz : kSizes) {
    const int W = sz.cols;
    for (const PlaybackError kind : {PlaybackError::device, PlaybackError::render}) {
      const std::string ctx = snapName(sz) + (kind == PlaybackError::device ? " device" : " render");
      FrameModel clean;
      clean.song = cydonian(18, 180);
      snapshotFrame(clean, 67);
      clean.layout = computeLayout(W, sz.rows, 7);
      CellGrid g0(W, sz.rows);
      drawFrame(g0, clean);

      FrameModel m = clean;
      m.snap.error = true;
      m.snap.error_kind = kind;
      m.snap.error_message = "x";
      CellGrid g(W, sz.rows);
      const FrameLayout L = drawFrame(g, m);

      // Find the chip: the cells of row 0 in the warn colour.
      int first = -1, last = -1, n = 0;
      for (int x = 0; x < W; ++x) {
        if (g.get(x, 0).fg == pal::warn && g.get(x, 0).ch != U' ') {
          if (first < 0) first = x;
          last = x;
          ++n;
        }
      }
      check::record(first >= 15 && n > 0, "chip is drawn after the brand", __FILE__, __LINE__, ctx);
      // Before the right-side items: left of the button, and left of the readout when shown.
      check::record(last <= W - 12, "chip ends one blank cell before the button", __FILE__, __LINE__, ctx);
      if (W >= 150) {
        const std::u32string line = row(g, 0);
        check::record(line.find(U"ord ") > static_cast<std::size_t>(last), "chip left of the readout", __FILE__,
                      __LINE__, ctx);
        CHECK(row(g, 0, W - 16, W - 14) == decode("125"));
      }
      CHECK(row(g, 0, W - 10, W - 5) == decode("[ || ]"));
      if (W >= 64) {
        const std::string want = kind == PlaybackError::device ? "! audio device error · retrying" : "! playback error";
        const std::u32string line = row(g, 0);
        check::record(line.find(decode(want)) != std::u32string::npos, "full chip text", __FILE__, __LINE__, ctx);
      } else {
        CHECK(row(g, 0, first, first) == decode("!"));
      }

      // Only the header row differs from the clean frame.
      bool outside = false;
      for (int y = 1; y < sz.rows; ++y) {
        for (int x = 0; x < W; ++x) {
          const auto a = g.get(x, y), b = g0.get(x, y);
          if (a.ch != b.ch || !(a.fg == b.fg) || !(a.bg == b.bg)) outside = true;
        }
      }
      check::record(!outside, "nothing outside the header row changes", __FILE__, __LINE__, ctx);
      CHECK(L.hits.size() == drawFrame(g0, clean).hits.size());

      // No error: no warn colour anywhere in the header.
      for (int x = 0; x < W; ++x) CHECK(g0.get(x, 0).fg != pal::warn);
    }
  }

  // A device error with no song still shows the chip, right-aligned.
  {
    FrameModel m;
    m.snap.error = true;
    m.snap.error_kind = PlaybackError::device;
    m.layout = computeLayout(160, 48, 4);
    CellGrid g(160, 48);
    drawFrame(g, m);
    CHECK(row(g, 0).find(decode("! audio device error · retrying")) != std::u32string::npos);
    CHECK(row(g, 0, 0, 13) == decode(" modconductor "));
  }
}

void headerTests() {
  for (const char* dir : {"4ch", "18ch"}) {
    const int nch = std::string(dir) == "4ch" ? 4 : 18;
    for (const Size& sz : kSizes) {
      const std::string ctx = std::string(dir) + " " + snapName(sz);
      const Screen file = loadSnapshot(dir, snapName(sz));
      const int W = sz.cols;
      FrameModel m;
      m.song = cydonian(nch, 180);
      snapshotFrame(m, 67);
      m.layout = computeLayout(W, sz.rows, nch == 4 ? 4 : 7);
      CellGrid g(W, sz.rows);
      const FrameLayout L = drawFrame(g, m);

      // Brand (a deviation) and title position.
      CHECK(row(g, 0, 0, 13) == decode(" modconductor "));
      CHECK(row(g, 0, 15, 26) == decode("Cydonian Sky"));
      CHECK(g.get(0, 0).bg == pal::acc);
      CHECK(g.get(W - 1, 0).bg == pal::head);

      // [ || ] at W-10, as in the snapshot.
      check::record(row(g, 0, W - 10, W - 5) == decode("[ || ]"), "[ || ] at W-10", __FILE__, __LINE__, ctx);
      check::record(sub(file, 0, W - 10, W - 5) == decode("[ || ]"), "snapshot [ || ] at W-10", __FILE__, __LINE__,
                    ctx);

      // Right block x = W-55 .. W-12 equals the snapshot (empty below 150
      // cols: the info always ends before W-12; the wider brand shifts it).
      const int from = W >= 150 ? W - 55 : W - 12;
      check::record(row(g, 0, from, W - 1 - 4) == sub(file, 0, from, W - 1 - 4), "header right side matches snapshot",
                    __FILE__, __LINE__, ctx + " got '" + utf8(row(g, 0, from, W - 5)) + "'");
      if (W >= 150) {
        check::record(row(g, 0, W - 16, W - 14) == decode("125"), "125 ends at W-14", __FILE__, __LINE__, ctx);
        CHECK(row(g, 0, W - 13, W - 11) == decode("   "));
      } else {
        CHECK(row(g, 0).find(decode("ord ")) == std::u32string::npos);
      }

      // The button is a TogglePause hit region.
      bool found = false;
      for (const Hit& h : L.hits) {
        if (h.owner == PanelId::Chrome && h.action.kind == Action::Kind::TogglePause) {
          found = true;
          CHECK(h.r == (Rect{W - 10, 0, 6, 1}));
        }
      }
      CHECK(found);
    }
  }

  // Paused button and loop marker.
  {
    FrameModel m;
    m.song = cydonian(18, 180);
    snapshotFrame(m, 67);
    m.snap.paused = true;
    m.loop = true;
    m.layout = computeLayout(160, 48, 7);
    CellGrid g(160, 48);
    drawFrame(g, m);
    CHECK(row(g, 0, 150, 155) == decode("[ >  ]"));
    CHECK(row(g, 0, 157, 158) == decode("↻1"));
    CHECK(g.get(157, 0).fg == pal::acc);
  }

  // Truncation with '…' to W - x - (W >= 150 ? 76 : 12).
  for (int W : {44, 64, 100, 149, 150, 200}) {
    FrameModel m;
    auto s = cydonian(18, 180);
    s->tracker = std::string(300, 'T');
    m.song = s;
    snapshotFrame(m, 10);
    m.layout = computeLayout(W, 30, 7);
    CellGrid g(W, 30);
    drawFrame(g, m);
    const int x = 15 + 12 + 1;
    const int maxw = W - x - (W >= 150 ? 76 : 12);
    const std::string ctx = "W=" + std::to_string(W);
    check::record(g.get(x, 0).ch == U'·', "info starts after the title", __FILE__, __LINE__, ctx);
    check::record(g.get(x + maxw - 1, 0).ch == U'…', "ellipsis at the limit", __FILE__, __LINE__, ctx);
    check::record(g.get(x + maxw, 0).ch == U' ', "nothing after the ellipsis", __FILE__, __LINE__, ctx);
  }

  errorChipTests();

  // No song: only the brand.
  {
    FrameModel m;
    m.layout = computeLayout(160, 48, 4);
    CellGrid g(160, 48);
    const FrameLayout L = drawFrame(g, m);
    CHECK(row(g, 0, 14, 159) == std::u32string(146, U' '));
    for (const Hit& h : L.hits) CHECK(h.owner != PanelId::Chrome);
  }
}

// --- transport ----------------------------------------------------------------

void transportTests() {
  for (const char* dir : {"4ch", "18ch"}) {
    for (const Size& sz : kSizes) {
      const std::string ctx = std::string(dir) + " " + snapName(sz);
      const Screen file = loadSnapshot(dir, snapName(sz));
      const int W = sz.cols, y = sz.rows - 2;
      const int x0 = 7, x1 = W - 8, bw = x1 - x0;
      const double total = parseTime(sub(file, y, W - 6, W - 3));

      // Synthetic order table and position, derived from the snapshot's ticks
      // and playhead: start = (column - x0 + 0.5) / bw * total. (The 18ch
      // snapshots show 15 ticks: two orders share a column, so the current
      // order 07 is the 6th visible tick there.)
      std::vector<double> starts;
      int headCol = -1, cur = -1;
      for (int x = x0; x < x1 + 1; ++x) {
        const char32_t c = file[y][x];
        if (c == U'╵' || c == U'┃') {
          if (c == U'┃') cur = static_cast<int>(starts.size());
          starts.push_back((x - x0 + 0.5) / bw * total);
        }
        if (c == U'█') headCol = x;
      }
      REQUIRE(headCol >= 0);
      // The playhead covers the current tick's column when they coincide.
      if (cur < 0) {
        const double t = (headCol - x0 + 0.5) / bw * total;
        cur = static_cast<int>(std::lower_bound(starts.begin(), starts.end(), t) - starts.begin());
        starts.insert(starts.begin() + cur, t);
      }
      check::record(starts.size() >= 15, "order ticks found", __FILE__, __LINE__, ctx);
      // A position inside the playhead cell that also prints the snapshot's elapsed time.
      const double el = parseTime(sub(file, y, 1, 4));
      const double lo = std::max(el, (headCol - x0) * total / bw), hi = std::min(el + 1, (headCol - x0 + 1) * total / bw);
      check::record(lo < hi, "elapsed time and playhead agree", __FILE__, __LINE__, ctx);
      const double pos = (lo + hi) / 2;
      const int n = static_cast<int>(starts.size());

      FrameModel m;
      m.song = cydonian(18, total);
      snapshotFrame(m, pos);
      m.snap.frame.order = cur;
      m.order_start_s = starts;
      m.layout = computeLayout(W, sz.rows, 7);
      CellGrid g(W, sz.rows);
      const FrameLayout L = drawFrame(g, m);

      // The whole row matches the snapshot: elapsed at x=1, total at W-6, the
      // bar from x=7 to W-9, 16 ticks with exactly one ┃, the playhead.
      check::record(row(g, y) == file[y], "transport row matches snapshot", __FILE__, __LINE__,
                    ctx + "\n  got  '" + utf8(row(g, y)) + "'\n  want '" + utf8(file[y]) + "'");
      int heavy = 0;
      for (int x = 0; x < W; ++x) heavy += g.get(x, y).ch == U'┃';
      CHECK(heavy <= 1);
      CHECK(L.transport.valid());
      CHECK_EQ(L.transport.x0, 7);
      CHECK_EQ(L.transport.bw, W - 15);

      // Hit spans: order o from its tick to the next tick (the last to x1),
      // at least one cell wide; SeekOrder with capture.
      std::vector<const Hit*> spans(n, nullptr);
      int nspans = 0;
      for (const Hit& h : L.hits) {
        if (h.owner == PanelId::Chrome && h.action.kind == Action::Kind::SeekOrder) {
          ++nspans;
          REQUIRE(h.action.a >= 0 && h.action.a < n);
          spans[h.action.a] = &h;
        }
      }
      REQUIRE(nspans == n);
      for (const Hit* h : spans) REQUIRE(h != nullptr);
      for (int o = 0; o < n; ++o) {
        const int a = transportTickX(L.transport, starts[o]);
        const int b = o + 1 < n ? transportTickX(L.transport, starts[o + 1]) : x1;
        CHECK_EQ(spans[o]->action.a, o);
        CHECK(spans[o]->action.capture);
        CHECK(spans[o]->r == (Rect{a, y, std::max(1, b - a), 1}));
      }
    }
  }

  // 16 orders spread over the bar: 16 ticks, exactly one ┃ (the current
  // order 07), all acc up to it and dim after it.
  for (const Size& sz : kSizes) {
    const int W = sz.cols, y = sz.rows - 2, bw = W - 15;
    std::vector<double> starts;
    for (int o = 0; o < 16; ++o) starts.push_back(o * 180.0 / 16);
    FrameModel m;
    m.song = cydonian(18, 180);
    snapshotFrame(m, 6.5 * 180.0 / 16);  // mid order 07: the playhead clears the ticks
    m.order_start_s = starts;
    m.layout = computeLayout(W, sz.rows, 7);
    CellGrid g(W, sz.rows);
    drawFrame(g, m);
    int light = 0, heavy = 0;
    for (int x = 7; x < W - 8; ++x) {
      light += g.get(x, y).ch == U'╵';
      heavy += g.get(x, y).ch == U'┃';
    }
    const std::string ctx = snapName(sz);
    check::record(light + heavy == 16, "16 ticks", __FILE__, __LINE__, ctx);
    check::record(heavy == 1, "exactly one current-order tick", __FILE__, __LINE__, ctx);
    for (int o = 0; o < 16; ++o) {
      const int x = 7 + o * bw / 16;
      if (g.get(x, y).ch == U'█') continue;
      CHECK(g.get(x, y).fg == (o <= 6 ? pal::acc : pal::dim));
    }
    CHECK(row(g, y, 1, 4) == decode("1:13"));
    CHECK(g.get(W - 6, y).ch == U'3');
  }

  // Unknown total: no ticks, no division by zero, no seek regions.
  {
    FrameModel m;
    m.song = cydonian(18, 0);
    snapshotFrame(m, 5);
    const std::vector<double> starts(16, 1.0);
    m.order_start_s = starts;
    m.layout = computeLayout(96, 32, 7);
    CellGrid g(96, 32);
    const FrameLayout L = drawFrame(g, m);
    CHECK(row(g, 30, 90, 94) == decode("··:··"));
    for (const Hit& h : L.hits) CHECK(h.action.kind != Action::Kind::SeekOrder);
    CHECK(!L.transport.valid());
  }

  // No order table: the bar is one SeekFraction region.
  {
    FrameModel m;
    m.song = cydonian(18, 100);
    snapshotFrame(m, 50);
    m.layout = computeLayout(96, 32, 7);
    CellGrid g(96, 32);
    const FrameLayout L = drawFrame(g, m);
    int n = 0;
    for (const Hit& h : L.hits) {
      if (h.action.kind == Action::Kind::SeekFraction) {
        ++n;
        CHECK(h.r == (Rect{7, 30, 81, 1}));
      }
    }
    CHECK_EQ(n, 1);
  }
}

// --- key hints ----------------------------------------------------------------

// Independent port of the reference hint loop, for the expected row.
std::u32string expectedHints(int W, const std::vector<KeyHint>& hints, const std::string& label) {
  std::u32string out(W, U' ');
  const int llen = static_cast<int>(decode(label).size());
  const int lim = W - llen - 3;
  int kx = 1;
  auto put = [&](int x, const std::u32string& s) {
    for (std::size_t i = 0; i < s.size(); ++i)
      if (x + static_cast<int>(i) < W) out[x + i] = s[i];
  };
  for (const KeyHint& k : hints) {
    const std::u32string key = decode(std::string(k.key)), act = decode(std::string(k.action));
    if (kx + static_cast<int>(key.size() + act.size()) + 1 > lim) continue;
    put(kx, key);
    kx += static_cast<int>(key.size()) + 1;
    put(kx, act);
    kx += static_cast<int>(act.size()) + 3;
  }
  if (llen > 0 && llen < W - 2) put(W - 2 - llen + 1, decode(label));
  return out;
}

void hintTests() {
  for (const Size& sz : {kSizes[0], kSizes[1], kSizes[2]}) {  // 44, 64, 96
    for (Focus f : {Focus::Playlist, Focus::SongMap}) {
      FrameModel m;
      m.song = cydonian(18, 180);
      snapshotFrame(m, 67);
      m.layout = computeLayout(sz.cols, sz.rows, 7);
      m.ui.focus = f;
      CellGrid g(sz.cols, sz.rows);
      const FrameLayout L = drawFrame(g, m);
      const std::string label = std::string(m.layout.tier->id) + " · " + m.layout.tier->name;
      const std::string ctx = snapName(sz) + (f == Focus::SongMap ? " map focus" : " playlist focus");
      const std::u32string want = expectedHints(sz.cols, L.hints, label);
      check::record(row(g, sz.rows - 1) == want, "hint row", __FILE__, __LINE__,
                    ctx + "\n  got  '" + utf8(row(g, sz.rows - 1)) + "'\n  want '" + utf8(want) + "'");
      // The tier label is never overwritten.
      const std::u32string lab = decode(label);
      CHECK(row(g, sz.rows - 1, sz.cols - 1 - static_cast<int>(lab.size()), sz.cols - 2) == lab);
      // Hints follow focus (the map only where it has a box).
      const bool mapFocus = f == Focus::SongMap && m.layout.box(BoxId::Map);
      bool hasRow = false, hasTrack = false;
      for (const KeyHint& k : L.hints) {
        hasRow |= k.action == "row";
        hasTrack |= k.action == "track";
      }
      CHECK_EQ(hasRow, mapFocus);
      CHECK_EQ(hasTrack, !mapFocus);
      CHECK(L.hints.front().key == "space");
      CHECK(L.hints.back().key == "q");
    }
  }

  // T6 at 44 cols: the snapshot's hint row exactly (" space play" + label).
  {
    const Screen file = loadSnapshot("4ch", "44x18_T6");
    FrameModel m;
    m.song = cydonian(4, 204);
    m.layout = computeLayout(44, 18, 4);
    CellGrid g(44, 18);
    drawFrame(g, m);
    CHECK(row(g, 17) == file[17]);
  }

  // A pair that does not fit is skipped; a later, shorter one is still drawn.
  {
    FrameModel m;  // no tier: lim = W - 3
    CellGrid g(40, 3);
    const std::vector<KeyHint> hints = {{"k", "xxxxxxxxxxxxxxxxxxxx"}, {"long", "yyyyyyyyyy"}, {"q", "quit"}};
    drawHints(g, m, hints);
    CHECK(row(g, 2) == decode(" k xxxxxxxxxxxxxxxxxxxx   q quit        "));
  }

  // A label too long for the row is not drawn; pairs still are.
  {
    FrameModel m;
    m.layout = computeLayout(20, 18, 4);  // T6 label is 27 cells
    CellGrid g(20, 4);
    drawHints(g, m, std::vector<KeyHint>{{"a", "b"}});
    CHECK(row(g, 3).find(U'T') == std::u32string::npos);
  }
}


// Track fallback strings are sanitized; a loading track does not mix into the
// shown song; the pause hit is clipped to the grid.
void fallbackAndHitTests() {
  auto mk = [](const char* title, const char* artist) {
    Track t;
    t.title = title;
    t.artist = artist;
    t.type = "xm";
    t.path = "/m/x.xm";
    t.nch = 4;
    t.duration_s = 60;
    return t;
  };
  {
    Session sess({mk("evil\x1b[2Jtitle", "a\rb")}, {});
    sess.set_playing(0);
    FrameModel m;
    m.session = SessionView(&sess);
    m.layout = computeLayout(120, 40, 4);
    CellGrid g(120, 40);
    drawFrame(g, m);
    const std::string out = g.toString();
    CHECK(out.find('\x1b') == std::string::npos);
    CHECK(out.find('\r') == std::string::npos);
    CHECK(out.find("evil") != std::string::npos);
  }
  {
    // Song A (no artist) is shown while track B (artist "bee") is loading.
    Session sess({mk("A", ""), mk("B", "bee")}, {});
    FrameModel m;
    m.session = SessionView(&sess);
    auto s = std::make_shared<SongInfo>();
    s->title = "A";
    m.song = s;
    m.snap.has_song = true;
    m.layout = computeLayout(120, 40, 4);
    TrackId a = 0, b = 0;
    for (TrackId id : sess.playlist()) (sess.track(id)->title == "A" ? a : b) = id;
    sess.set_playing(b);
    m.shown = a;
    CellGrid g(120, 40);
    drawFrame(g, m);
    CHECK(row(g, 0).find(decode("bee")) == std::u32string::npos);  // header only; the playlist lists B
    m.shown = b;
    drawFrame(g, m);
    CHECK(row(g, 0).find(decode("bee")) != std::u32string::npos);
  }
  for (int w : {1, 5, 9, 10, 12, 16}) {
    FrameModel m;
    auto s = std::make_shared<SongInfo>();
    s->title = "t";
    m.song = s;
    m.snap.has_song = true;
    m.layout = computeLayout(w, 10, 4);
    CellGrid g(w, 10);
    std::vector<Hit> hits;
    drawHeader(g, m, hits);
    for (const Hit& h : hits) CHECK(h.r.w > 0 && h.r.x >= 0 && h.r.x + h.r.w <= w);
  }
}

}  // namespace

int main() {
  headerTests();
  transportTests();
  hintTests();
  fallbackAndHitTests();
  return check::report();
}
