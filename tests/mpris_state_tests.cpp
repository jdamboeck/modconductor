// MPRIS without D-Bus: the mapping from a frame's model to MprisState, the
// translation of MprisCommands into Commands calls, and the string helpers.

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <unistd.h>

#include "core/audio_output.hpp"
#include "core/cli_args.hpp"
#include "core/loaded_song.hpp"
#include "core/player.hpp"
#include "mpris_fakes.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"
#include "ui/app.hpp"
#include "ui/frame_model.hpp"

using namespace modconductor;
using namespace modconductor::ui;
using Type = MprisCommand::Type;
using Calls = std::vector<std::string>;

namespace {

MprisCommand command(Type type, bool flag = false, std::int64_t us = 0, double value = 0, std::uint64_t gen = 0) {
  MprisCommand c;
  c.type = type;
  c.flag = flag;
  c.us = us;
  c.value = value;
  c.generation = gen;
  return c;
}

void test_commands() {
  Session session(mpris_test::tracks(3));
  session.set_playing(session.playlist()[0]);
  mpris_test::FakeCommands cmd;
  const MprisPlayer playing{true, false, false, 7, 60'000'000};
  MprisPlayer p = playing;
  const auto run = [&](const MprisCommand& c) {
    cmd.calls.clear();
    applyMprisCommand(c, p, session, cmd);
    return cmd.calls;
  };

  CHECK(run(command(Type::SetPaused, false)) == Calls{});  // Play while playing
  CHECK(run(command(Type::SetPaused, true)) == Calls{"togglePause"});
  CHECK(run(command(Type::SetPaused, true)) == Calls{});  // sees the first Pause
  CHECK(run(command(Type::PlayPause)) == Calls{"togglePause"});
  CHECK(!p.paused);

  CHECK((run(command(Type::Stop)) == Calls{"togglePause", "seek -1e+12"}));
  CHECK(run(command(Type::Stop)) == Calls{"seek -1e+12"});

  CHECK(run(command(Type::SeekRel, false, -5'000'000)) == Calls{"seek -5"});
  CHECK((run(command(Type::SeekAbs, false, 12'000'000, 0, 7)) == Calls{"seek -1e+12", "seek 12"}));
  CHECK(run(command(Type::SeekAbs, false, 0, 0, 7)) == Calls{"seek -1e+12"});
  CHECK(run(command(Type::SeekAbs, false, 1'000'000, 0, 6)) == Calls{});  // another track
  CHECK(run(command(Type::SeekAbs, false, -1, 0, 7)) == Calls{});
  CHECK(run(command(Type::SeekAbs, false, 60'000'001, 0, 7)) == Calls{});

  CHECK(run(command(Type::SetLoop, false)) == Calls{});
  CHECK(run(command(Type::SetLoop, true)) == Calls{"toggleLoop"});
  CHECK(run(command(Type::SetLoop, true)) == Calls{});

  CHECK(run(command(Type::SetVolume, false, 0, 0.5)) == Calls{"volume 0.5"});
  CHECK(run(command(Type::SetVolume, false, 0, 7.0)) == Calls{"volume 1"});
  CHECK(run(command(Type::SetVolume, false, 0, -1.0)) == Calls{"volume 0"});

  const auto id = [&](int i) { return "play " + std::to_string(session.playlist()[static_cast<std::size_t>(i)]); };
  CHECK(run(command(Type::Next)) == Calls{id(1)});
  CHECK(run(command(Type::Previous)) == Calls{id(0)});
  CHECK(run(command(Type::Previous)) == Calls{id(2)});  // wraps, as the app does
  CHECK(run(command(Type::Quit)) == Calls{"quit"});

  // Nothing loaded: only the playlist, loop, volume and quit still act.
  p = MprisPlayer{};
  CHECK(run(command(Type::PlayPause)) == Calls{});
  CHECK(run(command(Type::SetPaused, true)) == Calls{});
  CHECK(run(command(Type::Stop)) == Calls{});
  CHECK(run(command(Type::SeekRel, false, 1'000'000)) == Calls{});
  CHECK(run(command(Type::SeekAbs, false, 0)) == Calls{});

  Session one(mpris_test::tracks(1));
  cmd.calls.clear();
  applyMprisCommand(command(Type::Next), p, one, cmd);
  applyMprisCommand(command(Type::Previous), p, one, cmd);
  CHECK(cmd.calls == Calls{});
}

void test_mapping() {
  Session session(mpris_test::tracks(2));
  const TrackId first = session.playlist()[0];
  session.set_playing(first);
  MprisStateBuilder builder;
  FrameModel m;
  m.session = SessionView(&session);
  m.volume = 0.5f;

  MprisState s = builder.update(m);
  CHECK(s.status == MprisStatus::Stopped);
  CHECK(!s.has_song);
  CHECK(s.can_go);
  CHECK(s.title.empty() && s.url.empty());

  auto info = std::make_shared<SongInfo>();
  info->title = "Song \x01title\xff";
  info->duration_s = 100.0;
  m.song = info;
  m.shown = first;
  m.snap.has_song = true;
  m.snap.song_generation = 1;
  m.loop = true;
  s = builder.update(m);
  CHECK(s.status == MprisStatus::Playing);
  CHECK(s.loop_track);
  CHECK_EQ(s.volume, 0.5);
  CHECK_EQ(s.generation, 1u);
  CHECK_EQ(s.title, std::string("Song  title?"));
  CHECK(s.artist.empty());
  CHECK_EQ(s.url, mpris_file_url(session.track(first)->path.string()));
  CHECK_EQ(s.length_us, 100'000'000);
  CHECK_EQ(s.position_us, 0);

  info->title = "bad \xEF\xBF\xBE title";
  CHECK_EQ(builder.update(m).title, std::string("bad ? title"));

  info->title.clear();
  info->artist = "someone";
  s = builder.update(m);
  CHECK_EQ(s.title, session.track(first)->title);  // the Track title
  CHECK_EQ(s.artist, std::string("someone"));
  m.snap.paused = true;
  CHECK(builder.update(m).status == MprisStatus::Paused);
  m.snap.paused = false;

  // --- position and Seeked ---
  const TimePoint t0{std::chrono::seconds(100)};
  const auto at = [&](int ms) { return t0 + std::chrono::milliseconds(ms); };
  const auto frame = [&](int ms, double pos) {
    m.now = at(ms);
    m.snap.has_frame = true;
    m.snap.frame.generation = m.snap.song_generation;
    m.snap.frame.pos_s = pos;
    m.snap.frame.heard_at = at(ms);
    const MprisState out = builder.update(m);
    m.snap.rows.clear();
    return out;
  };
  s = frame(0, 10.0);
  CHECK_EQ(s.position_us, 10'000'000);
  const std::uint64_t base = s.seek_serial;
  CHECK_EQ(frame(50, 10.05).seek_serial, base);    // playing
  CHECK_EQ(frame(1050, 11.05).seek_serial, base);  // a late tick
  CHECK_EQ(frame(1100, 40.0).seek_serial, base + 1);  // forward jump
  CHECK_EQ(frame(1150, 2.0).seek_serial, base + 2);   // backward: a loop wrap
  CHECK_EQ(frame(9000, 2.0).seek_serial, base + 2);   // frozen (device lost) is no jump

  // A small seek: its discontinuity row can be heard before the Frame with the
  // new position, and is dated at or just before the previous Frame's heard_at.
  // Only that new Frame (the next seek count) reports it, with the new position.
  for (const int row_ms : {8998, 9000, 9002}) {
    RowEvent r;
    r.generation = m.snap.song_generation;
    r.discontinuity = true;
    r.heard_at = at(row_ms);
    m.snap.rows = {r};
    m.now = at(9040);
    m.snap.frame.heard_at = at(9000);
    CHECK_EQ(builder.update(m).seek_serial, base + 2);
  }
  m.snap.rows.clear();
  m.snap.frame.seeks = 1;
  s = frame(9050, 2.3);
  CHECK_EQ(s.seek_serial, base + 3);
  CHECK_EQ(s.position_us, 2'300'000);
  CHECK_EQ(frame(9100, 2.35).seek_serial, base + 3);
  m.snap.frame.seeks = 2;  // counted and visible in the position: one Seeked
  CHECK_EQ(frame(9150, 30.0).seek_serial, base + 4);

  CHECK_EQ(frame(200000, 150.0).position_us, 100'000'000);  // clamped to the length

  // A new song: no Seeked for the change of position.
  const std::uint64_t before = frame(200050, 100.0).seek_serial;
  m.snap.song_generation = 2;
  CHECK_EQ(frame(200100, 0.0).seek_serial, before);

  info->duration_s = 0;  // unknown
  CHECK_EQ(frame(200150, 100.0).length_us, 0);
}

// The real Player: every small seek is reported once, with the new position.
void test_player_seeks() {
  test::ModuleSpec spec;
  spec.orders = {0};
  spec.patterns.resize(1);
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / ("mpris-seek-" + std::to_string(::getpid()) + ".mod");
  test::write_file(path, test::make_module(spec));

  std::int64_t clock_us = 0;
  auto output = std::make_unique<ManualAudioOutput>(0.1);
  ManualAudioOutput& out = *output;
  std::atomic<std::int64_t> clock{0};  // read by the audio thread
  PlayerOptions options;
  options.clock = [&clock] { return TimePoint{} + std::chrono::microseconds(clock.load()); };
  Player player(std::move(output), std::move(options));
  player.swap(LoadedSong::open(path.string()));
  std::filesystem::remove(path);

  Session session(mpris_test::tracks(1));
  MprisStateBuilder builder;
  FrameModel m;
  m.session = SessionView(&session);
  const auto tick = [&] {
    out.step(1);
    clock_us += 21'333;
    clock = clock_us;
    m.now = TimePoint{} + std::chrono::microseconds(clock_us);
    m.snap = player.snapshot(m.now);
    return builder.update(m);
  };
  MprisState s;
  for (int i = 0; i < 100; ++i) s = tick();
  REQUIRE(m.snap.has_frame);
  for (const bool paused : {false, true}) {
    if (paused) player.toggle_pause();
    for (int i = 0; i < 20; ++i) s = tick();
    const std::uint64_t before = s.seek_serial;
    const std::int64_t from = s.position_us;
    player.seek_seconds(0.3);
    int reports = 0;
    std::int64_t reported = 0;
    std::uint64_t serial = before;
    for (int i = 0; i < 20; ++i) {
      s = tick();
      if (s.seek_serial != serial) {
        ++reports;
        reported = s.position_us;
        serial = s.seek_serial;
      }
    }
    CHECK_EQ(reports, 1);
    CHECK(reported > from + 250'000);
  }
}

void test_strings_and_cli() {
  CHECK_EQ(mpris_file_url("/tmp/a b/#1%\xc3\xa9.xm"), std::string("file:///tmp/a%20b/%231%25%C3%A9.xm"));
  CHECK_EQ(mpris_text("a\xEF\xBF\xBE" "b\xEF\xB7\x90\xF4\x8F\xBF\xBF"), std::string("a?b??"));
  CHECK_EQ(mpris_text("\xC3\xA9 \xEF\xBF\xBD \xF0\x9F\x8E\xB5"), std::string("\xC3\xA9 \xEF\xBF\xBD \xF0\x9F\x8E\xB5"));
  CHECK_EQ(mpris_track_path(12), std::string("/org/modconductor/track/12"));
  CHECK(mpris_track_generation("/org/modconductor/track/12") == 12u);
  CHECK(!mpris_track_generation("/org/modconductor/track/"));
  CHECK(!mpris_track_generation("/org/modconductor/track/1x"));
  CHECK(!mpris_track_generation("/org/mpris/MediaPlayer2/TrackList/NoTrack"));

  const std::string_view off[] = {"--no-mpris", "dir"};
  CHECK(!parse_cli_args(off).mpris);
  CHECK(parse_cli_args(off).action == CliAction::Run);
  const std::string_view on[] = {"dir"};
  CHECK(parse_cli_args(on).mpris);
  CHECK(cli_usage().find("--no-mpris") != std::string::npos);
}

}  // namespace

int main() {
  test_commands();
  test_mapping();
  test_player_seeks();
  test_strings_and_cli();
  return check::report();
}
