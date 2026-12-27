// ConductorApp: frame loop, song loading, Commands over Player/Session, and
// the FTXUI terminal I/O. See app.hpp.

#include "ui/app.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>

#include "core/cli_args.hpp"
#include "core/loaded_song.hpp"
#include "core/player.hpp"
#include "core/quit_signals.hpp"
#include "core/search.hpp"
#include "core/session.hpp"
#include "core/settings.hpp"
#include "mpris/mpris_server.hpp"
#include "ui/cell_grid.hpp"
#include "ui/frame.hpp"
#include "ui/frame_model.hpp"
#include "ui/grid_node.hpp"
#include "ui/input.hpp"
#include "ui/layout.hpp"
#include "ui/live_tracker.hpp"
#include "ui/panel.hpp"

namespace modconductor::ui {
namespace {

using namespace std::chrono_literals;

constexpr auto kTick = 50ms;  // ~20 frames per second
constexpr auto kPoll = 10ms;  // input latency bound of the main loop
constexpr const char* kHideEmptyKey = "instruments.hide_empty";

// Position changes beyond these, frame to frame, are jumps rather than playback.
constexpr double kBackwardJumpS = 0.05;
constexpr double kForwardJumpS = 0.5;  // on top of the time that passed
// Further than any song is long: Player::seek_seconds clamps it to the start.
constexpr double kRewindS = 1e12;

std::int64_t toUs(double seconds) {
  return std::isfinite(seconds) && seconds > 0 ? static_cast<std::int64_t>(seconds * 1e6) : 0;
}

}  // namespace

void applyMprisCommand(const MprisCommand& c, MprisPlayer& player, Session& session, Commands& cmd) {
  using Type = MprisCommand::Type;
  const auto setPaused = [&](bool on) {
    if (!player.has_song || player.paused == on) return;
    cmd.togglePause();
    player.paused = on;
  };
  switch (c.type) {
    case Type::Next:
    case Type::Previous:
      if (session.playlist().size() > 1) {
        if (const auto id = c.type == Type::Next ? session.next() : session.prev()) cmd.play(*id);
      }
      break;
    case Type::SetPaused: setPaused(c.flag); break;
    case Type::PlayPause: setPaused(!player.paused); break;
    case Type::Stop:
      if (!player.has_song) break;
      setPaused(true);
      cmd.seekSeconds(-kRewindS);
      break;
    case Type::SeekRel:
      if (player.has_song) cmd.seekSeconds(static_cast<double>(c.us) / 1e6);
      break;
    case Type::SeekAbs:
      if (!player.has_song || c.generation != player.generation || c.us < 0 || c.us > player.length_us) break;
      // Commands only seeks relative to the decoder, which runs ahead of the
      // position heard: rewind first, so the second seek is exact.
      cmd.seekSeconds(-kRewindS);
      if (c.us > 0) cmd.seekSeconds(static_cast<double>(c.us) / 1e6);
      break;
    case Type::SetLoop:
      if (player.loop == c.flag) break;
      cmd.toggleLoop();
      player.loop = c.flag;
      break;
    case Type::SetVolume:
      if (std::isfinite(c.value)) cmd.setVolume(static_cast<float>(std::clamp(c.value, 0.0, 1.0)));
      break;
    case Type::Quit: cmd.quit(); break;
  }
}

MprisState MprisStateBuilder::update(const FrameModel& m) {
  const Snapshot& snap = m.snap;
  MprisState s;
  s.has_song = snap.has_song;
  s.status = !snap.has_song ? MprisStatus::Stopped : snap.paused ? MprisStatus::Paused : MprisStatus::Playing;
  s.loop_track = m.loop;
  s.volume = static_cast<double>(m.volume);
  s.can_go = m.session.playlist().size() > 1;
  s.generation = snap.song_generation;

  if (snap.song_generation != generation_) {
    generation_ = snap.song_generation;
    have_position_ = false;
    seek_heard_at_.reset();
  }

  if (snap.has_song) {
    // The swapped-in song's file: during a load the session is already ahead.
    const auto id = m.shown ? m.shown : m.session.playing();
    const Track* t = id ? m.session.track(*id) : nullptr;
    const auto text = [](const std::string& raw) { return clean_title(sanitize_utf8(raw)); };
    if (m.song) {
      s.title = text(m.song->title);
      s.artist = text(m.song->artist);
      s.length_us = toUs(m.song->duration_s);
    }
    if (t) {
      if (s.title.empty()) s.title = text(t->title);
      if (s.artist.empty()) s.artist = text(t->artist);
      s.url = mpris_file_url(t->path.string());
    }
  }

  // A seek is logged as a discontinuity row, heard up to one buffer before the
  // Frame that carries the new position: wait for that Frame.
  if (have_position_) {
    for (const RowEvent& r : snap.rows) {
      if (r.discontinuity && r.generation == generation_) seek_heard_at_ = r.heard_at;
    }
  }
  if (snap.has_song && snap.has_frame) {
    const double pos = snap.frame.pos_s;
    if (have_position_) {
      const double moved = pos - position_s_;
      const double passed = std::chrono::duration<double>(m.now - at_).count();
      bool jumped = moved < -kBackwardJumpS || moved > passed + kForwardJumpS;
      if (seek_heard_at_ && snap.frame.heard_at >= *seek_heard_at_) {
        jumped = true;
        seek_heard_at_.reset();
      }
      if (jumped) ++seek_serial_;
    }
    have_position_ = true;
    position_s_ = pos;
    at_ = m.now;
    s.position_us = toUs(pos);
    if (s.length_us > 0) s.position_us = std::min(s.position_us, s.length_us);
  }
  s.seek_serial = seek_serial_;
  return s;
}

namespace {

class App final : public Commands {
 public:
  App(Player& player, Session& session) : player_(player), session_(session) {
    model_.session = SessionView(&session_);
    layout_.hits.reserve(64);
    layout_.hints.reserve(32);
  }

