// MprisServer on a private dbus-daemon, driven with sd-bus client calls. The
// commands it queues are applied to a fake Commands the way App::tick does it.
// The last tests run ConductorApp itself on a pseudo-terminal, with a silent
// audio output and generated modules.
// Skipped (77) when dbus-daemon is missing or MPRIS is compiled out.

#include "support/check.hpp"
#include "support/make_module.hpp"
#include "support/song.hpp"

#ifndef MODCONDUCTOR_HAVE_MPRIS

int main() { check::skip("built without MPRIS"); }

#else

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <systemd/sd-bus.h>

#include "core/audio_output.hpp"
#include "core/library.hpp"
#include "core/player.hpp"
#include "core/session.hpp"
#include "core/settings.hpp"
#include "mpris/mpris_server.hpp"
#include "mpris_fakes.hpp"
#include "ui/app.hpp"

using namespace modconductor;
using namespace std::chrono_literals;
using Calls = std::vector<std::string>;

namespace {

constexpr const char* kPath = "/org/mpris/MediaPlayer2";
constexpr const char* kRoot = "org.mpris.MediaPlayer2";
constexpr const char* kPlayer = "org.mpris.MediaPlayer2.Player";

// A private session bus with its socket in a temporary directory.
class PrivateBus {
 public:
  PrivateBus() {
    std::string tmpl = (std::filesystem::temp_directory_path() / "mpris-test-XXXXXX").string();
    if (!::mkdtemp(tmpl.data())) return;
    dir_ = tmpl;
    int fds[2];
    if (::pipe(fds) != 0) return;
    const std::string listen = "--address=unix:path=" + dir_ + "/bus";
    pid_ = ::fork();
    if (pid_ == 0) {
      ::dup2(fds[1], STDOUT_FILENO);
      ::close(fds[0]);
      ::close(fds[1]);
      ::execlp("dbus-daemon", "dbus-daemon", "--session", "--print-address", "--nofork", listen.c_str(),
               static_cast<char*>(nullptr));
      ::_exit(127);
    }
    ::close(fds[1]);
    char c = 0;
    while (::read(fds[0], &c, 1) == 1 && c != '\n') address_ += c;
    ::close(fds[0]);
  }
  ~PrivateBus() {
    if (pid_ > 0) {
      ::kill(pid_, SIGTERM);
      ::waitpid(pid_, nullptr, 0);
    }
    std::error_code ec;
    if (!dir_.empty()) std::filesystem::remove_all(dir_, ec);
  }
  const std::string& address() const { return address_; }
  const std::string& dir() const { return dir_; }
  pid_t pid() const { return pid_; }

 private:
  std::string dir_, address_;
  pid_t pid_ = -1;
};

struct Signals {
  std::set<std::string> changed;  // property names from PropertiesChanged
  std::vector<std::int64_t> seeked;
};

int on_changed(sd_bus_message* m, void* data, sd_bus_error*) {
  auto& s = *static_cast<Signals*>(data);
  const char* iface = nullptr;
  if (sd_bus_message_read(m, "s", &iface) < 0 || sd_bus_message_enter_container(m, 'a', "{sv}") < 0) return 0;
  while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
    const char* name = nullptr;
    sd_bus_message_read(m, "s", &name);
    s.changed.insert(name);
    sd_bus_message_skip(m, "v");
    sd_bus_message_exit_container(m);
  }
  return 0;
}

int on_seeked(sd_bus_message* m, void* data, sd_bus_error*) {
  std::int64_t us = 0;
  if (sd_bus_message_read(m, "x", &us) >= 0) static_cast<Signals*>(data)->seeked.push_back(us);
  return 0;
}

struct Client {
  sd_bus* bus = nullptr;
  std::string name = MprisServer::bus_name();
  Signals signals;

