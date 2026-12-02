// Player and LoadedSong tests. They run with no audio device: a
// ManualAudioOutput is stepped buffer by buffer, the latency is fake (0.1 s)
// and the clock read by the audio thread is injected.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "core/audio_output.hpp"
#include "core/loaded_song.hpp"
#include "core/player.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"

using namespace modconductor;
using namespace modconductor::test;

// --- Allocation counter (test-only global operator new) ---------------------
// Counts allocations made on the audio thread while g_count is set.

namespace {
std::atomic<bool> g_count{false};
std::atomic<std::thread::id> g_audio_tid{};
std::atomic<long> g_audio_allocs{0};
}  // namespace

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"  // new/delete map to malloc/free here
#endif
void* operator new(std::size_t n) {
  if (g_count.load(std::memory_order_relaxed) && std::this_thread::get_id() == g_audio_tid.load()) {
    g_audio_allocs.fetch_add(1);
    if (std::getenv("PLAYER_TESTS_ABORT_ON_ALLOC")) std::abort();
  }
  void* p = std::malloc(n == 0 ? 1 : n);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr double kLatency = 0.1;
constexpr int kRate = 48000;
constexpr int kFrames = 1024;
constexpr double kBufferS = static_cast<double>(kFrames) / kRate;

TimePoint at(double s) {
  return TimePoint{} + std::chrono::duration_cast<PlayerClock::duration>(std::chrono::duration<double>(s));
}
double secs(TimePoint t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); }
const TimePoint kFarFuture = at(1e6);

// A 4-channel MOD at speed 1 / tempo 255 (9.8 ms rows, shorter than one
// 21.3 ms buffer). Every channel plays a looping square from row 0.
std::vector<std::byte> fast_song(int orders, bool pattern_loop = false) {
  ModuleSpec spec;
  spec.title = "player test";
  spec.channels = 4;
  ModSample square;
  square.name = "square";
  for (int i = 0; i < 64; ++i) square.data.push_back(static_cast<std::int8_t>(i < 32 ? 90 : -90));
  square.loop_start = 0;
  square.loop_length = 64;
  spec.samples.push_back(square);
  ModPattern pat;
  pat.at(0, 0) = {49, 1, 'F', 0x01};  // speed 1
  pat.at(0, 1) = {56, 1, 'F', 0xFF};  // tempo 255
  pat.at(0, 2) = {61, 1, 0, 0};
  pat.at(0, 3) = {44, 1, 0, 0};
  spec.patterns.push_back(pat);
  if (pattern_loop) {  // pattern 1 plays rows 10..20 twice (E60 / E61)
    pat.at(10, 3) = {0, 0, 'E', 0x60};
    pat.at(20, 3) = {0, 0, 'E', 0x61};
  }
  spec.patterns.push_back(pat);
  for (int o = 0; o < orders; ++o) spec.orders.push_back(o % 2);
  return make_module(spec);
}

// 3 orders; the last row of order 2 jumps back to order 1 (B01), so the
// module's restart position is 1:0, not 0:0.
std::vector<std::byte> restart_song() {
  ModuleSpec spec;
  spec.title = "restart test";
  spec.channels = 4;
  ModSample square;
  square.name = "square";
  for (int i = 0; i < 64; ++i) square.data.push_back(static_cast<std::int8_t>(i < 32 ? 90 : -90));
  square.loop_start = 0;
  square.loop_length = 64;
  spec.samples.push_back(square);
  ModPattern pat;
  pat.at(0, 0) = {49, 1, 'F', 0x01};
  pat.at(0, 1) = {56, 1, 'F', 0xFF};
  spec.patterns.push_back(pat);
  pat.at(63, 2) = {0, 0, 'B', 0x01};
  spec.patterns.push_back(pat);
  spec.orders = {0, 0, 1};
  return make_module(spec);
}

// 1 order at speed 1 / tempo 255 with a pattern loop in its last rows:
// E60 at `loop_row`, E61 at row 63, so rows loop_row..63 play twice and the
// jump back lands within 50 ms of the song end.
std::vector<std::byte> end_loop_song(int loop_row) {
  ModuleSpec spec;
  spec.title = "end loop test";
  spec.channels = 4;
  ModSample square;
  square.name = "square";
  for (int i = 0; i < 64; ++i) square.data.push_back(static_cast<std::int8_t>(i < 32 ? 90 : -90));
  square.loop_start = 0;
  square.loop_length = 64;
  spec.samples.push_back(square);
  ModPattern pat;
  pat.at(0, 0) = {49, 1, 'F', 0x01};
  pat.at(0, 1) = {56, 1, 'F', 0xFF};
  pat.at(loop_row, 3) = {0, 0, 'E', 0x60};
  pat.at(63, 3) = {0, 0, 'E', 0x61};
  spec.patterns.push_back(pat);
  spec.orders = {0};
  return make_module(spec);
}

std::unique_ptr<LoadedSong> load(int orders = 2) { return LoadedSong::from_bytes(fast_song(orders), "fast.mod"); }
std::unique_ptr<LoadedSong> load_pattern_loop() {
  return LoadedSong::from_bytes(fast_song(2, true), "loop.mod");
}

// A Player on a ManualAudioOutput with an injected clock.
struct Rig {
  std::atomic<std::int64_t> clock_ns{0};
  ManualAudioOutput* out = nullptr;
  std::unique_ptr<Player> player;
  double t = 10.0;  // test clock, seconds

  explicit Rig(std::function<bool()> fault = {}, double recover_interval_s = 2.0) {
    auto o = std::make_unique<ManualAudioOutput>(kLatency, kRate, kFrames);
    out = o.get();
    PlayerOptions opts;
    opts.recover_interval_s = recover_interval_s;
    opts.render_fault = std::move(fault);
    opts.clock = [this] { return TimePoint{} + std::chrono::nanoseconds(clock_ns.load()); };
    set_clock(t);
    player = std::make_unique<Player>(std::move(o), std::move(opts));
  }

