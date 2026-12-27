// The sd-bus side of MPRIS. Everything that touches the bus runs on the server
// thread; see mpris_server.hpp.

#include "mpris/mpris_server.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <systemd/sd-bus.h>

namespace modconductor {
namespace {

constexpr const char* kPath = "/org/mpris/MediaPlayer2";
constexpr const char* kRoot = "org.mpris.MediaPlayer2";
constexpr const char* kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr std::uint64_t kCallTimeoutUs = 2'000'000;  // for the name request
constexpr std::size_t kMaxQueued = 256;              // a client cannot grow the queue without end

using Type = MprisCommand::Type;

const char* status_name(MprisStatus s) {
  switch (s) {
    case MprisStatus::Playing: return "Playing";
    case MprisStatus::Paused: return "Paused";
    case MprisStatus::Stopped: break;
  }
  return "Stopped";
}

}  // namespace

struct MprisServer::Impl {
  enum class Phase { Idle, Starting, Ready, Failed };

  std::thread thread;
  int wake_fd = -1;
  std::atomic<bool> quit{false};

  // Shared with the owner, under `mutex`.
  mutable std::mutex mutex;
  std::condition_variable ready_cv;
  Phase phase = Phase::Idle;
  std::string error;
  MprisState shared;
  std::uint64_t version = 0;
  std::vector<MprisCommand> queue;

  // Server thread only.
  sd_bus* bus = nullptr;
  MprisState view;       // its copy of `shared`, read by the property getters
  MprisState announced;  // what the last signals described
  std::uint64_t seen_version = 0;
  bool registered = false;  // the bus name is ours
  int name_error = 0;       // the request for it failed (negative errno)

  void wake() const {
    const std::uint64_t one = 1;
    if (wake_fd >= 0 && ::write(wake_fd, &one, sizeof one) < 0) {
      // EAGAIN: the counter is full, so the thread is already due to wake.
    }
  }

  void push(const MprisCommand& c) {
    std::lock_guard<std::mutex> lk(mutex);
    if (queue.size() < kMaxQueued) queue.push_back(c);
  }

  void refresh() {
    std::lock_guard<std::mutex> lk(mutex);
    if (version == seen_version) return;
    view = shared;
    seen_version = version;
  }

  void set_phase(Phase p, std::string message = {}) {
    {
      std::lock_guard<std::mutex> lk(mutex);
      phase = p;
      if (!message.empty()) error = std::move(message);
    }
    ready_cv.notify_all();
  }

  // --- bus name ----------------------------------------------------------------

  static int on_name(sd_bus_message* m, void* data, sd_bus_error*) {
    auto& self = *static_cast<Impl*>(data);
    std::uint32_t result = 0;
    if (sd_bus_message_is_method_error(m, nullptr)) {
      self.name_error = -sd_bus_message_get_errno(m);
    } else if (const int r = sd_bus_message_read(m, "u", &result); r < 0) {
      self.name_error = r;
    } else if (result != 1 && result != 4) {  // neither primary nor already owner
      self.name_error = -EEXIST;
    } else {
      self.registered = true;
      self.set_phase(Phase::Ready);
    }
    return 1;
  }

  // --- methods -----------------------------------------------------------------

  static int reply(sd_bus_message* m) { return sd_bus_reply_method_return(m, nullptr); }

  static int on_method(sd_bus_message* m, void* data, sd_bus_error* err) {
    auto& self = *static_cast<Impl*>(data);
    const std::string_view name = sd_bus_message_get_member(m);
    MprisCommand c;
    if (name == "Next") {
      c.type = Type::Next;
    } else if (name == "Previous") {
      c.type = Type::Previous;
    } else if (name == "Play" || name == "Pause") {
      c.type = Type::SetPaused;
      c.flag = name == "Pause";
    } else if (name == "PlayPause") {
      c.type = Type::PlayPause;
    } else if (name == "Stop") {
      c.type = Type::Stop;
    } else if (name == "Quit") {
      c.type = Type::Quit;
    } else if (name == "Seek") {
      c.type = Type::SeekRel;
      std::int64_t us = 0;
      if (const int r = sd_bus_message_read(m, "x", &us); r < 0) return r;
      c.us = us;
    } else if (name == "SetPosition") {
      c.type = Type::SeekAbs;
      const char* path = nullptr;
      std::int64_t us = 0;
      if (const int r = sd_bus_message_read(m, "ox", &path, &us); r < 0) return r;
      const auto gen = mpris_track_generation(path);
      if (!gen) return reply(m);  // not one of our tracks
      c.generation = *gen;
      c.us = us;
    } else if (name == "OpenUri") {
      return sd_bus_error_set(err, SD_BUS_ERROR_NOT_SUPPORTED, "modconductor cannot open URIs");
    } else {
      return reply(m);  // Raise: CanRaise is false
    }
    self.push(c);
    return reply(m);
  }