  Client() {
    REQUIRE(sd_bus_open_user(&bus) >= 0);
    REQUIRE(sd_bus_match_signal(bus, nullptr, name.c_str(), kPath, "org.freedesktop.DBus.Properties",
                                "PropertiesChanged", on_changed, &signals) >= 0);
    REQUIRE(sd_bus_match_signal(bus, nullptr, name.c_str(), kPath, kPlayer, "Seeked", on_seeked, &signals) >= 0);
  }
  ~Client() { sd_bus_flush_close_unref(bus); }

  // Processes incoming signals until `done` or two seconds.
  template <typename F>
  bool pump(F done) {
    const auto end = std::chrono::steady_clock::now() + 2s;
    while (!done()) {
      if (std::chrono::steady_clock::now() > end) return false;
      if (sd_bus_process(bus, nullptr) == 0) sd_bus_wait(bus, 20'000);
    }
    return true;
  }

  // "" on success, else the D-Bus error name.
  template <typename... Args>
  std::string call(const char* iface, const char* method, const char* types, Args... args) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    const int r = sd_bus_call_method(bus, name.c_str(), kPath, iface, method, &err, nullptr, types, args...);
    const std::string out = r < 0 ? std::string(err.name ? err.name : "failed") : std::string();
    sd_bus_error_free(&err);
    return out;
  }
  std::string call(const char* method) { return call(kPlayer, method, ""); }

  template <typename T>
  std::string set(const char* property, const char* type, T value) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    const int r = sd_bus_set_property(bus, name.c_str(), kPath, kPlayer, property, &err, type, value);
    const std::string out = r < 0 ? std::string(err.name ? err.name : "failed") : std::string();
    sd_bus_error_free(&err);
    return out;
  }

  std::string str(const char* property, const char* iface = kPlayer) {
    char* v = nullptr;
    if (sd_bus_get_property_string(bus, name.c_str(), kPath, iface, property, nullptr, &v) < 0) return "<error>";
    std::string out = v;
    std::free(v);
    return out;
  }

  template <typename T>
  T trivial(const char* property, char type, const char* iface = kPlayer) {
    T v{};
    CHECK(sd_bus_get_property_trivial(bus, name.c_str(), kPath, iface, property, nullptr, type, &v) >= 0);
    return v;
  }
  bool flag(const char* property, const char* iface = kPlayer) { return trivial<int>(property, 'b', iface) != 0; }

  // Metadata as key -> value, everything rendered as text.
  std::map<std::string, std::string> metadata() {
    std::map<std::string, std::string> out;
    sd_bus_message* m = nullptr;
    REQUIRE(sd_bus_get_property(bus, name.c_str(), kPath, kPlayer, "Metadata", nullptr, &m, "a{sv}") >= 0);
    REQUIRE(sd_bus_message_enter_container(m, 'a', "{sv}") >= 0);
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
      const char* key = nullptr;
      const char* contents = nullptr;
      sd_bus_message_read(m, "s", &key);
      sd_bus_message_peek_type(m, nullptr, &contents);
      const std::string type = contents;
      sd_bus_message_enter_container(m, 'v', contents);
      if (type == "x") {
        std::int64_t v = 0;
        sd_bus_message_read(m, "x", &v);
        out[key] = std::to_string(v);
      } else if (type == "as") {
        sd_bus_message_enter_container(m, 'a', "s");
        const char* v = nullptr;
        while (sd_bus_message_read(m, "s", &v) > 0) out[key] += std::string("[") + v + "]";
        sd_bus_message_exit_container(m);
      } else {
        const char* v = nullptr;
        sd_bus_message_read(m, type.c_str(), &v);
        out[key] = v;
      }
      sd_bus_message_exit_container(m);
      sd_bus_message_exit_container(m);
    }
    sd_bus_message_unref(m);
    return out;
  }

  bool owns() {
    sd_bus_message* reply = nullptr;
    int has = 0;
    if (sd_bus_call_method(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                           "NameHasOwner", nullptr, &reply, "s", name.c_str()) >= 0)
      sd_bus_message_read(reply, "b", &has);
    sd_bus_message_unref(reply);
    return has != 0;
  }
};