  void set_clock(double s) { clock_ns.store(static_cast<std::int64_t>(std::llround(s * 1e9))); }

  // Completes one buffer write at time t (then advances t by one buffer).
  void step(int n = 1) {
    for (int i = 0; i < n; ++i) {
      set_clock(t);
      out->step(1);
      t += kBufferS;
    }
  }
  double now() const { return t - kBufferS; }  // time of the latest completed write
};

void append(std::vector<RowEvent>& all, const Snapshot& s) { all.insert(all.end(), s.rows.begin(), s.rows.end()); }

// --- LoadedSong ------------------------------------------------------------

void test_loaded_song() {
  bool threw = false;
  try {
    LoadedSong::open("/nonexistent/modconductor/none.mod");
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  const auto dir = std::filesystem::temp_directory_path();
  const auto garbage = dir / "modconductor_player_garbage.mod";
  std::vector<std::byte> junk(300, std::byte{0x5A});
  write_file(garbage, junk);
  threw = false;
  try {
    LoadedSong::open(garbage.string());
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  const auto good = dir / "modconductor_player_good.mod";
  const auto bytes = fast_song(2);
  write_file(good, bytes);
  const auto song = LoadedSong::open(good.string());
  REQUIRE(song != nullptr);
  CHECK(song->module != nullptr);
  CHECK(song->inter != nullptr);
  CHECK(song->inter2 != nullptr);
  CHECK(song->info != nullptr);
  CHECK(song->art != nullptr);
  REQUIRE(song->bytes != nullptr);
  CHECK_EQ(song->bytes->size(), bytes.size());
  CHECK_EQ(song->num_channels, 4);
  CHECK(song->duration_s > 0.5);
  CHECK_EQ(song->path, good.string());
  CHECK_EQ(song->restart_order, 0);
  CHECK_EQ(song->restart_row, 0);
  CHECK_EQ(song->restart_time_s, 0.0);

  // Restart position 1:0: its song time (one order of 64 rows) is precomputed.
  const auto restart = LoadedSong::from_bytes(restart_song(), "restart.mod");
  CHECK_EQ(restart->restart_order, 1);
  CHECK_EQ(restart->restart_row, 0);
  CHECK(restart->restart_time_s > restart->duration_s / 3.0 - 0.05);
  CHECK(restart->restart_time_s < restart->duration_s / 3.0 + 0.05);

  // The reference song, when available: a restart position inside the song.
  if (const char* env = std::getenv("MODCONDUCTOR_TEST_SONG"); env != nullptr && *env != '\0' &&
                                                               std::filesystem::is_regular_file(env)) {
    const auto ref = LoadedSong::open(env);
    CHECK(ref->restart_order >= 0);
    CHECK(ref->restart_row >= 0);
    CHECK(ref->restart_time_s >= 0.0);
    CHECK(ref->restart_time_s < ref->duration_s);
  }

  std::error_code ec;
  std::filesystem::remove(garbage, ec);
  std::filesystem::remove(good, ec);
}

// --- Player ----------------------------------------------------------------

void test_no_song() {
  Rig rig;
  rig.step(3);
  const Snapshot s = rig.player->snapshot(kFarFuture);
  CHECK(!s.has_song);
  CHECK(!s.has_frame);
  CHECK(s.rows.empty());
  CHECK(!s.finished);
  CHECK(rig.player->song() == nullptr);
  const auto buf = rig.out->last_buffer();
  CHECK(std::all_of(buf.begin(), buf.end(), [](float v) { return v == 0.0f; }));
}

void check_pattern_rows(const std::vector<RowEvent>& rows, int order) {
  std::vector<int> seen;
  for (const auto& r : rows) {
    if (r.order == order) seen.push_back(r.row);
  }
  CHECK_EQ(seen.size(), std::size_t{64});
  for (std::size_t i = 0; i < seen.size(); ++i) {
    if (!CHECK_EQ(seen[i], static_cast<int>(i))) break;
  }
}

void test_rows_without_gaps() {
  Rig rig;
  rig.player->swap(load(2));
  std::vector<RowEvent> all;
  for (int i = 0; i < 90; ++i) {
    rig.step();
    append(all, rig.player->snapshot(kFarFuture));
  }
  REQUIRE(!all.empty());
  CHECK(all.front().discontinuity);
  CHECK_EQ(all.front().order, 0);
  CHECK_EQ(all.front().row, 0);
  for (std::size_t i = 1; i < all.size(); ++i) CHECK(!all[i].discontinuity);
  check_pattern_rows(all, 0);
  check_pattern_rows(all, 1);
  // Loop is off: the tail libopenmpt renders after 1:63 logs no row.
  CHECK_EQ(all.back().order, 1);
  CHECK_EQ(all.back().row, 63);
  for (std::size_t i = 1; i < all.size(); ++i) CHECK(all[i].heard_at >= all[i - 1].heard_at);
}

void test_latency() {
  CHECK_EQ(PlayerOptions{}.heard_at_trim_s, kHeardAtTrimS);  // the trim defaults to the constant

  Rig rig;
  rig.player->swap(load(2));
  rig.step();  // the silent buffer rendered before the swap
  const double first_write = rig.t;
  std::vector<RowEvent> all;
  bool saw_frame = false;
  for (int i = 0; i < 40; ++i) {
    rig.step();
    const TimePoint now = at(rig.now());
    const Snapshot s = rig.player->snapshot(now);
    if (s.has_frame) {
      saw_frame = true;
      CHECK(s.frame.heard_at <= now);
      CHECK(rig.now() >= first_write + kLatency - 1e-9);
    } else if (rig.now() >= first_write + kLatency + kBufferS) {
      CHECK(!"a frame should be audible by now");
    }
    for (const auto& r : s.rows) CHECK(r.heard_at <= now);
    // Asking again at the same time returns no row twice.
    CHECK(rig.player->snapshot(now).rows.empty());
    append(all, s);
  }
  CHECK(saw_frame);
  // The first frame is heard L after its write.
  Rig rig2;
  rig2.player->swap(load(2));
  rig2.step(2);
  const double write_t = rig2.now();
  CHECK(!rig2.player->snapshot(at(write_t + kLatency - 0.001)).has_frame);
  const Snapshot s2 = rig2.player->snapshot(at(write_t + kLatency + 0.001));
  CHECK(s2.has_frame);
  CHECK(std::abs(secs(s2.frame.heard_at) - (write_t + kLatency)) < 1e-6);

  // Exactly once across calls: consecutive (order,row) pairs never repeat.
  append(all, rig.player->snapshot(kFarFuture));
  REQUIRE(all.size() > 10);
  for (std::size_t i = 1; i < all.size(); ++i) {
    CHECK(!(all[i].order == all[i - 1].order && all[i].row == all[i - 1].row));
  }
  CHECK_EQ(all.front().row, 0);
}

void test_seek_order() {
  Rig rig;
  rig.player->swap(load(3));
  rig.step(4);
  (void)rig.player->snapshot(kFarFuture);
  rig.player->seek_order(1);
  rig.step(2);
  const Snapshot s = rig.player->snapshot(kFarFuture);
  auto it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
  REQUIRE(it != s.rows.end());
  CHECK_EQ(it->order, 1);
  CHECK_EQ(it->row, 0);
  for (auto j = it + 1; j != s.rows.end(); ++j) CHECK(!j->discontinuity);
  CHECK(s.has_frame);
  CHECK_EQ(s.frame.order, 1);

  // Out-of-range orders are ignored.
  rig.player->seek_order(99);
  rig.step(2);
  const Snapshot s2 = rig.player->snapshot(kFarFuture);
  for (const auto& r : s2.rows) CHECK(!r.discontinuity);
}

void test_seek_seconds() {
  Rig rig;
  rig.player->swap(load(4));
  rig.step(3);
  rig.player->seek_seconds(1.0);
  rig.step(2);
  Snapshot s = rig.player->snapshot(kFarFuture);
  REQUIRE(s.has_frame);
  CHECK(s.frame.pos_s > 1.0);
  rig.player->seek_seconds(-100.0);  // clamped to 0
  rig.step(2);
  s = rig.player->snapshot(kFarFuture);
  auto it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
  REQUIRE(it != s.rows.end());
  CHECK_EQ(it->order, 0);
  CHECK_EQ(it->row, 0);
  CHECK(s.frame.pos_s < 0.1);
}

// Steps until the song has wrapped once (loop on) and the frame is early in
// the second pass. Returns the rows collected so far.
std::vector<RowEvent> play_past_one_loop(Rig& rig, double duration) {
  std::vector<RowEvent> all;
  const int buffers = static_cast<int>(std::ceil((duration + 0.08) / kBufferS));
  for (int i = 0; i < buffers; ++i) {
    rig.step();
    append(all, rig.player->snapshot(kFarFuture));
  }
  return all;
}

// Loop on, one full loop, then loop off: an in-song backward jump (pattern
// loop) is not the end, and every row through 1:63 is still logged.
void test_loop_then_loop_off() {
  Rig rig;
  rig.player->set_loop(true);
  auto song = load_pattern_loop();
  const double dur = song->duration_s;
  rig.player->swap(std::move(song));
  const auto first = play_past_one_loop(rig, dur);
  const Snapshot s0 = rig.player->snapshot(kFarFuture);
  REQUIRE(s0.has_frame);
  CHECK_EQ(s0.frame.order, 0);  // second pass, still in order 0
  CHECK(s0.frame.pos_s <= dur);
  CHECK(s0.frame.pos_s < 0.3);
  // Every Frame/row position stays song time across the wrap.
  for (const auto& r : first) CHECK(r.row_start_pos_s <= dur + 1e-9);

  rig.player->set_loop(false);
  std::vector<RowEvent> rows;
  for (int i = 0; i < 90; ++i) {
    rig.step();
    append(rows, rig.player->snapshot(kFarFuture));
  }
  REQUIRE(!rows.empty());
  std::vector<int> order1;
  for (const auto& r : rows) {
    if (r.order == 1) order1.push_back(r.row);
  }
  CHECK_EQ(order1.size(), std::size_t{64 + 11});  // rows 10..20 twice
  CHECK_EQ(rows.back().order, 1);
  CHECK_EQ(rows.back().row, 63);
  CHECK(rig.player->snapshot(kFarFuture).finished);
}

// After a loop, seek_seconds works from the song position, not libopenmpt's
// cumulative one.
void test_seek_after_loop() {
  Rig rig;
  rig.player->set_loop(true);
  auto song = load_pattern_loop();
  const double dur = song->duration_s;
  rig.player->swap(std::move(song));
  (void)play_past_one_loop(rig, dur + 0.2);
  const Snapshot s0 = rig.player->snapshot(kFarFuture);
  REQUIRE(s0.has_frame);
  const double before = s0.frame.pos_s;
  CHECK(before > 0.15);
  CHECK(before < 0.5);

  rig.player->seek_seconds(-0.1);
  rig.step(2);
  Snapshot s = rig.player->snapshot(kFarFuture);
  auto it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
  REQUIRE(it != s.rows.end());
  CHECK_EQ(it->order, 0);
  CHECK(std::abs(it->row_start_pos_s - (before - 0.1)) < 0.04);
  CHECK(s.frame.pos_s < before);

  rig.player->seek_seconds(0.5);
  rig.step(2);
  s = rig.player->snapshot(kFarFuture);
  it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
  REQUIRE(it != s.rows.end());
  CHECK(it->row_start_pos_s > before + 0.2);
  CHECK(it->row_start_pos_s < dur);
}

// Seeking to the end: never a row or Frame at order == num_orders.
void test_seek_to_end() {
  {
    Rig rig;  // loop off: the song ends
    rig.player->swap(load(2));
    rig.step(5);
    (void)rig.player->snapshot(kFarFuture);
    rig.player->seek_seconds(100.0);
    rig.step(5);
    const Snapshot s = rig.player->snapshot(kFarFuture);
    for (const auto& r : s.rows) CHECK(r.order < 2);
    REQUIRE(s.has_frame);
    CHECK(s.frame.order < 2);
    CHECK(s.finished);
  }
  {
    Rig rig;  // loop on: the song starts again
    rig.player->set_loop(true);
    rig.player->swap(load(2));
    rig.step(5);
    (void)rig.player->snapshot(kFarFuture);
    rig.player->seek_seconds(100.0);
    rig.step(3);
    const Snapshot s = rig.player->snapshot(kFarFuture);
    for (const auto& r : s.rows) CHECK(r.order < 2);
    auto it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
    REQUIRE(it != s.rows.end());
    CHECK_EQ(it->order, 0);
    CHECK_EQ(it->row, 0);
    CHECK(!s.finished);
    CHECK(s.frame.order < 2);
  }
}

void test_mute_solo() {
  Rig rig;
  rig.player->set_loop(true);
  rig.player->swap(load(2));
  rig.step(4);
  Snapshot s = rig.player->snapshot(kFarFuture);
  REQUIRE(s.has_frame);
  CHECK_EQ(s.nch, 4);
  CHECK_EQ(s.frame.nch, 4);
  CHECK(s.frame.vu_mono[0] > 0.0f);
  CHECK(!s.mute[0]);
  for (int ch = 0; ch < 4; ++ch) {
    CHECK(s.frame.pan[static_cast<std::size_t>(ch)] >= 0.0f);
    CHECK(s.frame.pan[static_cast<std::size_t>(ch)] <= 1.0f);
  }

  rig.player->set_mute(0, true);
  rig.step(3);
  s = rig.player->snapshot(kFarFuture);
  CHECK(s.mute[0]);
  CHECK_EQ(s.frame.vu_mono[0], 0.0f);
  CHECK(s.frame.vu_mono[1] > 0.0f);

  rig.player->solo({1});
  rig.step(3);
  s = rig.player->snapshot(kFarFuture);
  CHECK(s.mute[0]);
  CHECK(!s.mute[1]);
  CHECK(s.mute[2]);
  CHECK(s.mute[3]);
  CHECK_EQ(s.frame.vu_mono[0], 0.0f);
  CHECK(s.frame.vu_mono[1] > 0.0f);
  CHECK_EQ(s.frame.vu_mono[2], 0.0f);
  CHECK_EQ(s.frame.vu_mono[3], 0.0f);
  // Only channel 1 sounds now: check the module really muted the others.
  const auto solo_buf = rig.out->last_buffer();
  CHECK(std::any_of(solo_buf.begin(), solo_buf.end(), [](float v) { return v != 0.0f; }));

  rig.player->solo({});
  rig.step(3);
  s = rig.player->snapshot(kFarFuture);
  for (int ch = 0; ch < 4; ++ch) CHECK(!s.mute[static_cast<std::size_t>(ch)]);
  CHECK(s.frame.vu_mono[0] > 0.0f);

  rig.player->set_mute(7, true);  // out of range: ignored
  CHECK(!rig.player->snapshot(kFarFuture).mute[7]);
}

void test_finished() {
  // Loop off: finished only once the end has been heard.
  {
    Rig rig;
    rig.player->set_loop(false);
    rig.player->swap(load(1));  // 64 rows at ~9.8 ms
    struct Obs {
      double t;
      bool finished;
    };
    std::vector<Obs> obs;
    double last_write = 0;  // write time of the last buffer with audio
    for (int i = 0; i < 60; ++i) {
      rig.step();
      const auto buf = rig.out->last_buffer();
      if (std::any_of(buf.begin(), buf.end(), [](float v) { return v != 0.0f; })) last_write = rig.now();
      const Snapshot s = rig.player->snapshot(at(rig.now()));
      obs.push_back({rig.now(), s.finished});
    }
    const Snapshot end = rig.player->snapshot(kFarFuture);
    CHECK(end.finished);
    REQUIRE(last_write > 0);
    const double last_heard = last_write + kLatency;
    bool any = false;
    for (const auto& o : obs) {
      if (o.t <= last_write + 1e-9) CHECK(!o.finished);       // rendered but not heard yet
      if (o.t < last_heard - kBufferS - 1e-9) CHECK(!o.finished);
      if (o.t >= last_heard + 1e-9) CHECK(o.finished);
      any = any || o.finished;
    }
    CHECK(any);
  }
  // Loop on: never finished.
  {
    Rig rig;
    rig.player->set_loop(true);
    rig.player->swap(load(1));
    bool finished = false;
    for (int i = 0; i < 120; ++i) {
      rig.step();
      finished = finished || rig.player->snapshot(at(rig.now())).finished;
    }
    CHECK(!finished);
    CHECK(rig.player->snapshot(kFarFuture).has_frame);
    CHECK(rig.player->snapshot(kFarFuture).loop);
  }
  // Turning loop on after the end restarts the song.
  {
    Rig rig;
    rig.player->swap(load(1));
    rig.step(50);
    CHECK(rig.player->snapshot(kFarFuture).finished);
    rig.player->set_loop(true);
    rig.step(3);
    const Snapshot s = rig.player->snapshot(kFarFuture);
    CHECK(!s.finished);
    CHECK(std::any_of(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity && r.row == 0; }));
  }
  // It restarts where a natural loop would (the module's restart position).
  {
    Rig rig;
    rig.player->set_loop(true);
    auto song = LoadedSong::from_bytes(restart_song(), "restart.mod");
    const double dur = song->duration_s;
    rig.player->swap(std::move(song));
    const auto rows = play_past_one_loop(rig, dur);
    int wrap_order = -1, wrap_row = -1;
    for (std::size_t i = 1; i < rows.size(); ++i) {
      if (rows[i].order < rows[i - 1].order) {
        wrap_order = rows[i].order;
        wrap_row = rows[i].row;
        break;
      }
    }
    CHECK_EQ(wrap_order, 1);
    CHECK_EQ(wrap_row, 0);

    Rig rig2;
    rig2.player->swap(LoadedSong::from_bytes(restart_song(), "restart.mod"));
    rig2.step(static_cast<int>(std::ceil(dur / kBufferS)) + 20);
    CHECK(rig2.player->snapshot(kFarFuture).finished);
    rig2.player->set_loop(true);
    rig2.step(3);
    const Snapshot s = rig2.player->snapshot(kFarFuture);
    CHECK(!s.finished);
    auto it = std::find_if(s.rows.begin(), s.rows.end(), [](const RowEvent& r) { return r.discontinuity; });
    REQUIRE(it != s.rows.end());
    CHECK_EQ(it->order, wrap_order);
    CHECK_EQ(it->row, wrap_row);
  }
}

// A pattern loop in the last rows at speed 1 / tempo 255 lands within 50 ms of
// the end. It is not the song end: with loop off its repeated rows are all
// logged; with loop on its rows keep song time and the real wrap is found.
void test_pattern_loop_at_end() {
  constexpr int kLoopRow = 61;
  constexpr int kLooped = 64 - kLoopRow;
  {
    Rig rig;  // loop off
    auto song = LoadedSong::from_bytes(end_loop_song(kLoopRow), "endloop.mod");
    const double dur = song->duration_s;
    rig.player->swap(std::move(song));
    std::vector<RowEvent> rows;
    for (int i = 0; i < static_cast<int>(std::ceil(dur / kBufferS)) + 20; ++i) {
      rig.step();
      append(rows, rig.player->snapshot(kFarFuture));
    }
    CHECK(rig.player->snapshot(kFarFuture).finished);
    CHECK_EQ(rows.size(), std::size_t{64 + kLooped});
    if (rows.size() >= std::size_t{64 + kLooped}) {
      for (int i = 0; i < 64; ++i) CHECK_EQ(rows[static_cast<std::size_t>(i)].row, i);
      for (int i = 0; i < kLooped; ++i) CHECK_EQ(rows[static_cast<std::size_t>(64 + i)].row, kLoopRow + i);
    }
    const Snapshot s = rig.player->snapshot(kFarFuture);
    REQUIRE(s.has_frame);
    CHECK_EQ(s.frame.row, 63);
  }
  {
    Rig rig;  // loop on
    rig.player->set_loop(true);
    auto song = LoadedSong::from_bytes(end_loop_song(kLoopRow), "endloop.mod");
    const double dur = song->duration_s;
    rig.player->swap(std::move(song));
    std::vector<RowEvent> rows;
    std::vector<double> frame_pos;
    for (int i = 0; i < static_cast<int>(std::ceil(2.5 * dur / kBufferS)); ++i) {
      rig.step();
      const Snapshot s = rig.player->snapshot(kFarFuture);
      append(rows, s);
      if (s.has_frame) frame_pos.push_back(s.frame.pos_s);
    }
    const double row_s = dur / (64 + kLooped);
    // Each pass: 0:0..0:63, then the loop rows again. Within a pass song time
    // only moves forward, one row at a time (row 0 of the first pass is longer:
    // speed and tempo are set on it).
    int wraps = 0;
    std::size_t pass_start = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
      CHECK(rows[i].row_start_pos_s <= dur + 1e-9);
      if (i > 0 && rows[i].row == 0) {
        ++wraps;
        CHECK(rows[i].row_start_pos_s < row_s);  // the wrap rebases to song time 0
        CHECK_EQ(i - pass_start, std::size_t{64 + kLooped});
        pass_start = i;
      } else if (i > 0) {
        const double step = rows[i].row_start_pos_s - rows[i - 1].row_start_pos_s;
        CHECK(step > 0.0);
        CHECK(step < 2.5 * row_s);
      }
    }
    CHECK(wraps >= 2);
    // Frames follow song time: they are not stuck at the duration.
    const auto at_end = std::count_if(frame_pos.begin(), frame_pos.end(), [&](double p) { return p >= dur - 1e-9; });
    CHECK(at_end <= 2);
  }
}

