// instruments_tests: the Instruments panel (plan 4.1). Needs no song.

#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/frame_model.hpp"
#include "ui/live_tracker.hpp"
#include "ui/panels/instruments.hpp"
#include "ui/text_fmt.hpp"

using namespace modconductor;
using namespace modconductor::ui;

namespace {

std::string rowText(const CellGrid& g, int x, int y, int n) {
  std::string s;
  for (int i = 0; i < n; ++i) appendUtf8(s, g.get(x + i, y).ch);
  return s;
}

InstrumentArt::Entry makeEntry(bool loop, int frames, int bits) {
  InstrumentArt::Entry e;
  e.has_art = true;
  e.loop = loop;
  e.frames = frames;
  e.bits = bits;
  e.bytes = static_cast<std::size_t>(frames) * (bits == 16 ? 2 : 1);
  e.wave.assign(64, 0.0f);
  for (int i = 0; i < 32; ++i) e.wave[static_cast<std::size_t>(i)] = 1.0f;
  e.peaks.assign(32, 0.5f);
  return e;
}

struct Fixture {
  SongInfo song;
  InstrumentArt art;

  explicit Fixture(int n, bool with_art = true, int bits = 8) {
    song.nins = n;
    song.inst_names.assign(static_cast<std::size_t>(n), std::string());
    song.inst.assign(static_cast<std::size_t>(n), {});
    for (int i = 0; i < n; ++i) {
      song.inst[static_cast<std::size_t>(i)].hits = 10 + i;
      song.inst[static_cast<std::size_t>(i)].chans = {i + 1};
      if (with_art) art.inst.push_back(makeEntry(i % 2 == 0, 100 + i, bits));
    }
    if (n > 0) song.inst_names[0] = "dubmood.FLC/Razor1911";
  }
  InstData data() const { return buildInstData(&song, &art); }
};

void drawAt(CellGrid& g, const Rect& r, const InstData& d, std::vector<float> lev = {},
            std::vector<float> flash = {}) {
  g.resize(r.x + r.w + 2, r.y + r.h + 2);
  g.clear();
  drawInstruments(g, r, d, InstLive{lev, flash});
}

void testChanListAndHex() {
  CHECK_EQ(chanList({1, 2, 3, 13, 14, 17, 18}), std::string("1-3,13-14,17-18"));
  CHECK_EQ(chanList({4}), std::string("4"));
  CHECK_EQ(hex2(10), std::string("0A"));
  CHECK(insColor(9) == insColor(1));
  CHECK(insColor(9) == ICOL[1]);
  CHECK_EQ(kb_label(5759), std::string("5.6 KB"));
}

void testModeBoundary() {
  Fixture f(3);
  const InstData d = f.data();
  const int n = 3;
  CHECK(instFullMode(d, 3 + 3 * n));
  CHECK(!instFullMode(d, 2 + 3 * n));

  CellGrid g;
  drawAt(g, {0, 0, 40, 3 + 3 * n}, d);
  CHECK_EQ(rowText(g, 0, 0, 40).find("compact"), std::string::npos);
  CHECK(rowText(g, 0, 0, 40).find("3 · 8-bit") != std::string::npos);
  // Footer directly under the last card at h == 3 + 3n.
  CHECK(rowText(g, 2, 3 * n + 1, 28) == "wave · env · channels · hits");
  CHECK(rowText(g, 0, 3 * n + 1, 40).find("KB") != std::string::npos);

  drawAt(g, {0, 0, 40, 2 + 3 * n}, d);
  CHECK(rowText(g, 0, 0, 40).find("compact") != std::string::npos);
  CHECK(rowText(g, 0, 0, 40).find("3 · 8-bit") == std::string::npos);

  // One spare row: footer on the second-to-last row.
  drawAt(g, {0, 0, 40, 4 + 3 * n}, d);
  CHECK_EQ(rowText(g, 2, 4 + 3 * n - 2, 28), std::string("wave · env · channels · hits"));
}

void testFullCardColumns() {
  Fixture f(2);
  f.song.inst[0].chans = {1, 2, 3, 13, 14, 17, 18};
  f.song.inst[0].hits = 1237;
  f.song.inst[1].chans.clear();
  f.song.inst[1].hits = 0;
  const InstData d = f.data();
  CellGrid g;
  const Rect r{0, 0, 40, 9};
  drawAt(g, r, d);
  CHECK_EQ(rowText(g, 2, 1, 2), std::string("01"));
  CHECK_EQ(rowText(g, 5, 1, 17), std::string("dubmood.FLC/Razor"));  // w - mw - 9 = 25 wide: full name
  CHECK_EQ(rowText(g, 5, 1, 21), std::string("dubmood.FLC/Razor1911"));
  CHECK_EQ(rowText(g, 20, 2, 4), std::string("loop"));
  CHECK_EQ(rowText(g, 37 - 7 + 1, 2, 7), std::string("100 smp"));  // ends at x+w-3 = 37
  CHECK_EQ(rowText(g, 14, 3, 5), std::string("ch 1-"));
  CHECK_EQ(rowText(g, 14, 3, 16), std::string("ch 1-3,13-14,17…"));  // w - 24 = 16
  CHECK_EQ(rowText(g, 37 - 4, 3, 5), std::string("1237×"));
  CHECK_EQ(g.get(37, 3).ch, U'×');
  // Envelope with no envelope.
  CHECK_EQ(rowText(g, 5, 3, 8), std::string("────────"));
  // Second card: unnamed, one-shot, not used in faint.
  CHECK_EQ(rowText(g, 2, 4, 2), std::string("02"));
  CHECK_EQ(rowText(g, 5, 4, 9), std::string("(unnamed)"));
  CHECK(g.get(5, 4).fg == pal::dim);
  CHECK_EQ(rowText(g, 20, 5, 6), std::string("1-shot"));
  CHECK_EQ(rowText(g, 14, 6, 8), std::string("not used"));
  CHECK(g.get(14, 6).fg == pal::faint);
  CHECK_EQ(rowText(g, 36, 6, 2), std::string("0×"));
  // Meter: six cells (mw = max(4, min(8, 40-34))) ending at x+w-3.
  CHECK_EQ(rowText(g, 32, 1, 6), std::string("░░░░░░"));
  CHECK(g.get(32, 1).fg == pal::line);
  // Wave in mix(bg, col, 0.8).
  CHECK(g.get(5, 2).fg == mix(pal::bg, insColor(1), 0.8));
  CHECK(g.get(5, 3).fg == mix(pal::bg, insColor(1), 0.55));
  CHECK(g.get(2, 1).fg == insColor(1));
}

void testCompactColumns() {
  Fixture f(8);
  const InstData d = f.data();
  CellGrid g;
  drawAt(g, {0, 0, 40, 10}, d);
  CHECK(rowText(g, 0, 0, 40).find("compact") != std::string::npos);
  CHECK_EQ(rowText(g, 2, 1, 2), std::string("01"));
  CHECK_EQ(rowText(g, 12, 1, 18), std::string("dubmood.FLC/Razor…"));  // w - 22 = 18
  CHECK_EQ(rowText(g, 32, 1, 6), std::string("░░░░░░"));
  CHECK(g.get(5, 1).fg == mix(pal::bg, insColor(1), 0.8));
  // h - 2 = 8 rows fit; none past the box.
  CHECK_EQ(rowText(g, 2, 8, 2), std::string("08"));
  drawAt(g, {0, 0, 40, 6}, d);  // 4 rows
  CHECK_EQ(rowText(g, 2, 4, 2), std::string("04"));
  CHECK_EQ(g.get(0, 5).ch, U'└');
  // Wide box: full name.
  drawAt(g, {0, 0, 62, 10}, d);
  CHECK_EQ(rowText(g, 12, 1, 21), std::string("dubmood.FLC/Razor1911"));
  CHECK_EQ(g.get(62 - 3, 1).ch, U'░');
}

void testMeterNumberFlash() {
  Fixture f(2);
  const InstData d = f.data();
  CellGrid g;
  const Rect r{0, 0, 40, 9};
  // Level at the threshold: not inverted.
  drawAt(g, r, d, {0.02f, 0.0f});
  CHECK(g.get(2, 1).fg == insColor(1));
  CHECK(g.get(2, 1).bg == pal::bg);
  drawAt(g, r, d, {0.5f, 0.0f});
  CHECK(g.get(2, 1).fg == pal::bg);
  CHECK(g.get(2, 1).bg == fade(insColor(1), 0.5));
  CHECK(g.get(3, 1).bg == fade(insColor(1), 0.5));
  CHECK(g.get(2, 4).bg == pal::bg);
  // Meter: round(0.5 * 6) = 3 cells.
  CHECK_EQ(rowText(g, 32, 1, 6), std::string("███░░░"));
  CHECK(g.get(32, 1).fg == insColor(1));
  CHECK(g.get(35, 1).fg == pal::line);
  // Flash: not at 0.05, tints line 1 only, characters unchanged.
  drawAt(g, r, d, {}, {0.05f, 0.0f});
  CHECK(g.get(10, 1).bg == pal::bg);
  drawAt(g, r, d, {}, {1.0f, 0.0f});
  CHECK(g.get(1, 1).bg == mix(pal::bg, insColor(1), 0.22));
  CHECK(g.get(38, 1).bg == mix(pal::bg, insColor(1), 0.22));
  CHECK(g.get(0, 1).bg == pal::bg);
  CHECK(g.get(39, 1).bg == pal::bg);
  CHECK(g.get(10, 2).bg == pal::bg);
  CHECK_EQ(rowText(g, 5, 1, 21), std::string("dubmood.FLC/Razor1911"));
}

void testBitsLabel() {
  Fixture a(8);
  CHECK(a.data().bits == "8-bit");
  CHECK_EQ(std::to_string(a.data().rows.size()) + " · " + a.data().bits, std::string("8 · 8-bit"));
  Fixture b(3, true, 16);
  CellGrid g;
  drawAt(g, {0, 0, 40, 12}, b.data());
  CHECK(rowText(g, 0, 0, 40).find("3 · 16-bit") != std::string::npos);
  Fixture c(5);
  c.art.inst[1].bits = 16;
  drawAt(g, {0, 0, 40, 18}, c.data());
  CHECK(rowText(g, 0, 0, 40).find("5 · mixed") != std::string::npos);
}

void testFallbacks() {
  // No art at all: always compact, wave cells are faint dots.
  Fixture f(2, false);
  CellGrid g;
  drawAt(g, {0, 0, 40, 30}, f.data());
  CHECK(rowText(g, 0, 0, 40).find("compact") != std::string::npos);
  CHECK_EQ(rowText(g, 5, 1, 6), std::string("······"));
  CHECK(g.get(5, 1).fg == pal::faint);
  CHECK_EQ(rowText(g, 2, 2, 2), std::string("02"));

  // Art for the first instrument only: card + one-line row; the height test counts 3 + 1.
  Fixture h(2);
  h.art.inst.pop_back();
  const InstData d = h.data();
  CHECK(!instFullMode(d, 3 + 3 + 1 - 1));
  CHECK(instFullMode(d, 3 + 3 + 1));
  drawAt(g, {0, 0, 40, 7}, d);
  CHECK_EQ(rowText(g, 20, 2, 4), std::string("loop"));
  CHECK_EQ(rowText(g, 2, 4, 2), std::string("02"));
  CHECK_EQ(rowText(g, 5, 4, 6), std::string("······"));
  CHECK_EQ(rowText(g, 12, 4, 9), std::string("(unnamed)"));
  // Footer sits on the second-to-last row only if it is free: h = 7 -> row 5.
  CHECK_EQ(rowText(g, 2, 5, 4), std::string("wave"));

  // Art entry without has_art behaves like a missing one.
  Fixture k(1);
  k.art.inst[0].has_art = false;
  CHECK(!instFullMode(k.data(), 100));

  // Empty waveform source: faint dots even in a card.
  Fixture w(1);
  w.art.inst[0].wave.clear();
  drawAt(g, {0, 0, 40, 6}, w.data());
  CHECK_EQ(rowText(g, 5, 2, 14), std::string("··············"));
  CHECK(g.get(5, 2).fg == pal::faint);
}

void testEmptySong() {
  Fixture f(0, false);
  CellGrid g;
  drawAt(g, {0, 0, 40, 8}, f.data());
  CHECK_EQ(rowText(g, 2, 1, 16), std::string("(no instruments)"));
  CHECK(g.get(2, 1).fg == pal::dim);
  CHECK_EQ(rowText(g, 2, 6, 4).find("wave"), std::string::npos);
  CHECK_EQ(g.get(0, 0).ch, U'┌');
  // No song at all.
  const InstData none = buildInstData(nullptr, nullptr);
  drawAt(g, {0, 0, 40, 8}, none);
  CHECK_EQ(rowText(g, 2, 1, 16), std::string("(no instruments)"));
}

void testInstrumentNineColour() {
  Fixture f(9);
  const InstData d = f.data();
  CellGrid g;
  drawAt(g, {0, 0, 40, 12}, d);  // compact: 9 rows need h >= 11? 3+27 = 30: compact
  CHECK_EQ(rowText(g, 2, 9, 2), std::string("09"));
  CHECK(g.get(2, 9).fg == ICOL[1]);
}

void testPanel() {
  InstrumentsPanel p;
  CHECK(p.id() == PanelId::Instruments);
  FrameModel m;
  m.layout = Layout{};
  CellGrid g(50, 14);
  p.draw(g, {0, 0, 40, 10}, m);
  CHECK_EQ(rowText(g, 2, 1, 16), std::string("(no instruments)"));
  p.draw(g, {0, 0, 1, 1}, m);  // empty rect draws nothing, no crash
  CHECK(p.hitTest({0, 0, 40, 10}, MouseEvent{}, m).none());

  Fixture f(2);
  m.song = std::make_shared<SongInfo>(f.song);
  m.art = std::make_shared<InstrumentArt>(f.art);
  m.snap.song_generation = 1;
  LiveTracker live;
  m.live = &live;
  g.clear();
  p.draw(g, {0, 0, 40, 9}, m);
  CHECK_EQ(rowText(g, 2, 1, 2), std::string("01"));
  CHECK_EQ(rowText(g, 20, 2, 4), std::string("loop"));
}

}  // namespace

int main() {
  testChanListAndHex();
  testModeBoundary();
  testFullCardColumns();
  testCompactColumns();
  testMeterNumberFlash();
  testBitsLabel();
  testFallbacks();
  testEmptySong();
  testInstrumentNineColour();
  testPanel();
  return check::report();
}