MprisState sample_state() {
  MprisState s;
  s.status = MprisStatus::Playing;
  s.volume = 0.75;
  s.has_song = true;
  s.can_go = true;
  s.generation = 3;
  s.title = "A title";
  s.url = mpris_file_url("/music/a b.xm");
  s.length_us = 60'000'000;
  s.position_us = 1'500'000;
  return s;
}

void test_server(Client& client) {
  MprisServer server;
  server.start();
  REQUIRE(server.wait_ready(5s));
  CHECK(server.error().empty());
  CHECK(client.owns());

  // Root interface.
  CHECK_EQ(client.str("Identity", kRoot), std::string("modconductor"));
  CHECK(client.flag("CanQuit", kRoot));
  CHECK(!client.flag("CanRaise", kRoot));
  CHECK(!client.flag("HasTrackList", kRoot));
  CHECK(!client.flag("CanSetFullscreen", kRoot));
  for (const char* list : {"SupportedUriSchemes", "SupportedMimeTypes"}) {
    char** v = nullptr;
    CHECK(sd_bus_get_property_strv(client.bus, client.name.c_str(), kPath, kRoot, list, nullptr, &v) >= 0);
    CHECK(v == nullptr || v[0] == nullptr);
    std::free(v);
  }

  // Before anything is published.
  CHECK_EQ(client.str("PlaybackStatus"), std::string("Stopped"));
  CHECK(client.metadata().empty());
  CHECK(!client.flag("CanPlay"));

  // Publishing: properties and PropertiesChanged.
  MprisState s = sample_state();
  server.publish(s);
  CHECK(client.pump([&] { return client.signals.changed.count("Metadata") > 0; }));
  for (const char* name : {"PlaybackStatus", "Volume", "Metadata", "CanGoNext", "CanGoPrevious", "CanPlay",
                           "CanPause", "CanSeek"}) {
    CHECK(client.signals.changed.count(name) == 1);
  }
  CHECK(client.signals.changed.count("LoopStatus") == 0);
  CHECK(client.signals.changed.count("Position") == 0);
  CHECK_EQ(client.str("PlaybackStatus"), std::string("Playing"));
  CHECK_EQ(client.str("LoopStatus"), std::string("Playlist"));
  CHECK_EQ(client.trivial<double>("Volume", 'd'), 0.75);
  CHECK_EQ(client.trivial<double>("Rate", 'd'), 1.0);
  CHECK_EQ(client.trivial<double>("MinimumRate", 'd'), 1.0);
  CHECK_EQ(client.trivial<double>("MaximumRate", 'd'), 1.0);
  CHECK_EQ(client.trivial<std::int64_t>("Position", 'x'), 1'500'000);
  CHECK(!client.flag("Shuffle"));
  for (const char* can : {"CanGoNext", "CanGoPrevious", "CanPlay", "CanPause", "CanSeek", "CanControl"})
    CHECK(client.flag(can));
  auto md = client.metadata();
  CHECK_EQ(md["mpris:trackid"], std::string("/org/modconductor/track/3"));
  CHECK_EQ(md["mpris:length"], std::string("60000000"));
  CHECK_EQ(md["xesam:title"], std::string("A title"));
  CHECK_EQ(md["xesam:url"], std::string("file:///music/a%20b.xm"));
  CHECK_EQ(md.size(), 4u);  // no artist, genre or art

  s.artist = "someone";
  s.length_us = 0;
  server.publish(s);
  md = client.metadata();
  CHECK_EQ(md["xesam:artist"], std::string("[someone]"));
  CHECK(md.count("mpris:length") == 0);

  // A position update is served but not announced.
  CHECK(client.pump([&] { return client.str("PlaybackStatus") == "Playing"; }));
  while (sd_bus_process(client.bus, nullptr) > 0) {}
  client.signals = {};
  s.position_us = 2'000'000;
  server.publish(s);
  CHECK(client.pump([&] { return client.trivial<std::int64_t>("Position", 'x') == 2'000'000; }));

  // Seeked, and the other properties.
  s.seek_serial = 1;
  s.position_us = 30'000'000;
  server.publish(s);
  CHECK(client.pump([&] { return !client.signals.seeked.empty(); }));
  CHECK(client.signals.seeked == std::vector<std::int64_t>{30'000'000});
  CHECK(client.signals.changed.empty());
  s.status = MprisStatus::Paused;
  s.loop_track = true;
  server.publish(s);
  CHECK(client.pump([&] { return client.signals.changed.count("LoopStatus") > 0; }));
  CHECK((client.signals.changed == std::set<std::string>{"PlaybackStatus", "LoopStatus"}));
  CHECK_EQ(client.str("PlaybackStatus"), std::string("Paused"));
  CHECK_EQ(client.str("LoopStatus"), std::string("Track"));
  CHECK(client.signals.seeked.size() == 1);

  // Methods and writes are only queued: nothing reaches Commands until the
  // owner drains the queue, and then on the owner's thread.
  Session session(mpris_test::tracks(3));
  session.set_playing(session.playlist()[0]);
  mpris_test::FakeCommands cmd;
  ui::MprisPlayer player{true, false, false, 3, 60'000'000};
  const auto drain = [&] {
    cmd.calls.clear();
    for (const MprisCommand& c : server.take_commands()) ui::applyMprisCommand(c, player, session, cmd);
    return cmd.calls;
  };

  CHECK(client.call("Pause").empty());
  std::this_thread::sleep_for(50ms);
  CHECK(cmd.calls.empty());
  CHECK(drain() == Calls{"togglePause"});
  CHECK(client.call("Play").empty());
  CHECK(drain() == Calls{"togglePause"});
  CHECK(client.call("PlayPause").empty());
  CHECK(drain() == Calls{"togglePause"});
  CHECK(client.call("Stop").empty());
  CHECK(drain() == Calls{"seek -1e+12"});  // already paused
  CHECK(client.call("Next").empty());
  CHECK(drain() == Calls{"play " + std::to_string(session.playlist()[1])});
  CHECK(client.call("Previous").empty());
  CHECK(drain() == Calls{"play " + std::to_string(session.playlist()[0])});
  CHECK(client.call(kPlayer, "Seek", "x", std::int64_t{-2'500'000}).empty());
  CHECK(drain() == Calls{"seek -2.5"});
  CHECK(client.call(kPlayer, "SetPosition", "ox", "/org/modconductor/track/3", std::int64_t{4'000'000}).empty());
  CHECK((drain() == Calls{"seek -1e+12", "seek 4"}));
  CHECK(client.call(kPlayer, "SetPosition", "ox", "/org/modconductor/track/2", std::int64_t{4'000'000}).empty());
  CHECK(client.call(kPlayer, "SetPosition", "ox", "/elsewhere", std::int64_t{4'000'000}).empty());
  CHECK(client.call(kPlayer, "SetPosition", "ox", "/org/modconductor/track/3", std::int64_t{99'000'000}).empty());
  CHECK(drain() == Calls{});
  CHECK(client.set("Volume", "d", 0.25).empty());
  CHECK(drain() == Calls{"volume 0.25"});
  CHECK(client.set("LoopStatus", "s", "Track").empty());
  CHECK(drain() == Calls{"toggleLoop"});
  CHECK(client.set("LoopStatus", "s", "None").empty());
  CHECK(drain() == Calls{"toggleLoop"});
  CHECK(client.set("LoopStatus", "s", "Playlist").empty());
  CHECK(drain() == Calls{});
  CHECK(!client.set("LoopStatus", "s", "Sideways").empty());
  CHECK(client.set("Shuffle", "b", 1).empty());  // ignored
  CHECK(!client.set("Rate", "d", 2.0).empty());  // read-only
  CHECK(drain() == Calls{});
  CHECK_EQ(client.call(kPlayer, "OpenUri", "s", "file:///x.xm"),
           std::string("org.freedesktop.DBus.Error.NotSupported"));
  CHECK(client.call(kRoot, "Raise", "").empty());
  CHECK(drain() == Calls{});
  CHECK(client.call(kRoot, "Quit", "").empty());
  CHECK(drain() == Calls{"quit"});
  for (const std::thread::id id : cmd.threads) CHECK(id == std::this_thread::get_id());

  server.stop();
  server.stop();
  CHECK(client.pump([&] { return !client.owns(); }));  // the daemon sees the disconnect in its own time
}