void test_pause() {
  Rig rig;
  rig.player->set_loop(true);
  rig.player->swap(load(2));
  rig.step(3);
  rig.player->toggle_pause();
  CHECK(rig.player->paused());
  rig.step(2);  // the buffer rendered before the pause is still heard
  const Snapshot a = rig.player->snapshot(kFarFuture);
  CHECK(a.paused);
  rig.step(4);
  const Snapshot b = rig.player->snapshot(kFarFuture);
  CHECK(b.rows.empty());
  CHECK_EQ(a.frame.pos_s, b.frame.pos_s);
  const auto buf = rig.out->last_buffer();
  CHECK(std::all_of(buf.begin(), buf.end(), [](float v) { return v == 0.0f; }));
  // The Frames heard while paused are silent: zero VU, same position.
  REQUIRE(b.has_frame);
  CHECK(secs(b.frame.heard_at) > secs(a.frame.heard_at));
  for (int ch = 0; ch < 4; ++ch) CHECK_EQ(b.frame.vu_mono[static_cast<std::size_t>(ch)], 0.0f);
  rig.player->toggle_pause();
  rig.step(3);
  const Snapshot c = rig.player->snapshot(kFarFuture);
  CHECK(!c.paused);
  CHECK(c.frame.pos_s > b.frame.pos_s);
  CHECK(c.frame.vu_mono[0] > 0.0f);

  // A seek while paused shows at once: new position and its discontinuity row.
  rig.player->toggle_pause();
  rig.step(2);
  (void)rig.player->snapshot(kFarFuture);
  rig.player->seek_order(1);
  rig.step(2);
  const Snapshot d = rig.player->snapshot(kFarFuture);
  REQUIRE(d.has_frame);
  CHECK_EQ(d.frame.order, 1);
  CHECK_EQ(d.frame.row, 0);
  REQUIRE(d.rows.size() == 1);
  CHECK(d.rows[0].discontinuity);
  CHECK_EQ(d.rows[0].order, 1);
  CHECK_EQ(d.rows[0].row, 0);
  rig.player->toggle_pause();
  rig.step(3);
  const Snapshot e = rig.player->snapshot(kFarFuture);
  REQUIRE(!e.rows.empty());
  for (const auto& r : e.rows) CHECK(!r.discontinuity);  // logged once, not again on resume
  CHECK_EQ(e.rows.front().order, 1);
  CHECK_EQ(e.rows.front().row, 1);
}