  // --- properties --------------------------------------------------------------

  static int append_metadata(sd_bus_message* reply, const MprisState& s) {
    int r = sd_bus_message_open_container(reply, 'a', "{sv}");
    if (r < 0) return r;
    if (s.has_song) {
      r = sd_bus_message_append(reply, "{sv}", "mpris:trackid", "o", mpris_track_path(s.generation).c_str());
      if (r >= 0 && s.length_us > 0) r = sd_bus_message_append(reply, "{sv}", "mpris:length", "x", s.length_us);
      if (r >= 0 && !s.title.empty()) r = sd_bus_message_append(reply, "{sv}", "xesam:title", "s", s.title.c_str());
      if (r >= 0 && !s.artist.empty())
        r = sd_bus_message_append(reply, "{sv}", "xesam:artist", "as", 1, s.artist.c_str());
      if (r >= 0 && !s.url.empty()) r = sd_bus_message_append(reply, "{sv}", "xesam:url", "s", s.url.c_str());
      if (r < 0) return r;
    }
    return sd_bus_message_close_container(reply);
  }

  static int append_bool(sd_bus_message* reply, bool v) {
    const int i = v ? 1 : 0;
    return sd_bus_message_append(reply, "b", i);
  }

  static int get_property(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply, void* data,
                          sd_bus_error*) {
    const MprisState& s = static_cast<Impl*>(data)->view;
    const std::string_view p = property;
    if (p == "PlaybackStatus") return sd_bus_message_append(reply, "s", status_name(s.status));
    if (p == "LoopStatus") return sd_bus_message_append(reply, "s", s.loop_track ? "Track" : "Playlist");
    if (p == "Volume") return sd_bus_message_append(reply, "d", s.volume);
    if (p == "Position") return sd_bus_message_append(reply, "x", s.position_us);
    if (p == "Metadata") return append_metadata(reply, s);
    if (p == "Rate" || p == "MinimumRate" || p == "MaximumRate") return sd_bus_message_append(reply, "d", 1.0);
    if (p == "CanGoNext" || p == "CanGoPrevious") return append_bool(reply, s.can_go);
    if (p == "CanPlay" || p == "CanPause" || p == "CanSeek") return append_bool(reply, s.has_song);
    if (p == "CanControl" || p == "CanQuit") return append_bool(reply, true);
    if (p == "Identity") return sd_bus_message_append(reply, "s", "modconductor");
    if (p == "SupportedUriSchemes" || p == "SupportedMimeTypes") return sd_bus_message_append(reply, "as", 0);
    return append_bool(reply, false);  // Shuffle, CanRaise, HasTrackList, CanSetFullscreen
  }

  static int set_property(sd_bus*, const char*, const char*, const char* property, sd_bus_message* value, void* data,
                          sd_bus_error* err) {
    auto& self = *static_cast<Impl*>(data);
    const std::string_view p = property;
    MprisCommand c;
    if (p == "Volume") {
      double v = 0;
      if (const int r = sd_bus_message_read(value, "d", &v); r < 0) return r;
      if (!std::isfinite(v)) return 0;
      c.type = Type::SetVolume;
      c.value = v;
    } else if (p == "LoopStatus") {
      const char* v = nullptr;
      if (const int r = sd_bus_message_read(value, "s", &v); r < 0) return r;
      const std::string_view s = v;
      if (s != "None" && s != "Track" && s != "Playlist")
        return sd_bus_error_set(err, SD_BUS_ERROR_INVALID_ARGS, "unknown LoopStatus");
      c.type = Type::SetLoop;
      c.flag = s == "Track";  // None is Playlist: the playlist always wraps
    } else {
      // Shuffle: ignored, but the value has to be consumed.
      const int r = sd_bus_message_skip(value, "b");
      return r < 0 ? r : 0;
    }
    self.push(c);
    return 0;
  }

  // --- signals -----------------------------------------------------------------