void test_without_bus(const std::string& address) {
  ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/modconductor-test-bus", 1);
  MprisServer server;
  server.start();
  CHECK(!server.wait_ready(5s));
  CHECK(!server.error().empty());
  CHECK(server.error().find('\n') == std::string::npos);
  server.publish(sample_state());
  CHECK(server.take_commands().empty());
  server.stop();
  ::setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);
}

// stop() for a server whose bus is not answering; it must not wait for the bus.
void check_stops_promptly(MprisServer& server) {
  const auto begin = std::chrono::steady_clock::now();
  server.stop();
  CHECK(std::chrono::steady_clock::now() - begin < 1s);
}

// A socket that accepts the connection (the backlog) and never says a word.
void test_silent_bus(const std::string& dir, const std::string& address) {
  const std::string path = dir + "/silent";
  sockaddr_un sa{};
  sa.sun_family = AF_UNIX;
  REQUIRE(path.size() < sizeof sa.sun_path);
  path.copy(sa.sun_path, path.size());
  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  REQUIRE(fd >= 0);
  REQUIRE(::bind(fd, reinterpret_cast<const sockaddr*>(&sa), sizeof sa) == 0);
  REQUIRE(::listen(fd, 4) == 0);
  ::setenv("DBUS_SESSION_BUS_ADDRESS", ("unix:path=" + path).c_str(), 1);
  MprisServer server;
  server.start();
  CHECK(!server.wait_ready(200ms));
  server.publish(sample_state());
  check_stops_promptly(server);
  ::setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);
  ::close(fd);
}

