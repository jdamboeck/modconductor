// instruments_tests: the Instruments panel (plan 4.1). Needs no song.

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

#include "core/settings.hpp"
#include "support/check.hpp"
#include "ui/frame.hpp"
#include "ui/input.hpp"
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
  CHECK(g.get(5, 4).fg == mix(pal::dim, pal::faint, 0.65));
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
  // Compact rows keep the dots, named or not.
  CHECK_EQ(rowText(g, 5, 1, 6), std::string("······"));
  CHECK(g.get(5, 1).fg == pal::faint);
  CHECK_EQ(rowText(g, 12, 1, 9), std::string("dubmood.F"));
  CHECK_EQ(rowText(g, 2, 2, 2), std::string("02"));
  CHECK_EQ(rowText(g, 5, 2, 6), std::string("······"));
  CHECK(g.get(5, 2).fg == pal::faint);

  // Art for the first instrument only: card + one-line row; the height test counts 3 + 1.
  Fixture h(2);
  h.art.inst.pop_back();
  const InstData d = h.data();
  CHECK(!instFullMode(d, 3 + 3 + 1 - 1));
  CHECK(instFullMode(d, 3 + 3 + 1));
  drawAt(g, {0, 0, 40, 7}, d);
  CHECK_EQ(rowText(g, 20, 2, 4), std::string("loop"));
  CHECK_EQ(rowText(g, 2, 4, 2), std::string("02"));
  CHECK_EQ(rowText(g, 5, 4, 9), std::string("(unnamed)"));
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