  void announce() {
    const MprisState& a = announced;
    const MprisState& s = view;
    const char* names[10];
    std::size_t n = 0;
    if (s.status != a.status) names[n++] = "PlaybackStatus";
    if (s.loop_track != a.loop_track) names[n++] = "LoopStatus";
    if (s.volume != a.volume) names[n++] = "Volume";
    if (s.has_song != a.has_song || s.generation != a.generation || s.title != a.title || s.artist != a.artist ||
        s.url != a.url || s.length_us != a.length_us)
      names[n++] = "Metadata";
    if (s.can_go != a.can_go) {
      names[n++] = "CanGoNext";
      names[n++] = "CanGoPrevious";
    }
    if (s.has_song != a.has_song) {
      names[n++] = "CanPlay";
      names[n++] = "CanPause";
      names[n++] = "CanSeek";
    }
    if (n > 0) {
      names[n] = nullptr;
      sd_bus_emit_properties_changed_strv(bus, kPath, kPlayer, const_cast<char**>(names));
    }
    if (s.seek_serial != a.seek_serial) sd_bus_emit_signal(bus, kPath, kPlayer, "Seeked", "x", s.position_us);
    announced = view;
  }

  // --- thread ------------------------------------------------------------------

  int connect();
  int serve();

  void run() {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);  // signals belong to the UI thread

    int r = connect();
    if (r >= 0) r = serve();
    if (r < 0) {
      const char* what = registered ? "MPRIS stopped: session bus lost (" : "MPRIS disabled: no session bus (";
      set_phase(Phase::Failed, what + std::string(std::strerror(-r)) + ")");
    }
    // Not flush_close: a bus that stopped reading would block the flush, and
    // with it the join in stop().
    bus = sd_bus_close_unref(bus);
  }
};

namespace {

// A method without a reply value; in_sig and names are those of its arguments.
#define MC_METHOD(name, in_sig, names) \
  SD_BUS_METHOD_WITH_NAMES(name, in_sig, names, "", "", &MprisServer::Impl::on_method, SD_BUS_VTABLE_UNPRIVILEGED)
#define MC_PROPERTY(name, sig, flags) SD_BUS_PROPERTY(name, sig, &MprisServer::Impl::get_property, 0, flags)
#define MC_WRITABLE(name, sig, flags)                                                                       \
  SD_BUS_WRITABLE_PROPERTY(name, sig, &MprisServer::Impl::get_property, &MprisServer::Impl::set_property, 0, \
                           (flags) | SD_BUS_VTABLE_UNPRIVILEGED)

}  // namespace

