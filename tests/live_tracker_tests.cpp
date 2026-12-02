// LiveTracker on SongInfo built from generated MODs (no song needed): rows
// passed between frames, note state, flashes, levels, tick estimate, resets,
// effect memory and the steady-state allocation check.

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>

#include "core/song_info.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"
#include "ui/live_tracker.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using namespace std::chrono_literals;

// --- counting allocator -----------------------------------------------------
namespace {
std::atomic<long> g_allocs{0};
std::atomic<bool> g_counting{false};
}  // namespace

void* operator new(std::size_t n) {
  if (g_counting.load(std::memory_order_relaxed)) g_allocs.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr int kNch = 4;

struct Fx {
  int note = 0, ins = 0;
  const char* code = "...";
};

// A generated 4-channel MOD, read back through libopenmpt and build_song_info,
// so the tests cover the real MOD -> SongInfo -> LiveTracker path. MODs cannot
// hold note-off / cut / fade cells (255/254/253): those are patched into the
// built SongInfo copy, which is the only part not read back from libopenmpt.
struct Song {
  test::ModuleSpec spec;
  std::vector<std::pair<std::pair<int, int>, int>> patches;  // ((row, ch), note)
  std::shared_ptr<const SongInfo> built;

  const std::shared_ptr<const SongInfo>& info() {
    if (built) return built;
    const auto bytes = test::make_module(spec);
    openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    auto si = std::make_shared<SongInfo>(*build_song_info(mod, nullptr));
    for (const auto& [rc, note] : patches) {
      Cell& c = si->patterns[0].cells[static_cast<std::size_t>(rc.first * kNch + rc.second)];
      c.note = static_cast<std::uint8_t>(note);
    }
    built = std::move(si);
    return built;
  }
};

std::unique_ptr<Song> make_song() {
  auto s = std::make_unique<Song>();
  s->spec.title = "live";
  s->spec.channels = kNch;
  for (int i = 0; i < 8; ++i) {
    test::ModSample smp;
    smp.name = "s" + std::to_string(i + 1);
    smp.data.assign(64, 20);
    s->spec.samples.push_back(std::move(smp));
  }
  s->spec.orders = {0};
  s->spec.patterns.resize(1);
  return s;
}

void put(Song& s, int row, int ch, Fx f) {
  test::ModCell& c = s.spec.patterns[0].at(row, ch);
  if (f.note >= kNoteFade) {
    s.patches.push_back({{row, ch}, f.note});
  } else {
    c.note = f.note;
  }
  c.sample = f.ins;
  if (std::strcmp(f.code, "...") != 0) {
    c.effect = f.code[0];
    c.param = std::stoi(std::string(f.code + 1, 2), nullptr, 16);
  }
}

RowEvent ev(int row, double t, bool disc = false, std::uint64_t gen = 1) {
  RowEvent e;
  e.generation = gen;
  e.order = 0;
  e.pattern = 0;
  e.row = row;
  e.row_start_pos_s = t;
  e.discontinuity = disc;
  return e;
}

struct Clock {
  TimePoint t0 = PlayerClock::now();
  TimePoint at(double s) const { return t0 + std::chrono::duration_cast<PlayerClock::duration>(std::chrono::duration<double>(s)); }
};

Snapshot snap(const Clock& clk, double heard_s, std::uint64_t gen = 1) {
  Snapshot s;
  s.has_song = true;
  s.has_frame = true;
  s.song_generation = gen;
  s.nch = kNch;
  s.frame.generation = gen;
  s.frame.nch = kNch;
  s.frame.speed = 6;
  s.frame.tempo = 125;  // tick = 20 ms, row = 120 ms
  s.frame.heard_at = clk.at(heard_s);
  s.frame.pan.fill(0.5f);
  return s;
}

}  // namespace

