// TEMPORARY minimal player app (issue 0.8); 1.3 deletes it. See minimal_app.hpp.

#include "minimal_app.hpp"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include "core/cli_args.hpp"
#include "core/loaded_song.hpp"
#include "core/player.hpp"
#include "core/session.hpp"

namespace modconductor {
namespace {

using namespace std::chrono_literals;

constexpr auto kTick = 66ms;  // about 15 frames per second

// Terminal-safe text: invalid UTF-8 becomes '?', control characters spaces.
std::string safe(std::string_view s) { return clean_title(sanitize_utf8(s)); }

std::string pad2(int v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02d", v);
  return buf;
}

std::string hex2(int v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02X", v < 0 ? 0 : v);
  return buf;
}

// m:ss, as the Conductor header (fmtTime in the reference JS).
std::string fmt_time(double s) {
  if (!std::isfinite(s) || s < 0) s = 0;
  const long t = static_cast<long>(std::floor(s));
  char buf[32];
  std::snprintf(buf, sizeof buf, "%ld:%02ld", t / 60, t % 60);
  return buf;
}

std::string upper(std::string s) {
  for (char& c : s) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return s;
}

class MinimalApp {
 public:
  MinimalApp(Player& player, Session& session) : player_(player), session_(session) {}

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

  // One frame tick: poll the loader, take this frame's snapshot, auto-advance.
  void tick() {
    poll();
    snap_ = player_.snapshot(PlayerClock::now());
    // While a load is in flight the snapshot still describes the old song, but
    // Session already points at the track being loaded: advancing now would
    // step past that track. The swapped-in song brings a new generation.
    if (snap_.finished && !future_.valid()) {
      if (auto id = session_.on_finished(snap_.song_generation)) request(*id);
    }
  }

  void next() {
    if (auto id = session_.next()) request(*id);
  }

  void set_quit(std::function<void()> quit) { quit_ = std::move(quit); }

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

  const MinimalAppResult& result() const { return result_; }

  ftxui::Element render() const {
    using namespace ftxui;
    const std::shared_ptr<const SongInfo> info = player_.song();
    const Track* shown = shown_ ? session_.track(*shown_) : nullptr;
    std::vector<Element> lines;

    std::string title = info ? safe(info->title) : std::string();
    if (title.empty() && shown) title = safe(shown->title);
    if (title.empty()) title = info ? "(untitled)" : "(no song)";
    lines.push_back(text(title) | bold);

    // SongInfo first; where a field is empty (until 0.4 fills SongInfo), fall
    // back to the scan's Track metadata (static, read before the UI started).
    std::string artist = info ? safe(info->artist) : std::string();
    if (artist.empty() && shown) artist = safe(shown->artist);
    std::string type = info ? safe(info->type) : std::string();
    if (type.empty() && shown) type = safe(shown->type);
    int nch = info ? info->nch : 0;
    if (nch <= 0 && shown) nch = shown->nch;
    double total = info ? info->duration_s : 0.0;
    if (!(total > 0) && shown) total = shown->duration_s;
    const int norders = info ? info->norders : 0;

    std::string meta;
    if (info || shown) {
      if (!artist.empty()) meta += artist + " · ";
      meta += (type.empty() ? std::string("?") : upper(type)) + " · " + std::to_string(nch) + " ch";
    }
    lines.push_back(text(meta));

    const std::string nord = norders > 0 ? pad2(norders) : std::string("--");
    std::string pos;
    if (snap_.has_song && snap_.has_frame) {
      pos = "ord " + pad2(snap_.frame.order + 1) + "/" + nord + "  row " + hex2(snap_.frame.row);
    } else {
      pos = "ord --/" + nord + "  row --";
    }
    pos += "   " + fmt_time(snap_.has_frame ? snap_.frame.pos_s : 0.0) + " / " +
           (total > 0 && std::isfinite(total) ? fmt_time(total) : std::string("··:··"));
    lines.push_back(text(pos));

    std::string status;
    const auto& list = session_.playlist();
    std::size_t index = 0;
    if (shown_) {
      for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i] == *shown_) index = i + 1;
      }
    }
    status = "track " + (index ? std::to_string(index) : std::string("-")) + "/" +
             std::to_string(list.size());
    if (snap_.paused) status += "  paused";
    if (future_.valid()) {
      const Track* t = session_.track(queued_ ? *queued_ : loading_);
      status += "  loading " + (t ? safe(t->path.filename().string()) : std::string()) + "...";
    }
    if (snap_.error) status += "  audio output failed";
    lines.push_back(text(status));