void testNoArtForcedFullStaysCompact() {
  Fixture f(3, false);
  const InstData d = f.data();
  InstOpts o;
  o.mode = kInstModeFull;
  CHECK(!instEffectiveFull(d, 40, o));
  CHECK_EQ(instToggledMode(d, 40, InstOpts{}), kInstModeAuto);
  CellGrid g(42, 12);
  drawInstruments(g, {0, 0, 40, 10}, d, {}, o);
  const std::string top = rowText(g, 0, 0, 40);
  CHECK(top.find("compact") != std::string::npos);
  CHECK(top.find("8-bit") == std::string::npos);
  for (int y = 1; y < 9; ++y) CHECK(rowText(g, 0, y, 40).find("wave") == std::string::npos);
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

// --- #58: mode toggle, scrolling, hidden slots ------------------------------------------

// n slots; slots in `bare` have no art; slots in `named` carry text.
struct Mixed {
  SongInfo song;
  InstrumentArt art;
  Mixed(int n, std::vector<int> bare, std::vector<int> named) {
    song.nins = n;
    song.inst_names.assign(static_cast<std::size_t>(n), std::string());
    song.inst.assign(static_cast<std::size_t>(n), {});
    for (int i = 0; i < n; ++i) {
      const bool b = std::find(bare.begin(), bare.end(), i + 1) != bare.end();
      art.inst.push_back(b ? InstrumentArt::Entry{} : makeEntry(true, 100, 8));
      if (std::find(named.begin(), named.end(), i + 1) != named.end())
        song.inst_names[static_cast<std::size_t>(i)] = "Sleepless";
    }
  }
  InstData data() const { return buildInstData(&song, &art); }
};

struct NoCmd final : Commands {
  void togglePause() override {}
  void seekOrder(int) override {}
  void seekSeconds(double) override {}
  void setVolume(float) override {}
  void toggleLoop() override {}
  void play(TrackId) override {}
  void toggleFav(TrackId) override {}
  void remove(TrackId) override {}
  void undo() override {}
  void setMute(int, bool) override {}
  void solo(const std::vector<int>&) override {}
  void setFilter(std::string_view) override {}
  void setTab(PlaylistTab) override {}
  void quit() override {}
};

bool hasNumber(const CellGrid& g, int x, int rows, const char* n) {
  for (int y = 1; y < rows; ++y)
    if (rowText(g, x, y, 2) == n) return true;
  return false;
}

void testNamedSampleLessRowLayout() {
  const std::string dots("······");
  CellGrid g;
  // Compact (forced): named, unnamed and art-with-empty-wave rows all keep the dots and columns.
  InstOpts compact;
  compact.mode = kInstModeCompact;
  Mixed m(3, {1, 2}, {1});
  g.resize(44, 14);
  g.clear();
  drawInstruments(g, {0, 0, 40, 10}, m.data(), {}, compact);
  CHECK_EQ(rowText(g, 5, 1, 6), dots);
  CHECK_EQ(rowText(g, 5, 2, 6), dots);
  CHECK(rowText(g, 12, 1, 9) == std::string("Sleepless"));
  // Full mode: a named sample-less row is line 1 of a card (name at x+5, no wave column);
  // an unnamed one is the same, in the darker unnamed colour.
  InstOpts full;
  full.mode = kInstModeFull;
  Mixed f(3, {2, 3}, {2});
  g.clear();
  drawInstruments(g, {0, 0, 40, 12}, f.data(), {}, full);
  CHECK_EQ(rowText(g, 2, 4, 2), std::string("02"));
  CHECK(rowText(g, 5, 4, 9) == std::string("Sleepless"));
  CHECK_EQ(rowText(g, 14, 4, 4), std::string("    "));
  CHECK_EQ(rowText(g, 32, 4, 6), std::string("░░░░░░"));  // card meter, mw = 6 at w 40
  CHECK_EQ(rowText(g, 2, 5, 2), std::string("03"));
  CHECK(rowText(g, 5, 5, 9) == std::string("(unnamed)"));
  CHECK_EQ(rowText(g, 5, 5, 1).find("·"), std::string::npos);
  CHECK_EQ(rowText(g, 14, 5, 4), std::string("    "));
  CHECK_EQ(rowText(g, 32, 5, 6), std::string("░░░░░░"));
  const Rgb unnamed = mix(pal::dim, pal::faint, 0.65);
  CHECK(g.get(5, 5).fg == unnamed);
  CHECK(g.get(5, 4).fg == pal::fg);
  // Compact: the unnamed name keeps column 12 and the dots, in the darker colour.
  g.clear();
  drawInstruments(g, {0, 0, 40, 10}, f.data(), {}, compact);
  CHECK_EQ(rowText(g, 5, 3, 6), dots);
  CHECK(rowText(g, 12, 3, 9) == std::string("(unnamed)"));
  CHECK(g.get(12, 3).fg == unnamed);
  // A long name shows the card name width (r.w - mw - 9 = 25), not the compact one (18).
  Mixed l(2, {2}, {2});
  l.song.inst_names[1] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  g.clear();
  drawInstruments(g, {0, 0, 40, 12}, l.data(), {}, full);
  CHECK(rowText(g, 5, 4, 25) == std::string("ABCDEFGHIJKLMNOPQRSTUVWX…"));  // 25 cells, last is the ellipsis
  CHECK_EQ(rowText(g, 30, 4, 2), std::string("  "));
  CHECK_EQ(rowText(g, 32, 4, 6), std::string("░░░░░░"));
  // Compact keeps the compact name width for the same row.
  g.clear();
  drawInstruments(g, {0, 0, 40, 12}, l.data(), {}, compact);
  CHECK(rowText(g, 12, 2, 18) == std::string("ABCDEFGHIJKLMNOPQ…"));
  // Art row with an empty wave keeps the dots in the card.
  Fixture w(1);
  w.art.inst[0].wave.clear();
  drawAt(g, {0, 0, 40, 10}, w.data());
  CHECK_EQ(rowText(g, 5, 2, 14), std::string("··············"));
}

void testPureHelpers() {
  // Botkyrka-like: 11 slots, 9 with art, box h = 30: auto needs 3 + 27 + 2 = 32.
  Mixed b(11, {6, 7}, {});
  const InstData d = b.data();
  CHECK_EQ(d.with_art, 9);
  CHECK(!instAutoFull(d, 30, false));
  CHECK(instAutoFull(d, 32, false));
  InstOpts o;
  CHECK(!instEffectiveFull(d, 30, o));
  CHECK_EQ(instToggledMode(d, 30, o), kInstModeFull);
  o.mode = kInstModeFull;
  CHECK(instEffectiveFull(d, 30, o));
  CHECK_EQ(instToggledMode(d, 30, o), kInstModeAuto);  // back to automatic
  CHECK_EQ(instToggledMode(d, 40, InstOpts{}), kInstModeCompact);
  CHECK_EQ(instContentLines(d, true, false), 29);
  CHECK_EQ(instContentLines(d, false, false), 11);
  CHECK_EQ(instMaxScroll(29, 28), 1);
  CHECK_EQ(instMaxScroll(11, 28), 0);
  CHECK_EQ(instScrollStep(true), 3);
  CHECK_EQ(instScrollStep(false), 1);
  CHECK_EQ(instClampScroll(9, 29, 28), 1);
  CHECK_EQ(instClampScroll(-4, 29, 28), 0);
  CHECK(!instScrollbar(28, 28, 0).shown);
  const InstBar bar = instScrollbar(60, 20, 0);
  CHECK(bar.shown && bar.track_h == 18 && bar.ty == 0 && bar.th >= 1 && bar.th < 18);
  const InstBar end = instScrollbar(60, 20, 40);
  CHECK_EQ(end.ty + end.th, 18);  // thumb at the bottom of the track
  CHECK(!instScrollbar(60, 2, 0).shown);
}

void testForcedFullScrollbar() {
  Mixed b(11, {6, 7}, {});
  const InstData d = b.data();
  const Rect r{0, 0, 60, 30};
  CellGrid g;
  // Default: compact, no scrollbar, the label says compact.
  drawAt(g, r, d);
  CHECK_EQ(g.get(58, 1).ch, U' ');
  CHECK(rowText(g, 48, 0, 10).find("compact") != std::string::npos);
  // Forced full: 29 lines in 28 rows, scrollbar in the rightmost inner column.
  InstOpts o;
  o.mode = kInstModeFull;
  g.resize(r.w + 2, r.h + 2);
  g.clear();
  drawInstruments(g, r, d, InstLive{}, o);
  CHECK(rowText(g, 44, 0, 14).find("11 · 8-bit") != std::string::npos);
  CHECK_EQ(g.get(58, 1).ch, U'▲');
  CHECK_EQ(g.get(58, 28).ch, U'▼');
  CHECK_EQ(g.get(58, 2).ch, U'█');
  CHECK_EQ(g.get(59, 5).ch, U'│');  // the border, untouched
  CHECK_EQ(g.get(0, 29).ch, U'└');
  CHECK_EQ(rowText(g, 2, 28, 4).find("wave"), std::string::npos);  // no footer
  CHECK_EQ(rowText(g, 2, 1, 2), std::string("01"));
  // Wheel to the end: clamped, nothing drawn on or past the border.
  o.scroll = 99;
  g.clear();
  drawInstruments(g, r, d, InstLive{}, o);
  CHECK_EQ(g.get(58, 1).ch, U'▲');
  CHECK_EQ(g.get(58, 27).ch, U'█');
  CHECK_EQ(g.get(0, 29).ch, U'└');
  CHECK_EQ(g.get(59, 29).ch, U'┘');
  for (int x = 0; x < r.w + 2; ++x) CHECK_EQ(g.get(x, 30).ch, U' ');
  CHECK_EQ(g.get(60, 10).ch, U' ');
  // Compact overflow: 11 rows in a 6-row box.
  g.resize(42, 10);
  g.clear();
  drawInstruments(g, {0, 0, 40, 8}, d, InstLive{}, InstOpts{});
  CHECK_EQ(g.get(38, 1).ch, U'▲');
  CHECK_EQ(g.get(38, 6).ch, U'▼');
  // Compact that fits: no bar.
  g.resize(42, 20);
  g.clear();
  drawInstruments(g, {0, 0, 40, 16}, d, InstLive{}, InstOpts{});
  CHECK_EQ(g.get(38, 1).ch, U' ');
  for (int y = 1; y < 15; ++y) CHECK_EQ(rowText(g, 2, y, 40).find("wave"), std::string::npos);  // compact: no footer
  // A long list in a small box keeps a thumb of at least 2 cells, like the playlist.
  CHECK(instScrollbar(500, 20, 0).th >= 2);
}

void testNoScrollByItself() {
  Mixed b(11, {6, 7}, {});
  const InstData d = b.data();
  CellGrid g1, g2;
  g1.resize(42, 10);
  g2.resize(42, 10);
  std::vector<float> lev(11, 0.9f), fl(11, 1.0f);
  drawInstruments(g1, {0, 0, 40, 8}, d, InstLive{}, InstOpts{});
  drawInstruments(g2, {0, 0, 40, 8}, d, InstLive{lev, fl}, InstOpts{});
  CHECK_EQ(rowText(g1, 2, 1, 2), std::string("01"));  // live levels never move the list
  CHECK_EQ(rowText(g2, 2, 1, 2), std::string("01"));
}

void testHideEmpty() {
  // Morninsky-like: 16 slots, 11 with art, 4 empty unnamed, 1 named without art.
  Mixed b(16, {3, 5, 9, 12, 14}, {14});
  const InstData d = b.data();
  CHECK_EQ(d.with_art, 11);
  CHECK_EQ(instVisibleCount(d, false), 16);
  CHECK_EQ(instVisibleCount(d, true), 12);
  CHECK(!instHidden(d.rows[13], true));  // named, no art
  CHECK(instHidden(d.rows[2], true));
  CHECK(!instHidden(d.rows[2], false));
  CHECK_EQ(instContentLines(d, true, true), 34);
  CHECK_EQ(instContentLines(d, true, false), 38);
  CHECK(!instAutoFull(d, 40, false));  // needs 41
  CHECK(instAutoFull(d, 37, true));    // 3 + 34
  CHECK_EQ(instLabel(d, true, true), std::string("12 · 8-bit"));
  CHECK_EQ(instLabel(d, true, false), std::string("16 · 8-bit"));
  CellGrid g;
  InstOpts o;
  o.hide_empty = true;
  g.resize(42, 24);
  g.clear();
  drawInstruments(g, {0, 0, 40, 22}, d, InstLive{}, o);  // compact, 12 rows
  CHECK_EQ(rowText(g, 2, 2, 2), std::string("02"));
  CHECK_EQ(rowText(g, 2, 3, 2), std::string("04"));  // 03 hidden: 02 is followed by 04
  CHECK(!hasNumber(g, 2, 20, "03"));
  CHECK(!hasNumber(g, 2, 20, "05"));
  CHECK(hasNumber(g, 2, 20, "0E"));  // named without art stays
  // The default shows every slot.
  g.clear();
  drawInstruments(g, {0, 0, 40, 22}, d, InstLive{}, InstOpts{});
  CHECK_EQ(rowText(g, 2, 3, 2), std::string("03"));
  CHECK(hasNumber(g, 2, 20, "05"));
  // Hidden rows also leave full mode (tall box, hide on: auto full).
  g.resize(60, 40);
  g.clear();
  drawInstruments(g, {0, 0, 60, 38}, d, InstLive{}, o);
  CHECK(!hasNumber(g, 2, 37, "03"));
  CHECK(rowText(g, 44, 0, 14).find("12 · 8-bit") != std::string::npos);
}

void testLabelAndPanelActions() {
  Mixed b(11, {6, 7}, {});
  FrameModel m;
  m.song = std::make_shared<SongInfo>(b.song);
  m.art = std::make_shared<InstrumentArt>(b.art);
  m.snap.song_generation = 1;
  InstrumentsPanel p;
  const Rect r{0, 0, 60, 30};
  CHECK(instLabelHit(r, "compact", 57, 0));  // right-aligned at w - 3, spaces included
  CHECK(instLabelHit(r, "compact", 49, 0));
  CHECK(!instLabelHit(r, "compact", 48, 0));
  CHECK(!instLabelHit(r, "compact", 58, 0));
  CHECK(!instLabelHit(r, "compact", 55, 1));
  MouseEvent click;
  click.x = 53;
  click.y = 0;
  const Action a = p.hitTest(r, click, m);
  CHECK(a.kind == Action::Kind::Panel && a.code == InstrumentsPanel::kToggleMode);
  click.x = 20;
  CHECK(p.hitTest(r, click, m).none());
  click.x = 53;
  click.button = MouseEvent::Button::Right;
  CHECK(p.hitTest(r, click, m).none());
  // Compact and fitting: the wheel does nothing.
  MouseEvent wheel;
  wheel.kind = MouseEvent::Kind::WheelDown;
  wheel.x = 10;
  wheel.y = 10;
  CHECK(p.hitTest(r, wheel, m).none());
  NoCmd cmd;
  p.apply(a, r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_mode, kInstModeFull);
  // The label now reads "11 · 8-bit" (10 columns): a click on it still toggles.
  click.button = MouseEvent::Button::Left;
  click.x = 55;
  CHECK(!p.hitTest(r, click, m).none());
  click.x = 53;
  const Action w = p.hitTest(r, wheel, m);
  CHECK(w.kind == Action::Kind::Panel && w.code == InstrumentsPanel::kScroll && w.a == 1);
  p.apply(w, r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 1);  // max scroll is 29 - 28 = 1: clamped
  p.apply(w, r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 1);
  wheel.kind = MouseEvent::Kind::WheelUp;
  p.apply(p.hitTest(r, wheel, m), r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 0);
  click.button = MouseEvent::Button::Left;
  p.apply(p.hitTest(r, click, m), r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_mode, kInstModeAuto);
  // The key `i` through the panel.
  CHECK(p.onKey(KeyEvent::character(U'i'), r, m, m.ui, cmd));
  CHECK_EQ(m.ui.inst_mode, kInstModeFull);
  CHECK(!p.onKey(KeyEvent::character(U'x'), r, m, m.ui, cmd));
  // Larger overflow: one card (3 lines) per step, clamped to the content.
  Mixed big(20, {}, {});
  m.song = std::make_shared<SongInfo>(big.song);
  m.art = std::make_shared<InstrumentArt>(big.art);
  m.snap.song_generation = 2;
  m.ui.inst_scroll = 0;
  wheel.kind = MouseEvent::Kind::WheelDown;
  p.apply(p.hitTest(r, wheel, m), r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 3);
  for (int i = 0; i < 40; ++i) p.apply(p.hitTest(r, wheel, m), r, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 60 - 28);
  // Compact mode: one row per step.
  m.ui.inst_mode = kInstModeCompact;
  m.ui.inst_scroll = 0;
  const Rect small{0, 0, 60, 10};
  wheel.y = 5;
  p.apply(p.hitTest(small, wheel, m), small, m, m.ui, cmd);
  CHECK_EQ(m.ui.inst_scroll, 1);
}

void testDispatcherAndReset() {
  Mixed b(11, {6, 7}, {});
  FrameModel m;
  auto song = std::make_shared<SongInfo>(b.song);
  song->nch = 4;
  m.song = song;
  m.art = std::make_shared<InstrumentArt>(b.art);
  m.snap.has_song = true;
  m.snap.song_generation = 1;
  m.layout = computeLayout(122, 52, 4);
  FrameLayout L;
  Panels panels;
  CellGrid g;
  g.resize(122, 52);
  drawFrame(g, m, L, panels);
  NoCmd cmd;
  InputDispatcher in;
  InputContext c{m, L, m.ui, cmd, panels};
  const auto r = rectFor(m.layout, PanelId::Instruments);
  CHECK(r.has_value());
  const InstData d = buildInstData(m.song.get(), m.art.get());
  const bool full0 = instEffectiveFull(d, r->h, {});
  CHECK(in.key(KeyEvent::character(U'i'), c));
  CHECK_EQ(m.ui.inst_mode, full0 ? kInstModeCompact : kInstModeFull);
  CHECK(in.key(KeyEvent::character(U'i'), c));
  CHECK_EQ(m.ui.inst_mode, kInstModeAuto);
  // Neither key acts while the search field is editing.
  m.ui.search_editing = true;
  in.key(KeyEvent::character(U'i'), c);
  in.key(KeyEvent::character(U'I'), c);
  CHECK_EQ(m.ui.inst_mode, kInstModeAuto);
  CHECK(!m.ui.inst_hide_empty);
  m.ui.search_editing = false;
  // I toggles hiding; default shown.
  CHECK(in.key(KeyEvent::character(U'I'), c));
  CHECK(m.ui.inst_hide_empty);
  CHECK(in.key(KeyEvent::character(U'I'), c));
  CHECK(!m.ui.inst_hide_empty);
  // A click on the right label through the dispatcher.
  const std::string lab = instLabel(d, full0, false);
  MouseEvent e;
  e.kind = MouseEvent::Kind::Press;
  e.x = r->x + r->w - 3 - 1;  // inside the label: its last character
  e.y = r->y;
  CHECK(!lab.empty());
  CHECK(in.mouse(e, TimePoint{} + std::chrono::seconds(1), c));
  CHECK_EQ(m.ui.inst_mode, full0 ? kInstModeCompact : kInstModeFull);
  // A new song resets mode and scroll but not the hide option.
  m.ui.inst_scroll = 5;
  m.ui.inst_hide_empty = true;
  std::uint64_t seen = 1;
  resetCursorOnNewSong(m.ui, 1, seen);
  CHECK(m.ui.inst_mode != kInstModeAuto);
  resetCursorOnNewSong(m.ui, 2, seen);
  CHECK_EQ(m.ui.inst_mode, kInstModeAuto);
  CHECK_EQ(m.ui.inst_scroll, 0);
  CHECK(m.ui.inst_hide_empty);
}

void testHideEmptySetting() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("modconductor_inst_hide_" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  {
    Settings s = Settings::load_from(dir);
    CHECK(!s.get("instruments.hide_empty").has_value());  // missing = shown
    s.set("instruments.hide_empty", "1");
    CHECK(s.save());
  }
  {
    Settings s = Settings::load_from(dir);
    CHECK_EQ(s.get("instruments.hide_empty").value_or("0"), std::string("1"));
    s.set("instruments.hide_empty", "0");
    CHECK(s.save());
  }
  {
    Settings s = Settings::load_from(dir);
    CHECK_EQ(s.get("instruments.hide_empty").value_or("0"), std::string("0"));
  }
  fs::remove_all(dir);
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
  testNoArtForcedFullStaysCompact();
  testEmptySong();
  testInstrumentNineColour();
  testPanel();
  testNamedSampleLessRowLayout();
  testPureHelpers();
  testForcedFullScrollbar();
  testNoScrollByItself();
  testHideEmpty();
  testLabelAndPanelActions();
  testDispatcherAndReset();
  testHideEmptySetting();
  return check::report();
}
