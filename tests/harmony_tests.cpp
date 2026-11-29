// harmony_tests: detectChord templates, the block font and the Harmony panel (plan 5.4).
// Needs no song.

#include <memory>
#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/frame_model.hpp"
#include "ui/harmony.hpp"
#include "ui/live_tracker.hpp"
#include "ui/panels/harmony.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using namespace modconductor::ui::harmony;

namespace {

// Notes are 1-based, 1 = C-0; octave 3 starts at 37, so C-3 = 37, A-3 = 46.
constexpr int C = 37, Cs = 38, D = 39, Ds = 40, E = 41, F = 42, Fs = 43, G = 44, Gs = 45, A = 46,
              As = 47, B = 48;

std::optional<Chord> detect(std::vector<int> notes, double level = 0.8) {
  std::vector<ChordVoice> v;
  for (int n : notes) v.push_back({n, level, false});
  return detectChord(v);
}

void expectChord(std::vector<int> notes, const std::string& name, const std::string& line) {
  const auto c = detect(std::move(notes));
  CHECK(c.has_value());
  if (!c) return;
  CHECK_EQ(chordName(*c), name);
  if (!line.empty()) CHECK_EQ(chordLine(*c), line);
}

std::string rowText(const CellGrid& g, int x, int y, int n) {
  std::string s;
  for (int i = 0; i < n; ++i) appendUtf8(s, g.get(x + i, y).ch);
  return s;
}

// A frame model whose LiveTracker holds one note-on per channel (note, instrument,
// level), driven through update() with a synthetic one-row snapshot.
struct Rig {
  std::shared_ptr<SongInfo> song;
  LiveTracker live;
  FrameModel m;

  Rig(const std::vector<int>& notes, const std::vector<int>& ins, float level,
      std::vector<int> drums, const std::string& key) {
    const int nch = static_cast<int>(notes.size());
    song = std::make_shared<SongInfo>();
    song->nch = nch;
    song->nins = 8;
    song->npat = 1;
    song->norders = 1;
    song->drums = std::move(drums);
    song->key = key;
    song->ch_ins.assign(static_cast<std::size_t>(nch), 0);
    Pattern pat;
    pat.rows = 1;
    pat.cells.resize(static_cast<std::size_t>(nch));
    for (int c = 0; c < nch; ++c) {
      auto& cell = pat.cells[static_cast<std::size_t>(c)];
      cell.note = static_cast<std::uint8_t>(notes[static_cast<std::size_t>(c)]);
      cell.ins = static_cast<std::uint8_t>(ins[static_cast<std::size_t>(c)]);
    }
    song->patterns.push_back(std::move(pat));

    Snapshot& s = m.snap;
    s.has_song = true;
    s.has_frame = true;
    s.song_generation = 1;
    s.nch = nch;
    s.frame.generation = 1;
    s.frame.nch = nch;
    s.frame.tempo = 125;
    s.frame.speed = 6;
    for (int c = 0; c < nch; ++c) s.frame.vu_mono[static_cast<std::size_t>(c)] = level;
    RowEvent ev;
    ev.generation = 1;
    s.rows.push_back(ev);
    m.song = song;
    live.update(s, m.song, TimePoint{});
    m.live = &live;
  }
};

}  // namespace