  void set_quit(std::function<void()> quit) { quit_ = std::move(quit); }
  void set_mpris(MprisServer* mpris) { mpris_ = mpris; }
  const AppResult& result() const { return result_; }
  UiState& ui() { return model_.ui; }
  const Session& session() const { return session_; }

  // Asks for `id` to be played: starts loading it, or queues it behind the
  // load in flight (whose result is then dropped).
  void request(TrackId id) {
    session_.set_playing(id);
    if (future_.valid()) {
      queued_ = id;
      return;
    }
    start(id);
  }

  // Joins the load in flight (its song, if any, is freed here, off the audio thread).
  void stop_loader() {
    if (future_.valid()) {
      future_.wait();
      try {
        (void)future_.get();
      } catch (const std::exception&) {
      }
    }
    queued_.reset();
  }

  // Frame steps 1-4: one snapshot, song + art, auto-advance, live tracking.
  void tick() {
    drainMpris();
    poll();
    model_.now = PlayerClock::now();
    model_.snap = player_.snapshot(model_.now);  // exactly one per frame
    resetCursorOnNewSong(model_.ui, model_.snap.song_generation, cursor_gen_);
    model_.song = player_.song();
    model_.art = player_.art();
    // While a load is in flight the snapshot still describes the old song, but
    // Session already points at the track being loaded: advancing now would
    // step past it. The swapped-in song brings a new generation.
    if (model_.snap.finished && !future_.valid()) {
      if (auto id = session_.on_finished(model_.snap.song_generation)) request(*id);
    }
    tracker_.update(model_.snap, model_.song, model_.now);
    model_.live = &tracker_;
    model_.volume = player_.volume();
    model_.loop = player_.loop();
    if (mpris_) mpris_->publish(mpris_state_.update(model_));
    dirty_ = true;
  }