void test_swap() {
  Rig rig;
  rig.player->swap(load(2));
  const auto gen1 = rig.player->song_generation();
  rig.step(5);  // rows of song 1 left unread
  rig.player->set_volume(0.3f);
  rig.player->toggle_pause();
  rig.player->set_mute(2, true);
  rig.player->swap(load(3));
  const auto gen2 = rig.player->song_generation();
  CHECK_EQ(gen2, gen1 + 1);
  CHECK(!rig.player->paused());  // swap unpauses
  rig.step(4);
  const Snapshot s = rig.player->snapshot(kFarFuture);
  CHECK_EQ(s.song_generation, gen2);
  CHECK_EQ(s.volume, 0.3f);
  CHECK(!s.mute[2]);
  CHECK(s.frame.vu_mono[2] > 0.0f);  // the new song's channel 2 is not muted
  REQUIRE(!s.rows.empty());
  for (const auto& r : s.rows) CHECK_EQ(r.generation, gen2);
  CHECK(s.rows.front().discontinuity);
  CHECK_EQ(s.rows.front().order, 0);
  CHECK_EQ(s.rows.front().row, 0);
  CHECK(s.has_frame);
  CHECK_EQ(s.frame.generation, gen2);
  CHECK(rig.player->song() != nullptr);
  CHECK(rig.player->art() != nullptr);

  rig.player->swap(nullptr);  // unload
  rig.step(2);
  const Snapshot e = rig.player->snapshot(kFarFuture);
  CHECK(!e.has_song);
  CHECK(!e.has_frame);
  CHECK(e.rows.empty());
}