    if (!message_.empty()) lines.push_back(text(message_) | dim);
    lines.push_back(text("space pause · n next · q quit") | dim);
    return vbox(std::move(lines));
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
    if (queued_) {  // superseded by n / auto-advance while loading
      const TrackId id = *queued_;
      queued_.reset();
      song.reset();
      start(id);
      return;
    }
    if (song) {
      player_.swap(std::move(song));  // the old song is freed here, on the main thread
      shown_ = loading_;
      failures_ = 0;
      message_.clear();
      return;
    }
    ++failures_;
    const Track* t = session_.track(loading_);
    const std::string what = (t ? safe(t->path.filename().string()) : std::string("?")) + ": " +
                             safe(err.empty() ? std::string("cannot load") : err);
    message_ = "skipped " + what;
    if (failures_ >= session_.playlist().size()) {
      result_.exit_code = 1;
      result_.error = "modconductor: no playable modules: every track failed to load (last: " + what + ")";
      if (quit_) quit_();
      return;
    }
    next();
  }

  Player& player_;
  Session& session_;
  std::future<std::unique_ptr<LoadedSong>> future_;
  TrackId loading_ = 0;
  std::optional<TrackId> queued_;
  std::optional<TrackId> shown_;  // the track whose song is swapped in
  std::size_t failures_ = 0;      // consecutive load failures
  Snapshot snap_;
  std::string message_;
  MinimalAppResult result_;
  std::function<void()> quit_;
};

// Posts Event::Custom about every kTick from its own thread.
//
// ScreenInteractive::Post reads its task sender without a lock, and the main
// thread replaces it in Install() and resets it in ExitNow(). So the timer is
// started only from inside the loop (after Install) and stopped on the main
// thread before the app asks FTXUI to exit.
class Ticker {
 public:
  explicit Ticker(ftxui::ScreenInteractive& screen) : screen_(screen) {}

  void start() {
    if (thread_.joinable()) return;
    thread_ = std::jthread([this](std::stop_token st) {
      std::mutex m;
      std::condition_variable_any cv;
      while (!st.stop_requested()) {
        std::unique_lock lock(m);
        if (cv.wait_for(lock, st, kTick, [] { return false; })) break;
        if (st.stop_requested()) break;
        screen_.PostEvent(ftxui::Event::Custom);
      }
    });
  }

  // Called on the main thread; once it returns, no PostEvent is in progress.
  void stop() {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
    stopped_ = true;
  }

  bool stopped() const { return stopped_; }

 private:
  ftxui::ScreenInteractive& screen_;
  std::jthread thread_;
  bool stopped_ = false;
};

}  // namespace

MinimalAppResult run_minimal_app(Player& player, Session& session, TrackId first) {
  using namespace ftxui;
  MinimalApp app(player, session);
  auto screen = ScreenInteractive::FitComponent();
  Ticker ticker(screen);
  auto quit = screen.ExitLoopClosure();
  app.set_quit([&] {
    ticker.stop();
    quit();
  });

  auto renderer = Renderer([&] {
    // Draw runs inside the loop, after Install has set up FTXUI's task sender.
    if (!ticker.stopped()) ticker.start();
    return app.render();
  });
  auto component = CatchEvent(renderer, [&](const Event& e) {
    if (e == Event::Custom) {
      app.tick();
      return true;
    }
    if (e == Event::Character(' ')) {
      player.toggle_pause();
      return true;
    }
    if (e == Event::Character('n')) {
      app.next();
      return true;
    }
    if (e == Event::Character('q')) {
      ticker.stop();
      screen.Exit();
      return true;
    }
    if (e == Event::CtrlC) {
      ticker.stop();
      return false;  // unhandled: FTXUI exits as usual
    }
    return false;
  });

  app.request(first);

  screen.Loop(component);  // restores the terminal on q and on Ctrl+C

  ticker.stop();
  app.stop_loader();
  return app.result();
}

}  // namespace modconductor
