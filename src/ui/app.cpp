// ConductorApp: frame loop, song loading, Commands over Player/Session, and
// the FTXUI terminal I/O. See app.hpp.

#include "ui/app.hpp"

#include <array>
#include <atomic>
#include <chrono>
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
#include "core/search.hpp"
#include "core/session.hpp"
#include "core/settings.hpp"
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

// Termination signals -> normal quit path.
//
// FTXUI v6.1.9 installs handlers for SIGTERM/SIGINT/... when the Loop starts
// (it counts them in an atomic and calls Exit() from its event loop, restoring
// the old handler on exit) but not for SIGHUP or SIGQUIT, which would kill the
// process with the terminal in raw mode and without our save. We therefore
// install our own handlers for SIGHUP, SIGTERM and SIGQUIT after FTXUI's
// (replacing its SIGTERM one) and restore the previous ones, FTXUI's, before
// the Loop is destroyed. The handler only stores the signal number in a
// lock-free atomic (async-signal-safe); the main loop polls it and calls the
// quit closure, so the terminal is restored by FTXUI and settings are saved by
// the code after the loop, exactly as for `q`. SIGINT stays with FTXUI: in raw
// mode Ctrl+C is a key event, and an external SIGINT already ends the loop.
std::atomic<int> g_quit_signal{0};

extern "C" void on_quit_signal(int sig) { g_quit_signal.store(sig, std::memory_order_relaxed); }

class QuitSignals {
 public:
  QuitSignals() {
    g_quit_signal.store(0);
    struct sigaction sa {};
    sa.sa_handler = on_quit_signal;
    sigemptyset(&sa.sa_mask);
    for (std::size_t i = 0; i < kSignals.size(); ++i) sigaction(kSignals[i], &sa, &old_[i]);
  }
  ~QuitSignals() {
    for (std::size_t i = 0; i < kSignals.size(); ++i) sigaction(kSignals[i], &old_[i], nullptr);
  }
  QuitSignals(const QuitSignals&) = delete;
  QuitSignals& operator=(const QuitSignals&) = delete;

  // The signal received since construction, or 0.
  static int pending() { return g_quit_signal.load(std::memory_order_relaxed); }

 private:
  static constexpr std::array<int, 3> kSignals = {SIGHUP, SIGTERM, SIGQUIT};
  std::array<struct sigaction, 3> old_{};
};

class App final : public Commands {
 public:
  App(Player& player, Session& session) : player_(player), session_(session) {
    model_.session = SessionView(&session_);
    layout_.hits.reserve(64);
    layout_.hints.reserve(32);
  }

  void set_quit(std::function<void()> quit) { quit_ = std::move(quit); }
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

  AppResult result_;
  std::function<void()> quit_;
};

}  // namespace

AppResult ConductorApp::run(Player& player, Session& session, Settings& settings, TrackId first) {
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

  {
    ftxui::Loop loop(&screen, component);  // restores the terminal when it goes out of scope
    QuitSignals quit_signals;               // after the Loop: destroyed (restored) first
    SettingsAutosave autosave(settings);
    bool quit_requested = false;
    auto next_tick = std::chrono::steady_clock::now();
    while (!loop.HasQuitted()) {
      if (!quit_requested && QuitSignals::pending() != 0) {
        quit_requested = true;
        screen.ExitLoopClosure()();
      }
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