void test_volume() {
  Rig a, b;
  a.player->set_loop(true);
  b.player->set_loop(true);
  a.player->swap(load(2));
  b.player->swap(load(2));
  b.player->set_volume(0.5f);
  a.step(6);
  b.step(6);
  const auto fa = a.out->last_buffer();
  const auto fb = b.out->last_buffer();
  REQUIRE(fa.size() == fb.size());
  CHECK(std::any_of(fa.begin(), fa.end(), [](float v) { return std::abs(v) > 0.01f; }));
  float worst = 0;
  for (std::size_t i = 0; i < fa.size(); ++i) worst = std::max(worst, std::abs(fb[i] - 0.5f * fa[i]));
  CHECK(worst < 1e-6f);
  b.player->set_volume(2.0f);  // clamped
  CHECK_EQ(b.player->volume(), 1.0f);
}

// A failing output freezes playback (position, rows, meters), reports a device
// error, and playback continues from the same position once recover() works.
void test_device_failure() {
  Rig rig({}, 0.2);  // recover attempts every 0.2 s of test clock
  rig.player->set_loop(true);
  rig.player->swap(load(16));
  rig.step(5);
  CHECK(!rig.player->snapshot(kFarFuture).error);

  rig.out->set_fail_writes(true);
  rig.step(3);  // the first failing write flags the error
  const Snapshot a = rig.player->snapshot(kFarFuture);
  CHECK(a.error);
  CHECK(a.error_kind == PlaybackError::device);
  CHECK(!a.error_message.empty());
  CHECK_EQ(a.error_generation, rig.player->song_generation());
  CHECK(rig.player->error());
  REQUIRE(a.has_frame);

  rig.step(12);  // still failing: nothing moves
  const Snapshot b = rig.player->snapshot(kFarFuture);
  CHECK(b.error_kind == PlaybackError::device);
  CHECK(b.rows.empty());
  CHECK_EQ(b.frame.pos_s, a.frame.pos_s);
  CHECK_EQ(b.frame.order, a.frame.order);
  CHECK_EQ(b.frame.row, a.frame.row);
  CHECK(rig.out->recover_calls() >= 1u);  // it tried (and failed)

  // Commands still drain while frozen: a mute and a pause are applied.
  rig.player->set_mute(1, true);
  rig.step(2);
  CHECK(rig.player->snapshot(kFarFuture).mute[1]);

  rig.out->set_recover_ok(true);
  for (int i = 0; i < 20 && rig.player->error(); ++i) rig.step(1);  // until the next 0.2 s retry recovers
  rig.step(1);
  const Snapshot c = rig.player->snapshot(kFarFuture);
  CHECK(!c.error);
  CHECK(c.error_kind == PlaybackError::none);
  CHECK(c.error_message.empty());
  CHECK(!rig.player->error());
  rig.step(2);
  const Snapshot d = rig.player->snapshot(kFarFuture);
  CHECK(!d.error);
  CHECK(d.frame.pos_s > b.frame.pos_s);  // continues from the frozen position
  // Seamless: 3 buffers after the first resumed one, at most one dropped buffer plus those.
  CHECK(d.frame.pos_s - b.frame.pos_s < 6 * kBufferS);
  CHECK(!d.rows.empty());
}