// The daemon freezes after startup while signals pile up.
void test_frozen_bus(pid_t daemon) {
  MprisServer server;
  server.start();
  REQUIRE(server.wait_ready(5s));
  REQUIRE(::kill(daemon, SIGSTOP) == 0);
  MprisState s = sample_state();
  for (int i = 0; i < 2000; ++i) {
    s.title = std::string(1000, 'a') + std::to_string(i);
    server.publish(s);
    if (i % 20 == 0) std::this_thread::sleep_for(1ms);  // let the server emit
  }
  check_stops_promptly(server);
  ::kill(daemon, SIGCONT);
}

// What main.cpp does after the scan, without an audio device. `use_mpris` false
// is --no-mpris: the app gets no server.
int run_app(const std::filesystem::path& dir, bool use_mpris) {
  ::setenv("XDG_CONFIG_HOME", (dir / "config").c_str(), 1);
  ::setenv("TERM", "xterm", 1);
  const std::vector<std::filesystem::path> inputs{dir / "music"};
  ScanResult scan = scan_library(inputs);
  if (scan.tracks.empty()) return 2;
  Settings settings = Settings::load();
  Session session(std::move(scan.tracks), settings.favorites());
  Player player(std::make_unique<NullAudioOutput>());
  MprisServer mpris;
  if (use_mpris) mpris.start();
  const ui::AppResult result = ui::ConductorApp::run(player, session, settings, session.playlist().front(),
                                                     use_mpris ? &mpris : nullptr);
  mpris.stop();
  player.swap(nullptr);
  return result.exit_code;
}