int main() {
  const Clock clk;

  {  // multi-row frame, note-on / instrument-only / note-off / no-instrument cases
    auto song = make_song();
    put(*song, 0, 0, {49, 3, "..."});     // note + instrument: note-on
    put(*song, 0, 1, {50, 0, "..."});     // note without any instrument yet: ignored
    put(*song, 1, 1, {0, 2, "..."});      // instrument only: sets ins, no note-on
    put(*song, 1, 0, {0, 0, "A06"});
    put(*song, 2, 1, {51, 0, "..."});     // now the channel has an instrument: note-on
    put(*song, 2, 0, {255, 0, "..."});    // note-off
    put(*song, 3, 2, {60, 4, "..."});
    put(*song, 3, 3, {61, 5, "..."});
    put(*song, 4, 2, {254, 0, "..."});    // cut
    put(*song, 4, 3, {253, 0, "..."});    // fade

    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.0), ev(1, 0.12), ev(2, 0.24)};
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.nch(), kNch);
    CHECK_EQ(lt.channel(0).note, 49);
    CHECK_EQ(lt.channel(0).ins, 3);
    CHECK(!lt.channel(0).on);  // note-off in row 2
    CHECK_EQ(lt.channel(0).triggers, 1);
    CHECK_EQ(lt.channel(1).ins, 2);
    CHECK_EQ(lt.channel(1).note, 51);
    CHECK(lt.channel(1).on);
    CHECK_EQ(lt.channel(1).triggers, 1);  // the instrument-less note and the instrument-only cell did not trigger
    CHECK_EQ(lt.instFlash(3), 1.0f);
    CHECK_EQ(lt.instFlash(2), 1.0f);
    CHECK_EQ(lt.instFlash(7), 0.0f);

    s = snap(clk, 0.0);
    s.rows = {ev(3, 0.36), ev(4, 0.48)};
    lt.update(s, song->info(), clk.at(0.0));  // same time: no decay
    CHECK_EQ(lt.channel(2).note, 60);
    CHECK(!lt.channel(2).on);  // cut
    CHECK_EQ(lt.channel(3).note, 61);  // the last note is kept
    CHECK(!lt.channel(3).on);          // fade
    CHECK_EQ(lt.channel(2).triggers, 1);

    // out-of-range reads are harmless
    CHECK_EQ(lt.channel(99).ins, 0);
    CHECK_EQ(lt.channel(-1).note, 0);
    CHECK_EQ(lt.instFlash(0), 0.0f);
    CHECK_EQ(lt.instFlash(1000), 0.0f);
  }

  {  // levels: instant attack, 150 ms release, mute
    auto song = make_song();
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.frame.vu_mono[0] = 0.8f;
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.level(0), 0.8f);
    s = snap(clk, 0.15);
    lt.update(s, song->info(), clk.at(0.15));
    const float want = 0.8f * std::exp(-1.0f);
    CHECK(std::fabs(lt.level(0) - want) < 0.02f * want);
    // attack is instant even from a decayed level
    s.frame.vu_mono[0] = 0.5f;
    lt.update(s, song->info(), clk.at(0.15));
    CHECK_EQ(lt.level(0), 0.5f);
    // a louder frame never lowers it
    s.frame.vu_mono[0] = 0.1f;
    lt.update(s, song->info(), clk.at(0.15));
    CHECK_EQ(lt.level(0), 0.5f);
    // muted: 0 at once, and stays 0
    s.mute[0] = true;
    s.frame.vu_mono[0] = 0.9f;
    lt.update(s, song->info(), clk.at(0.16));
    CHECK_EQ(lt.level(0), 0.0f);
    s.mute[0] = false;
    s.frame.vu_mono[0] = 0.0f;
    lt.update(s, song->info(), clk.at(0.17));
    CHECK_EQ(lt.level(0), 0.0f);
    // pan comes from the frame, 0..1
    s.frame.pan[1] = 0.25f;
    lt.update(s, song->info(), clk.at(0.18));
    CHECK_EQ(lt.channel(1).pan01, 0.25f);
  }

  {  // flash decay (x0.8 per 50 ms) and instLevel
    auto song = make_song();
    put(*song, 0, 0, {49, 3, "..."});
    put(*song, 0, 1, {50, 3, "..."});
    put(*song, 0, 2, {51, 4, "..."});
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.0)};
    s.frame.vu_mono[0] = 0.3f;
    s.frame.vu_mono[1] = 0.7f;
    s.frame.vu_mono[2] = 0.9f;
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.instFlash(3), 1.0f);
    CHECK(std::fabs(lt.instLevel(3) - 0.7f) < 1e-6f);  // max over the channels playing 3
    CHECK(std::fabs(lt.instLevel(4) - 0.9f) < 1e-6f);
    CHECK_EQ(lt.instLevel(5), 0.0f);
    // channel 3 has no instrument and is loud: instLevel(0) and out-of-range numbers read 0
    s.frame.vu_mono[3] = 0.6f;
    s.rows.clear();
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.channel(3).ins, 0);
    CHECK(lt.level(3) > 0.5f);
    CHECK_EQ(lt.instLevel(0), 0.0f);
    CHECK_EQ(lt.instLevel(-1), 0.0f);
    CHECK_EQ(lt.instLevel(1000), 0.0f);
    s.frame.vu_mono[3] = 0.0f;
    s.rows.clear();
    s.frame.vu_mono.fill(0.0f);
    lt.update(s, song->info(), clk.at(0.05));
    CHECK(std::fabs(lt.instFlash(3) - 0.8f) < 1e-5f);
    lt.update(s, song->info(), clk.at(0.025 + 0.05));  // dt = 25 ms: sqrt(0.8) more
    CHECK(std::fabs(lt.instFlash(3) - 0.8f * std::sqrt(0.8f)) < 1e-5f);
    lt.update(s, song->info(), clk.at(0.7));
    CHECK(lt.instFlash(3) < 0.05f);
    // a note-on after decay is exactly 1 again
    s.rows = {ev(0, 1.0)};
    lt.update(s, song->info(), clk.at(0.8));
    CHECK_EQ(lt.instFlash(3), 1.0f);
    CHECK_EQ(lt.channel(0).triggers, 2);
  }

  {  // tick estimate
    auto song = make_song();
    LiveTracker lt;
    Snapshot s = snap(clk, 1.0);
    s.frame.pos_s = 1.05;            // 50 ms into the row = tick 2 (20 ms ticks)
    s.frame.row_start_pos_s = 1.0;
    lt.update(s, song->info(), clk.at(1.0));
    CHECK_EQ(lt.tick(), 2);
    lt.update(s, song->info(), clk.at(1.035));  // extrapolated: 85 ms -> tick 4
    CHECK_EQ(lt.tick(), 4);
    lt.update(s, song->info(), clk.at(1.5));   // far past the row: clamped to speed-1
    CHECK_EQ(lt.tick(), 5);
    s.paused = true;                   // no extrapolation while paused
    lt.update(s, song->info(), clk.at(1.5));
    CHECK_EQ(lt.tick(), 2);
    s.paused = false;
    s.error = true;                    // no extrapolation while a playback error freezes the position
    s.error_kind = PlaybackError::device;
    lt.update(s, song->info(), clk.at(1.5));
    CHECK_EQ(lt.tick(), 2);
    s.error = false;
    s.error_kind = PlaybackError::none;
    s.frame.pos_s = 0.9;               // before the row start: clamped to 0
    lt.update(s, song->info(), clk.at(1.0));
    CHECK_EQ(lt.tick(), 0);
    s.frame.tempo = 0;                 // guarded
    lt.update(s, song->info(), clk.at(1.0));
    CHECK_EQ(lt.tick(), 0);
    s.frame.tempo = 250;               // 10 ms ticks: floor(30/10) = 3
    s.frame.pos_s = 1.035;
    lt.update(s, song->info(), clk.at(1.0));
    CHECK_EQ(lt.tick(), 3);
  }

  {  // effect memory and the log: A00 after A06, 200 after 225
    auto song = make_song();
    put(*song, 0, 0, {49, 1, "A06"});
    put(*song, 1, 0, {0, 0, "A00"});
    put(*song, 2, 1, {0, 0, "225"});
    put(*song, 3, 1, {0, 0, "200"});
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.0), ev(1, 0.12), ev(2, 0.24), ev(3, 0.36)};
    lt.update(s, song->info(), clk.at(0.0));
    const auto es = lt.log().entries();
    REQUIRE(es.size() == 4);
    CHECK_EQ(es[0].code.str(), "200");
    CHECK_EQ(es[0].desc.str(), "porta down 37");
    CHECK_EQ(es[1].desc.str(), "porta down 37");
    CHECK_EQ(es[2].code.str(), "A00");
    CHECK_EQ(es[2].desc.str(), "vol slide down 6");
    CHECK_EQ(es[3].code.str(), "A06");
    CHECK_EQ(es[3].desc.str(), "vol slide down 6");
    CHECK_EQ(es[3].t, 0.0);
    CHECK_EQ(es[2].t, 0.12);
    CHECK_EQ(es[3].ins, 1);
  }

  {  // the same effect on several channels in one row merges into one entry
    auto song = make_song();
    for (int c = 0; c < kNch; ++c) put(*song, 0, c, {0, 0, "800"});
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.5)};
    lt.update(s, song->info(), clk.at(0.0));
    REQUIRE(lt.log().size() == 1);
    CHECK_EQ(EventLog::label(lt.log().entries()[0].chs), std::string("01–04"));
    CHECK_EQ(lt.log().entries()[0].desc.str(), "pan L 100%");
  }

  {  // any non-zero note (note-off, instrument-less note) re-logs a repeated effect
    auto song = make_song();
    put(*song, 0, 0, {0, 0, "A06"});    // new code: logged
    put(*song, 1, 0, {0, 0, "A06"});    // same code, no note: not logged
    put(*song, 2, 0, {255, 0, "A06"});  // same code with note-off: logged
    put(*song, 3, 0, {50, 0, "A06"});   // same code with a note, no instrument yet: logged
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.0), ev(1, 0.12), ev(2, 0.24), ev(3, 0.36)};
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.log().size(), std::size_t(3));
  }

  {  // song change and seek reset the state
    auto song = make_song();
    put(*song, 0, 0, {49, 3, "A06"});
    put(*song, 1, 0, {52, 3, "..."});
    put(*song, 2, 0, {0, 0, "A06"});  // no note: logged only if the code is new
    LiveTracker lt;
    Snapshot s = snap(clk, 0.0);
    s.rows = {ev(0, 0.0), ev(1, 0.12)};
    lt.update(s, song->info(), clk.at(0.0));
    CHECK_EQ(lt.channel(0).triggers, 2);
    CHECK_EQ(lt.log().size(), std::size_t(1));

    // seek: a discontinuity row resets, then that row is processed
    s = snap(clk, 0.1);
    s.rows = {ev(1, 0.12, true)};
    lt.update(s, song->info(), clk.at(0.1));
    CHECK_EQ(lt.channel(0).triggers, 1);
    CHECK_EQ(lt.channel(0).note, 52);
    CHECK_EQ(lt.log().size(), std::size_t(0));
    // the logged code was forgotten: A06 logs again
    s.rows = {ev(2, 0.24)};
    lt.update(s, song->info(), clk.at(0.1));
    CHECK_EQ(lt.log().size(), std::size_t(1));

    // new song generation resets everything, including levels
    s = snap(clk, 0.2, 2);
    s.frame.vu_mono[0] = 0.0f;
    lt.update(s, song->info(), clk.at(0.2));
    CHECK_EQ(lt.channel(0).triggers, 0);
    CHECK_EQ(lt.channel(0).ins, 0);
    CHECK_EQ(lt.log().size(), std::size_t(0));
    CHECK_EQ(lt.instFlash(3), 0.0f);

    // rows of another generation are ignored
    s = snap(clk, 0.3, 2);
    s.rows = {ev(0, 0.0, false, 1)};
    lt.update(s, song->info(), clk.at(0.3));
    CHECK_EQ(lt.channel(0).triggers, 0);

    // no song: everything cleared
    s = snap(clk, 0.4, 2);
    lt.update(s, nullptr, clk.at(0.4));
    CHECK_EQ(lt.nch(), 0);
    CHECK_EQ(lt.log().size(), std::size_t(0));
  }

  {  // steady state allocates nothing (including descriptions longer than the small-string buffer)
    auto song = make_song();
    put(*song, 0, 0, {49, 3, "..."});
    put(*song, 0, 1, {50, 2, "800"});
    put(*song, 1, 0, {255, 0, "C20"});
    put(*song, 1, 1, {0, 0, "225"});
    put(*song, 2, 2, {0, 0, "A06"});  // long descriptions: "vol slide down 6" (16 chars)
    put(*song, 3, 2, {0, 0, "A00"});
    put(*song, 2, 3, {0, 0, "A06"});
    put(*song, 3, 3, {0, 0, "A00"});
    LiveTracker lt;
    std::vector<Snapshot> frames;
    for (int i = 0; i < 40; ++i) {
      Snapshot s = snap(clk, i * 0.05);
      s.frame.vu_mono[0] = 0.5f;
      s.frame.pos_s = i * 0.05;
      s.rows.reserve(4);
      if (i % 2 == 0) s.rows = {ev(0, i * 0.05), ev(1, i * 0.05 + 0.01), ev(2, i * 0.05 + 0.02), ev(3, i * 0.05 + 0.03)};
      frames.push_back(std::move(s));
    }
    lt.update(frames[0], song->info(), clk.at(0.0));  // sizes the state
    g_allocs = 0;
    g_counting = true;
    for (int i = 1; i < 40; ++i) lt.update(frames[static_cast<std::size_t>(i)], song->info(), clk.at(i * 0.05));
    g_counting = false;
    CHECK_EQ(g_allocs.load(), 0L);
    CHECK(lt.channel(0).triggers > 10);
    CHECK_EQ(lt.log().entries()[0].desc.str(), "vol slide down 6");
  }

  return check::report();
}