// A throwing render (test hook) sets a render error for that song, stops
// rendering it with no further throws, and a new song clears the error.
void test_render_failure() {
  std::atomic<bool> fault{false};
  std::atomic<int> calls{0};
  Rig rig([&] {
    if (!fault.load()) return false;
    calls.fetch_add(1);
    return true;
  });
  rig.player->set_loop(true);
  rig.player->swap(load(16));
  rig.step(5);
  CHECK(!rig.player->snapshot(kFarFuture).error);

  fault.store(true);
  rig.step(3);
  const Snapshot a = rig.player->snapshot(kFarFuture);
  CHECK(a.error);
  CHECK(a.error_kind == PlaybackError::render);
  CHECK(!a.error_message.empty());
  CHECK_EQ(a.error_generation, rig.player->song_generation());
  CHECK_EQ(calls.load(), 1);

  rig.step(10);
  const Snapshot b = rig.player->snapshot(kFarFuture);
  CHECK_EQ(calls.load(), 1);  // never rendered (nor thrown) again
  CHECK(b.error_kind == PlaybackError::render);
  CHECK(b.rows.empty());
  CHECK_EQ(b.frame.pos_s, a.frame.pos_s);
  // Like a pause: the failure published one silent frame, so the meters are zero.
  for (int ch = 0; ch < 4; ++ch) CHECK_EQ(b.frame.vu_mono[static_cast<std::size_t>(ch)], 0.0f);
  const auto buf = rig.out->last_buffer();
  CHECK(std::all_of(buf.begin(), buf.end(), [](float v) { return v == 0.0f; }));
  rig.player->seek_order(1);  // commands keep draining; the song stays stopped
  rig.step(3);
  CHECK_EQ(calls.load(), 1);
  CHECK(rig.player->snapshot(kFarFuture).error_kind == PlaybackError::render);

  fault.store(false);
  rig.player->swap(load(16));  // a new song clears it
  rig.step(5);
  const Snapshot c = rig.player->snapshot(kFarFuture);
  CHECK(!c.error);
  CHECK(c.error_kind == PlaybackError::none);
  CHECK_EQ(c.song_generation, rig.player->song_generation());
  REQUIRE(c.has_frame);
  CHECK(c.frame.pos_s > 0.0);
  CHECK(!c.rows.empty());
}