  // Frame steps 5-6: layout and drawFrame, only when something changed.
  const CellGrid& frame(int w, int h) {
    if (w != cols_ || h != rows_) {
      cols_ = w;
      rows_ = h;
      dirty_ = true;
    }
    if (dirty_) {
      model_.layout = computeLayout(w, h, frameMapRows(model_.song.get(), model_.ui.map_expand));
      enforceFocus(model_.ui, model_.layout);
      if (grid_.width() != w || grid_.height() != h) grid_.resize(w, h);
      drawFrame(grid_, model_, layout_, panels_);
      dirty_ = false;
    }
    return grid_;
  }

  bool onEvent(const ftxui::Event& e) {
    if (e == ftxui::Event::Custom) {
      tick();
      return true;
    }
    InputContext ctx{model_, layout_, model_.ui, *this, panels_};
    MouseEvent me;
    if (translateMouse(e, me)) {
      if (input_.mouse(me, PlayerClock::now(), ctx)) dirty_ = true;
      return true;
    }
    const KeyEvent k = translateKey(e);
    if (k.key == KeyEvent::Key::None) return false;
    if (input_.key(k, ctx)) dirty_ = true;
    return true;
  }

  // --- Commands ----------------------------------------------------------------
  void togglePause() override { player_.toggle_pause(); }
  void seekOrder(int order) override { player_.seek_order(order); }
  void seekSeconds(double delta_s) override { player_.seek_seconds(delta_s); }
  void setVolume(float v) override {
    player_.set_volume(v);
    model_.volume = player_.volume();
  }
  void toggleLoop() override {
    const bool on = !player_.loop();
    player_.set_loop(on);
    session_.set_mode(on ? PlayMode::LoopSong : PlayMode::NextWrap);
    model_.loop = on;
  }
  void play(TrackId id) override { request(id); }
  void toggleFav(TrackId id) override { session_.toggle_fav(id); }
  void remove(TrackId id) override { session_.remove(id); }
  void undo() override { session_.undo(); }
  void setMute(int ch, bool on) override {
    player_.set_mute(ch, on);
    refreshMute();
  }
  void solo(const std::vector<int>& chs) override {
    player_.solo(chs);
    refreshMute();
  }
  // Keeps the frame's mute mask current so a second key press before the next tick sees the change.
  void refreshMute() {
    for (int ch = 0; ch < kMaxChannels; ++ch) model_.snap.mute[static_cast<std::size_t>(ch)] = player_.muted(ch);
  }
  void setFilter(std::string_view query) override {
    if (query.empty()) session_.set_filter(nullptr);
    else session_.set_filter(make_filter(query, session_.tracks()));
  }
  void setTab(PlaylistTab tab) override { session_.set_tab(tab); }
  void quit() override {
    if (quit_) quit_();
  }

 private:
  void drainMpris() {
    if (!mpris_) return;
    const std::vector<MprisCommand> commands = mpris_->take_commands();
    if (commands.empty()) return;
    const auto song = player_.song();
    MprisPlayer state{song != nullptr, player_.paused(), player_.loop(), player_.song_generation(),
                      song ? toUs(song->duration_s) : 0};
    for (const MprisCommand& c : commands) applyMprisCommand(c, state, session_, *this);
  }

  void start(TrackId id) {
    const Track* t = session_.track(id);
    loading_ = id;
    std::string path = t ? t->path.string() : std::string();
    future_ = std::async(std::launch::async, [path = std::move(path)] { return LoadedSong::open(path); });
  }