// run_app in a child process on its own pseudo-terminal. Call only while this
// process has no other threads.
class AppProcess {
 public:
  AppProcess(const std::filesystem::path& dir, bool use_mpris) {
    winsize ws{};
    ws.ws_col = 120;
    ws.ws_row = 30;
    std::fflush(nullptr);
    pid_ = ::forkpty(&fd_, nullptr, nullptr, &ws);
    REQUIRE(pid_ >= 0);
    if (pid_ == 0) ::_exit(run_app(dir, use_mpris));
    REQUIRE(::fcntl(fd_, F_SETFL, O_NONBLOCK) == 0);
  }
  ~AppProcess() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
    }
    if (fd_ >= 0) ::close(fd_);
  }

  std::string name() const { return "org.mpris.MediaPlayer2.modconductor.instance" + std::to_string(pid_); }

  // Reads what the app drew (so it never blocks on a full terminal) until
  // `done` or ten seconds.
  template <typename F>
  bool wait(F done) {
    const auto end = std::chrono::steady_clock::now() + 10s;
    while (!done()) {
      if (std::chrono::steady_clock::now() > end) return false;
      drain();
      std::this_thread::sleep_for(10ms);
    }
    return true;
  }
  bool drawn() const { return drawn_ > 1000; }  // the first full frame is out

  // The exit status, or -1 if the app did not end normally.
  int exit_code() {
    int status = 0;
    if (!wait([&] { return ::waitpid(pid_, &status, WNOHANG) == pid_; })) return -1;
    pid_ = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  }
  void press(char key) { CHECK(::write(fd_, &key, 1) == 1); }

 private:
  void drain() {
    char buf[4096];
    for (ssize_t n; (n = ::read(fd_, buf, sizeof buf)) > 0;) drawn_ += static_cast<std::size_t>(n);
  }

  pid_t pid_ = -1;
  int fd_ = -1;
  std::size_t drawn_ = 0;
};

void write_modules(const std::filesystem::path& dir) {
  std::filesystem::create_directories(dir);
  test::ModuleSpec spec;
  spec.title = "app test";
  spec.orders = {0};
  test::write_file(dir / "a.mod", test::make_module(spec));
  test::write_file(dir / "b.mod", test::make_module(spec));
}

// The app's side of the glue: each tick publishes the state and drains the
// server's queue.
void test_app_on_bus(const std::filesystem::path& dir) {
  AppProcess app(dir, true);
  Client client;
  client.name = app.name();
  REQUIRE(app.wait([&] { return client.owns(); }));
  CHECK(app.wait([&] { return client.str("PlaybackStatus") == "Playing"; }));
  CHECK(client.call("Pause").empty());
  CHECK(app.wait([&] { return client.str("PlaybackStatus") == "Paused"; }));
  CHECK(client.call(kRoot, "Quit", "").empty());
  CHECK_EQ(app.exit_code(), 0);
}

// Without a bus, and with --no-mpris, the app runs and quits by key as usual.
void test_app_without_mpris(const std::filesystem::path& dir, const std::string& address) {
  {
    AppProcess app(dir, false);  // a working bus, but no server
    Client client;
    client.name = app.name();
    CHECK(app.wait([&] { return app.drawn(); }));
    CHECK(!client.owns());
    app.press('q');
    CHECK_EQ(app.exit_code(), 0);
  }
  ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/modconductor-test-bus", 1);
  {
    AppProcess app(dir, true);
    CHECK(app.wait([&] { return app.drawn(); }));
    app.press('q');
    CHECK_EQ(app.exit_code(), 0);
  }
  ::setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);
}

}  // namespace

int main() {
  const PrivateBus bus;
  if (bus.address().empty()) check::skip("cannot start dbus-daemon");
  ::setenv("DBUS_SESSION_BUS_ADDRESS", bus.address().c_str(), 1);
  {
    Client client;
    test_server(client);
  }
  test_without_bus(bus.address());
  test_silent_bus(bus.dir(), bus.address());
  test_frozen_bus(bus.pid());
  const std::filesystem::path dir = bus.dir();
  write_modules(dir / "music");
  test_app_on_bus(dir);
  test_app_without_mpris(dir, bus.address());
  return check::report();
}

#endif