// No allocation on the audio thread while the device is failing and recovering.
void test_no_allocation_device_failure() {
  Rig rig({}, 0.3);
  rig.player->set_loop(true);
  rig.player->swap(load(16));
  rig.step(20);
  (void)rig.player->snapshot(kFarFuture);
  g_audio_tid.store(rig.out->writer_thread());
  g_audio_allocs.store(0);
  g_count.store(true);
  rig.out->set_fail_writes(true);
  for (int i = 0; i < 30; ++i) {
    rig.step();
    (void)rig.player->snapshot(at(rig.now()));
  }
  rig.out->set_recover_ok(true);
  for (int i = 0; i < 40; ++i) {
    rig.step();
    (void)rig.player->snapshot(at(rig.now()));
  }
  g_count.store(false);
  CHECK(!rig.player->error());
  CHECK_EQ(g_audio_allocs.load(), 0L);
}

// Steady state between loop points: no allocation at all. The song is long
// enough (16 orders, ~10 s, ~470 buffers) that the 220 buffers never wrap;
// test_allocation_at_wrap covers the loop point.
void test_no_allocation() {
  Rig rig;
  rig.player->set_loop(true);
  rig.player->swap(load(16));
  rig.step(20);  // warm up
  (void)rig.player->snapshot(kFarFuture);
  g_audio_tid.store(rig.out->writer_thread());
  g_audio_allocs.store(0);
  g_count.store(true);
  for (int i = 0; i < 200; ++i) {
    if (i % 50 == 10) rig.player->set_mute(1, (i / 50) % 2 == 0);
    rig.step();
    (void)rig.player->snapshot(at(rig.now()));
  }
  g_count.store(false);
  CHECK_EQ(g_audio_allocs.load(), 0L);
}

// Known exception, accepted by the maintainer (listed in
// docs/design/DEVIATIONS.md via #23): with loop on, libopenmpt allocates
// inside read_interleaved_stereo at every wrap (it reinitialises its row
// visitor). The Player must add nothing on top: over the same frames, the
// audio thread allocates exactly as often as a bare module_ext read loop
// does. Checked for a restart position of 0:0 and of 1:0.
void check_allocation_at_wrap(const std::vector<std::byte>& bytes, int restart_order) {
  constexpr int kWarm = 20, kCount = 200, kSub = 128;

  // Bare libopenmpt on this thread, same sub-blocks and frame count.
  long bare = 0;
  {
    auto song = LoadedSong::from_bytes(bytes, "bare.mod");
    song->module->set_repeat_count(-1);
    std::vector<float> buf(static_cast<std::size_t>(kSub) * 2);
    for (int i = 0; i < kWarm * kFrames / kSub; ++i) song->module->read_interleaved_stereo(kRate, kSub, buf.data());
    g_audio_tid.store(std::this_thread::get_id());
    g_audio_allocs.store(0);
    g_count.store(true);
    for (int i = 0; i < kCount * kFrames / kSub; ++i) song->module->read_interleaved_stereo(kRate, kSub, buf.data());
    g_count.store(false);
    bare = g_audio_allocs.load();
  }

  Rig rig;
  rig.player->set_loop(true);
  rig.player->swap(LoadedSong::from_bytes(bytes, "fast.mod"));
  rig.step(1);  // the silent buffer rendered before the swap
  rig.step(kWarm);
  (void)rig.player->snapshot(kFarFuture);
  std::vector<RowEvent> rows;
  g_audio_tid.store(rig.out->writer_thread());
  g_audio_allocs.store(0);
  g_count.store(true);
  for (int i = 0; i < kCount; ++i) {
    rig.step();
    append(rows, rig.player->snapshot(at(rig.now())));
  }
  g_count.store(false);
  append(rows, rig.player->snapshot(kFarFuture));
  int wraps = 0;
  for (std::size_t i = 1; i < rows.size(); ++i) {
    if (rows[i].order < rows[i - 1].order) {
      ++wraps;
      CHECK_EQ(rows[i].order, restart_order);
    }
  }
  CHECK(wraps >= 2);
  CHECK_EQ(g_audio_allocs.load(), bare);
}

