#pragma once

// MprisServer: org.mpris.MediaPlayer2 on the D-Bus session bus, served by its
// own thread. The owner (the UI thread) only publishes state and drains a
// command queue; the server thread never calls into the application, and no
// method here makes a D-Bus call on the caller's thread.
//
// Built from mpris_server.cpp (sd-bus) or, without libsystemd, from
// mpris_stub.cpp, which does nothing.

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "mpris/mpris_state.hpp"

namespace modconductor {

class MprisServer {
 public:
  MprisServer();
  ~MprisServer();  // stop()
  MprisServer(const MprisServer&) = delete;
  MprisServer& operator=(const MprisServer&) = delete;

  // Starts the server thread, which connects to the session bus and registers
  // bus_name(). Without a bus the thread records error() and ends. Call once.
  void start();
  // Wakes and joins the server thread, promptly even if the bus does not answer
  // or stopped reading. Safe to call repeatedly.
  void stop();

  // Blocks until the name is registered (true) or the server failed or was
  // never started (false), at most `timeout`. For tests.
  bool wait_ready(std::chrono::milliseconds timeout);

  void publish(const MprisState& state);
  std::vector<MprisCommand> take_commands();

  // Why the server is not running: one line, empty if nothing went wrong.
  std::string error() const;

  // "org.mpris.MediaPlayer2.modconductor.instance<pid>".
  static std::string bus_name();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace modconductor