int MprisServer::Impl::connect() {
  static const sd_bus_vtable root[] = {
      SD_BUS_VTABLE_START(0),
      MC_METHOD("Raise", "", ""),
      MC_METHOD("Quit", "", ""),
      MC_PROPERTY("CanQuit", "b", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("CanRaise", "b", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("CanSetFullscreen", "b", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("HasTrackList", "b", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("Identity", "s", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("SupportedUriSchemes", "as", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("SupportedMimeTypes", "as", SD_BUS_VTABLE_PROPERTY_CONST),
      SD_BUS_VTABLE_END,
  };
  static const sd_bus_vtable player[] = {
      SD_BUS_VTABLE_START(0),
      MC_METHOD("Next", "", ""),
      MC_METHOD("Previous", "", ""),
      MC_METHOD("Pause", "", ""),
      MC_METHOD("PlayPause", "", ""),
      MC_METHOD("Stop", "", ""),
      MC_METHOD("Play", "", ""),
      MC_METHOD("Seek", "x", SD_BUS_PARAM(Offset)),
      MC_METHOD("SetPosition", "ox", SD_BUS_PARAM(TrackId) SD_BUS_PARAM(Position)),
      MC_METHOD("OpenUri", "s", SD_BUS_PARAM(Uri)),
      SD_BUS_SIGNAL_WITH_NAMES("Seeked", "x", SD_BUS_PARAM(Position), 0),
      MC_PROPERTY("PlaybackStatus", "s", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_WRITABLE("LoopStatus", "s", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("Rate", "d", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_WRITABLE("Shuffle", "b", 0),
      MC_PROPERTY("Metadata", "a{sv}", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_WRITABLE("Volume", "d", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("Position", "x", 0),
      MC_PROPERTY("MinimumRate", "d", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("MaximumRate", "d", SD_BUS_VTABLE_PROPERTY_CONST),
      MC_PROPERTY("CanGoNext", "b", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("CanGoPrevious", "b", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("CanPlay", "b", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("CanPause", "b", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("CanSeek", "b", SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      MC_PROPERTY("CanControl", "b", SD_BUS_VTABLE_PROPERTY_CONST),
      SD_BUS_VTABLE_END,
  };

  int r = sd_bus_open_user(&bus);
  if (r < 0) return r;
  if ((r = sd_bus_set_method_call_timeout(bus, kCallTimeoutUs)) < 0) return r;
  if ((r = sd_bus_add_object_vtable(bus, nullptr, kPath, kRoot, root, this)) < 0) return r;
  if ((r = sd_bus_add_object_vtable(bus, nullptr, kPath, kPlayer, player, this)) < 0) return r;
  refresh();
  announced = view;
  // Nothing here may wait for the bus: only serve()'s poll() also watches
  // wake_fd, so only there can stop() interrupt a bus that does not answer.
  return sd_bus_request_name_async(bus, nullptr, MprisServer::bus_name().c_str(), 0, &Impl::on_name, this);
}

// Runs until stop() (returns 0) or a bus error (returns it).
int MprisServer::Impl::serve() {
  while (!quit.load(std::memory_order_acquire)) {
    refresh();
    if (registered) announce();  // before that, no client knows the name
    int r = sd_bus_process(bus, nullptr);
    if (r < 0) return r;
    if (name_error < 0) return name_error;
    if (r > 0) continue;

    const int fd = sd_bus_get_fd(bus);
    const int events = sd_bus_get_events(bus);
    std::uint64_t until = 0;  // CLOCK_MONOTONIC, microseconds
    if (fd < 0) return fd;
    if (events < 0) return events;
    if ((r = sd_bus_get_timeout(bus, &until)) < 0) return r;
    int timeout_ms = -1;
    if (until != UINT64_MAX) {
      timespec ts{};
      clock_gettime(CLOCK_MONOTONIC, &ts);
      const std::uint64_t now = static_cast<std::uint64_t>(ts.tv_sec) * 1'000'000u +
                                static_cast<std::uint64_t>(ts.tv_nsec) / 1000u;
      timeout_ms = until <= now ? 0 : static_cast<int>(std::min<std::uint64_t>((until - now) / 1000u + 1, 60'000));
    }
    pollfd fds[2] = {{fd, static_cast<short>(events), 0}, {wake_fd, POLLIN, 0}};
    if (::poll(fds, 2, timeout_ms) < 0 && errno != EINTR) return -errno;
    if (fds[1].revents & POLLIN) {
      std::uint64_t n = 0;
      if (::read(wake_fd, &n, sizeof n) < 0) {
        // Already drained.
      }
    }
  }
  return 0;
}

MprisServer::MprisServer() : impl_(std::make_unique<Impl>()) {}
MprisServer::~MprisServer() { stop(); }

void MprisServer::start() {
  if (impl_->thread.joinable()) return;
  impl_->wake_fd = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (impl_->wake_fd < 0) {
    impl_->set_phase(Impl::Phase::Failed, std::string("MPRIS disabled: ") + std::strerror(errno));
    return;
  }
  impl_->quit.store(false);
  impl_->set_phase(Impl::Phase::Starting);
  try {
    impl_->thread = std::thread(&Impl::run, impl_.get());
  } catch (const std::exception& e) {
    impl_->set_phase(Impl::Phase::Failed, std::string("MPRIS disabled: ") + e.what());
  }
}

void MprisServer::stop() {
  impl_->quit.store(true, std::memory_order_release);
  impl_->wake();
  if (impl_->thread.joinable()) impl_->thread.join();
  if (impl_->wake_fd >= 0) ::close(impl_->wake_fd);
  impl_->wake_fd = -1;
}

bool MprisServer::wait_ready(std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lk(impl_->mutex);
  impl_->ready_cv.wait_for(lk, timeout, [this] { return impl_->phase != Impl::Phase::Starting; });
  return impl_->phase == Impl::Phase::Ready;
}

void MprisServer::publish(const MprisState& state) {
  bool changed = false;
  {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    changed = !impl_->shared.same_but_position(state);
    if (!changed && impl_->shared.position_us == state.position_us) return;
    impl_->shared = state;
    ++impl_->version;
  }
  if (changed) impl_->wake();
}

std::vector<MprisCommand> MprisServer::take_commands() {
  std::lock_guard<std::mutex> lk(impl_->mutex);
  return std::exchange(impl_->queue, {});
}

std::string MprisServer::error() const {
  std::lock_guard<std::mutex> lk(impl_->mutex);
  return impl_->error;
}

std::string MprisServer::bus_name() {
  return "org.mpris.MediaPlayer2.modconductor.instance" + std::to_string(::getpid());
}

}  // namespace modconductor