  void poll() {
    if (!future_.valid() || future_.wait_for(0s) != std::future_status::ready) return;
    std::unique_ptr<LoadedSong> song;
    std::string err;
    try {
      song = future_.get();
    } catch (const std::exception& e) {
      err = e.what();
    }
    if (queued_) {  // superseded while loading
      const TrackId id = *queued_;
      queued_.reset();
      song.reset();
      start(id);
      return;
    }
    if (song) {
      player_.swap(std::move(song));  // the old song is freed here, on the main thread
      model_.shown = loading_;
      failures_ = 0;
      return;
    }
    ++failures_;
    if (failures_ >= session_.playlist().size()) {
      const Track* t = session_.track(loading_);
      const std::string what = (t ? sanitize_utf8(t->path.filename().string()) : std::string("?")) + ": " +
                               sanitize_utf8(err.empty() ? std::string("cannot load") : err);
      result_.exit_code = 1;
      result_.error = "modconductor: no playable modules: every track failed to load (last: " + what + ")";
      if (quit_) quit_();
      return;
    }
    if (auto id = session_.next()) request(*id);
  }

  Player& player_;
  Session& session_;

  FrameModel model_;
  LiveTracker tracker_;
  std::uint64_t cursor_gen_ = 0;
  FrameLayout layout_;
  CellGrid grid_;
  Panels panels_;
  InputDispatcher input_;
  bool dirty_ = true;
  int cols_ = -1, rows_ = -1;

  std::future<std::unique_ptr<LoadedSong>> future_;
  TrackId loading_ = 0;
  std::optional<TrackId> queued_;
  std::size_t failures_ = 0;  // consecutive load failures

  MprisServer* mpris_ = nullptr;
  MprisStateBuilder mpris_state_;

  AppResult result_;
  std::function<void()> quit_;
};

}  // namespace

AppResult ConductorApp::run(Player& player, Session& session, Settings& settings, TrackId first,
                            MprisServer* mpris) {
  App app(player, session);
  auto screen = ftxui::ScreenInteractive::Fullscreen();
  screen.TrackMouse(true);
  app.set_quit(screen.ExitLoopClosure());

  // One GridNode, built once: the only element on screen.
  ftxui::Element grid = gridElement([&app](int w, int h) -> const CellGrid& { return app.frame(w, h); });
  auto renderer = ftxui::Renderer([grid] { return grid; });
  auto component = ftxui::CatchEvent(renderer, [&app](const ftxui::Event& e) { return app.onEvent(e); });

  app.ui().inst_hide_empty = settings.get(kHideEmptyKey).value_or("0") == "1";
  app.request(first);
  app.tick();
  app.set_mpris(mpris);  // after the first tick: a Quit needs the loop

  {
    ftxui::Loop loop(&screen, component);  // restores the terminal when it goes out of scope
    QuitSignals quit_signals;               // after the Loop: destroyed (restored) first
    SettingsAutosave autosave(settings);
    auto next_tick = std::chrono::steady_clock::now();
    while (!loop.HasQuitted()) {
      quit_signals.poll(screen.ExitLoopClosure());
      const auto now = std::chrono::steady_clock::now();
      // Debounced save: UI thread only, a non-blocking lock attempt, no work
      // unless something changed. Never on the audio thread.
      autosave.tick(now, player.volume(), app.ui().inst_hide_empty, app.session().fav_revision(),
                    [&app] { return app.session().favourite_paths(); });
      if (now >= next_tick) {
        screen.PostEvent(ftxui::Event::Custom);
        next_tick += kTick;
        if (next_tick < now) next_tick = now + kTick;  // fell behind: do not burst
      }
      loop.RunOnce();
      std::this_thread::sleep_for(kPoll);
    }
  }

  IgnoreQuitSignals keep_alive;  // a late HUP/TERM must not kill the final save
  app.stop_loader();
  AppResult result = app.result();
  settings.set_volume(player.volume());
  settings.set_favorites(session.favourite_paths());
  if (app.ui().inst_hide_empty != (settings.get(kHideEmptyKey).value_or("0") == "1"))
    settings.set(kHideEmptyKey, app.ui().inst_hide_empty ? "1" : "0");
  result.settings_saved = settings.save();
  return result;
}

}  // namespace modconductor::ui