void test_allocation_at_wrap() {
  check_allocation_at_wrap(fast_song(2), 0);  // ~1.25 s: wraps 3 times in 200 buffers
  check_allocation_at_wrap(restart_song(), 1);  // restarts at 1:0
}

// --- Commands while the audio thread is stalled -----------------------------

// Pause, loop and mute are state: after more than kCommandQueueCapacity
// commands during a stall, the audio thread ends up with the UI's last state.
void test_state_survives_stall() {
  constexpr int kBurst = static_cast<int>(kCommandQueueCapacity) + 46;  // 302: a 255-command prefix would end paused, the full burst ends playing
  {
    Rig rig;
    rig.player->swap(load(2));
    rig.step(3);
    for (int i = 0; i < kBurst; ++i) rig.player->toggle_pause();
    CHECK(!rig.player->paused());
    CHECK_EQ(rig.player->snapshot(kFarFuture).dropped_commands, std::uint64_t{0});  // state, not queue entries
    rig.step(3);  // the buffer in flight, then the state is applied
    const Snapshot a = rig.player->snapshot(kFarFuture);
    rig.step(4);
    const Snapshot b = rig.player->snapshot(kFarFuture);
    CHECK(!b.paused);
    CHECK(b.frame.pos_s > a.frame.pos_s);  // still playing: the first 255 toggles alone would pause
  }
  {
    Rig rig;
    rig.player->swap(load(1));
    rig.step(3);
    for (int i = 0; i < kBurst; ++i) {
      rig.player->set_loop(i % 2 != 0);     // ends on (a 255-command prefix ends off)
      rig.player->set_mute(0, i % 2 != 0);  // ends muted (prefix: unmuted)
      rig.player->set_mute(1, i % 2 == 0);  // ends unmuted (prefix: muted)
    }
    rig.player->set_mute(2, true);
    CHECK(rig.player->loop());
    CHECK_EQ(rig.player->snapshot(kFarFuture).dropped_commands, std::uint64_t{0});
    std::vector<RowEvent> all;
    for (int i = 0; i < 100; ++i) {  // ~2 s: a 64-row song of ~0.6 s must wrap
      rig.step();
      append(all, rig.player->snapshot(kFarFuture));
    }
    CHECK(all.size() > 64);  // looped
    const Snapshot s = rig.player->snapshot(kFarFuture);
    REQUIRE(s.has_frame);
    CHECK(s.mute[0]);
    CHECK(!s.mute[1]);
    CHECK_EQ(s.frame.vu_mono[0], 0.0f);  // the audio thread applied the mask
    CHECK_EQ(s.frame.vu_mono[2], 0.0f);
    CHECK(s.frame.vu_mono[1] > 0.0f);
  }
}

// Seeks keep their order up to the queue capacity, and the newest is never lost.
void test_seeks_survive_stall() {
  constexpr int kSeeks = static_cast<int>(kCommandQueueCapacity) + 44;  // 300
  Rig rig;
  rig.player->set_loop(true);
  rig.player->swap(load(4));
  rig.step(3);
  CHECK_EQ(rig.player->snapshot(kFarFuture).dropped_commands, std::uint64_t{0});
  for (int i = 0; i < kSeeks - 1; ++i) rig.player->seek_order(i % 3);
  rig.player->seek_order(3);  // the newest, issued with the queue full
  // The queue holds capacity - 1 entries; every further seek was counted.
  CHECK_EQ(rig.player->snapshot(kFarFuture).dropped_commands,
           static_cast<std::uint64_t>(kSeeks - (kCommandQueueCapacity - 1)));
  rig.step(3);
  const Snapshot s = rig.player->snapshot(kFarFuture);
  REQUIRE(s.has_frame);
  CHECK_EQ(s.frame.order, 3);

  // Order within the queue: the last queued seek wins over earlier ones.
  Rig rig2;
  rig2.player->set_loop(true);
  rig2.player->swap(load(4));
  rig2.step(3);
  for (int i = 0; i < 10; ++i) rig2.player->seek_order(i % 4);  // last: 1
  rig2.step(3);
  CHECK_EQ(rig2.player->snapshot(kFarFuture).frame.order, 1);
  CHECK_EQ(rig2.player->snapshot(kFarFuture).dropped_commands, std::uint64_t{0});

  // Relative seeks make the apply order observable: FIFO ends near 1.5 s,
  // LIFO ends at 0 (order 3, then clamped), "newest only" ends near the
  // current position + 0.5 s.
  Rig rig3;
  rig3.player->swap(load(4));
  rig3.step(3);
  rig3.player->seek_order(3);
  rig3.player->seek_seconds(-100.0);
  for (int i = 0; i < 3; ++i) rig3.player->seek_seconds(0.5);
  rig3.step(3);
  const Snapshot s3 = rig3.player->snapshot(kFarFuture);
  REQUIRE(s3.has_frame);
  CHECK(s3.frame.pos_s > 1.4);
  CHECK(s3.frame.pos_s < 1.8);
  CHECK_EQ(rig3.player->snapshot(kFarFuture).dropped_commands, std::uint64_t{0});
}

}  // namespace

int main() {
  test_loaded_song();
  test_no_song();
  test_rows_without_gaps();
  test_latency();
  test_seek_order();
  test_seek_seconds();
  test_loop_then_loop_off();
  test_seek_after_loop();
  test_seek_to_end();
  test_mute_solo();
  test_finished();
  test_pattern_loop_at_end();
  test_pause();
  test_swap();
  test_volume();
  test_no_allocation();
  test_device_failure();
  test_render_failure();
  test_no_allocation_device_failure();
  test_allocation_at_wrap();
  test_state_survives_stall();
  test_seeks_survive_stall();
  return check::report();
}