int main() {
  HarmonyPanel p;
  CHECK(p.id() == PanelId::Harmony);

  // Chords.
  expectChord({A, A + 3, A + 7, A + 10}, "Am7", "minor 7th · A C E G");
  expectChord({C + 12, A + 12, E + 12, G + 12}, "Am7", "minor 7th · A C E G");  // bass C
  expectChord({A, E + 12}, "A5", "power chord · A E");
  expectChord({C, E, G}, "C", "major triad · C E G");
  expectChord({C, Ds, G}, "Cm", "minor triad · C D# G");
  expectChord({C, E, G, As}, "C7", "");
  expectChord({C, E, G, B}, "CM7", "");
  expectChord({C, F, G}, "Csus4", "");
  expectChord({C, D, G}, "Csus2", "");
  expectChord({C, Ds, Fs}, "Cdim", "diminished · C D# F#");
  expectChord({Cs, E, Gs}, "C#m", "");

  // No chord: drums only, a quiet input, no voices.
  {
    std::vector<ChordVoice> drums = {{C, 0.9, true}, {E, 0.9, true}};
    CHECK(!detectChord(drums).has_value());
    CHECK(!detect({C, E, G}, 0.04).has_value());
    CHECK(!detectChord({}).has_value());
    // A drum next to a pitched voice does not count.
    std::vector<ChordVoice> mixed = {{C, 0.8, false}, {E, 0.8, true}};
    const auto c = detectChord(mixed);
    CHECK(c.has_value());
    CHECK_EQ(c->w[4], 0.0);
  }

  // Font.
  CHECK_EQ(bigGlyphWidth('A'), 4);
  CHECK_EQ(bigGlyphWidth('m'), 5);
  CHECK_EQ(bigGlyphWidth('M'), 5);
  CHECK_EQ(bigGlyphWidth('i'), 1);
  CHECK_EQ(bigGlyphWidth('-'), 3);
  CHECK_EQ(bigGlyphWidth('x'), 0);
  CHECK_EQ(bigTextWidth("Am7"), 15);
  CHECK_EQ(bigTextWidth("C#sus4"), 4 + 1 + 4 + 1 + 4 + 1 + 4 + 1 + 4 + 1 + 4);
  CHECK(bigTextWidth("C#sus4") <= 29);
  CHECK(bigTextWidth("G#sus2") <= 29);
  for (const char* glyphs : {"ABCDEFG#m7MsU2" /* U is unknown */, "u4di5-"}) {
    for (const char* q = glyphs; *q; ++q) {
      const int w = bigGlyphWidth(*q);
      if (w == 0) continue;
      for (int r = 0; r < 5; ++r) {
        const std::string_view row = bigGlyphRow(*q, r);
        std::size_t i = 0;
        int cells = 0;
        bool ok = true;
        while (i < row.size()) {
          const char32_t ch = decodeUtf8(row, i);
          ok = ok && (ch == U' ' || ch == U'█');
          ++cells;
        }
        CHECK(ok);
        CHECK_EQ(cells, w);
      }
    }
  }
  {
    CellGrid g(30, 8);
    g.fill(0, 0, 30, 8, U'.', pal::fg);
    drawBigText(g, 1, 1, "Ai", pal::hi);
    CHECK_EQ(g.get(2, 1).ch, U'█');   // A top row " ██ ": x+1
    CHECK_EQ(g.get(1, 1).ch, U'.');        // blank glyph cells stay untouched
    CHECK_EQ(g.get(1, 1).fg, pal::fg);
    CHECK_EQ(g.get(6, 1).ch, U'█');   // i at x = 1 + 4 + 1
  }

  // Panel.
  auto am7 = detect({A, A + 3, A + 7, A + 10});
  CHECK(am7.has_value());
  {
    CellGrid g(60, 30);
    drawHarmony(g, Rect{5, 3, 44, 15}, am7, "A minor");
    CHECK_EQ(rowText(g, 5, 3, 5), "┌─ Ha");
    CHECK_EQ(rowText(g, 5 + 44 - 3 - 7, 3, 7), "A minor");
    CHECK_EQ(rowText(g, 8, 3 + 8, 19), "minor 7th · A C E G");
    CHECK_EQ(rowText(g, 7, 3 + 15 - 2, 12), "C  C# D  D# ");
    // Bars exist (row y+h-3 holds a block of the tallest tone) at pcw = 3.
    CHECK(g.get(7 + 9 * 3, 3 + 15 - 3).ch != U' ');
    // Nothing outside the rect changed.
    CellGrid blank(60, 30);
    for (int y = 0; y < 30; ++y)
      for (int x = 0; x < 60; ++x)
        if (!Rect{5, 3, 44, 15}.contains(x, y)) CHECK(g.get(x, y).ch == blank.get(x, y).ch);
  }
  {
    CellGrid g(60, 30);
    drawHarmony(g, Rect{0, 0, 44, 14}, am7, "A minor");
    bool labels = false;
    for (int y = 0; y < 14; ++y) labels = labels || rowText(g, 2, y, 4) == "C  C";
    CHECK(!labels);
    CHECK_EQ(g.get(2, 14).ch, U' ');
  }
  {
    // A single full-weight tone: the bar is full height, in acc.
    Chord c;
    c.root = 9;
    c.tmpl = 8;
    c.w[9] = 1.0;
    c.tot = 1.0;
    CellGrid g(50, 20);
    drawHarmony(g, Rect{0, 0, 44, 15}, c, "A minor");
    const int x = 2 + 9 * 3;
    for (int row = 0; row < 3; ++row) {
      CHECK_EQ(g.get(x, 15 - 5 + row).ch, U'█');
      CHECK_EQ(g.get(x + 1, 15 - 5 + row).ch, U'█');
      CHECK(g.get(x, 15 - 5 + row).fg == pal::acc);
    }
    CHECK(g.get(x, 13).fg == pal::hi);
    CHECK(g.get(2, 13).fg == pal::dim);  // C is not a chord tone
  }
  {
    CellGrid g(50, 20);
    drawHarmony(g, Rect{0, 0, 44, 15}, std::nullopt, "");
    CHECK_EQ(rowText(g, 3, 2, 18), "(no pitched notes)");
    CHECK_EQ(g.get(3, 8).ch, U' ');
  }
  {
    // Wide boxes: bars stay 2 cells wide at pcw > 3.
    CellGrid g(80, 20);
    drawHarmony(g, Rect{0, 0, 60, 15}, am7, "");
    const int pcw = (60 - 4) / 12;
    CHECK_EQ(pcw, 4);
    CHECK_EQ(rowText(g, 2 + pcw, 13, 2), "C#");
  }

  // HarmonyPanel::draw: live channels -> voices, the drum flag (1-based instrument
  // numbers) and the song key on the border.
  {
    // Am7 on instruments 1..4; instrument 5 is a drum and plays E-3 (would add a tone).
    Rig rig({A, A + 3, A + 7, A + 10, E}, {1, 2, 3, 4, 5}, 0.8f, {5}, "A minor");
    CellGrid g(60, 20);
    p.draw(g, Rect{0, 0, 44, 15}, rig.m);
    CHECK_EQ(rowText(g, 44 - 3 - 7, 0, 7), "A minor");
    CHECK_EQ(rowText(g, 3, 8, 19), "minor 7th · A C E G");
    // Same notes with the drum flag on instrument 4 instead: G is silenced, so no Am7.
    Rig off({A, A + 3, A + 7, A + 10, E}, {1, 2, 3, 4, 5}, 0.8f, {4}, "A minor");
    CellGrid g2(60, 20);
    p.draw(g2, Rect{0, 0, 44, 15}, off.m);
    CHECK(rowText(g2, 3, 8, 19) != "minor 7th · A C E G");
  }
  {
    // Only drums (instrument 1 flagged): no pitched notes, and with a null song/live too.
    Rig rig({C, E}, {1, 1}, 0.9f, {1}, "");
    CellGrid g(60, 20);
    p.draw(g, Rect{0, 0, 44, 15}, rig.m);
    CHECK_EQ(rowText(g, 3, 2, 18), "(no pitched notes)");
    // Silent channels: same.
    Rig quiet({C, E, G}, {1, 1, 1}, 0.0f, {}, "C major");
    CellGrid g2(60, 20);
    p.draw(g2, Rect{0, 0, 44, 15}, quiet.m);
    CHECK_EQ(rowText(g2, 3, 2, 18), "(no pitched notes)");
    FrameModel empty;
    CellGrid g3(60, 20);
    p.draw(g3, Rect{0, 0, 44, 15}, empty);
    CHECK_EQ(rowText(g3, 3, 2, 18), "(no pitched notes)");
  }
  return check::report();
}
