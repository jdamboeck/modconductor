// Termination signals -> normal quit path (header only, no FTXUI).
//
// FTXUI v6.1.9 handles SIGTERM/SIGINT/... while its Loop runs but not SIGHUP
// or SIGQUIT, which would kill the process with the terminal in raw mode and
// without a settings save. QuitSignals installs handlers for SIGHUP, SIGTERM
// and SIGQUIT and restores the previous ones on destruction. The handler only
// stores the signal number in a lock-free atomic (async-signal-safe); the main
// loop calls poll(), which runs the quit closure once. SIGINT stays with FTXUI.
//
// IgnoreQuitSignals keeps the same three signals from killing the process
// while the final save runs after the loop.
#pragma once

#include <array>
#include <atomic>
#include <csignal>
#include <cstddef>
#include <functional>

namespace modconductor {

namespace detail {
inline std::atomic<int> g_quit_signal{0};
inline void on_quit_signal(int sig) { g_quit_signal.store(sig, std::memory_order_relaxed); }
inline constexpr std::array<int, 3> kQuitSignals = {SIGHUP, SIGTERM, SIGQUIT};
}  // namespace detail

class QuitSignals {
 public:
  QuitSignals() {
    detail::g_quit_signal.store(0);
    struct sigaction sa {};
    sa.sa_handler = &detail::on_quit_signal;
    sigemptyset(&sa.sa_mask);
    for (std::size_t i = 0; i < detail::kQuitSignals.size(); ++i) sigaction(detail::kQuitSignals[i], &sa, &old_[i]);
  }
  ~QuitSignals() {
    for (std::size_t i = 0; i < detail::kQuitSignals.size(); ++i) sigaction(detail::kQuitSignals[i], &old_[i], nullptr);
  }
  QuitSignals(const QuitSignals&) = delete;
  QuitSignals& operator=(const QuitSignals&) = delete;

  // The signal received since construction, or 0.
  static int pending() { return detail::g_quit_signal.load(std::memory_order_relaxed); }

  // Call once per loop iteration: runs `quit` the first time a signal is seen.
  // Returns true on that call.
  bool poll(const std::function<void()>& quit) {
    if (requested_ || pending() == 0) return false;
    requested_ = true;
    if (quit) quit();
    return true;
  }

 private:
  std::array<struct sigaction, 3> old_{};
  bool requested_ = false;
};

class IgnoreQuitSignals {
 public:
  IgnoreQuitSignals() {
    struct sigaction sa {};
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    for (std::size_t i = 0; i < detail::kQuitSignals.size(); ++i) sigaction(detail::kQuitSignals[i], &sa, &old_[i]);
  }
  ~IgnoreQuitSignals() {
    for (std::size_t i = 0; i < detail::kQuitSignals.size(); ++i) sigaction(detail::kQuitSignals[i], &old_[i], nullptr);
  }
  IgnoreQuitSignals(const IgnoreQuitSignals&) = delete;
  IgnoreQuitSignals& operator=(const IgnoreQuitSignals&) = delete;

 private:
  std::array<struct sigaction, 3> old_{};
};

}  // namespace modconductor
