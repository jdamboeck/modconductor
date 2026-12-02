// QuitSignals: SIGHUP/SIGTERM/SIGQUIT set the flag, poll() runs the quit
// closure once, destruction restores the previous handlers, and
// IgnoreQuitSignals survives a signal.

#include <csignal>

#include "core/quit_signals.hpp"
#include "support/check.hpp"

using namespace modconductor;

namespace {
volatile std::sig_atomic_t g_prev_hits = 0;
void prev_handler(int) { g_prev_hits = g_prev_hits + 1; }
}  // namespace

int main() {
  struct sigaction prev {};
  prev.sa_handler = prev_handler;
  sigemptyset(&prev.sa_mask);
  struct sigaction orig_hup {};
  sigaction(SIGHUP, &prev, &orig_hup);

  for (int sig : {SIGHUP, SIGTERM, SIGQUIT}) {
    QuitSignals qs;
    int quits = 0;
    auto quit = [&quits] { ++quits; };
    CHECK_EQ(QuitSignals::pending(), 0);
    CHECK(!qs.poll(quit));
    CHECK_EQ(quits, 0);
    raise(sig);
    CHECK_EQ(QuitSignals::pending(), sig);
    CHECK(qs.poll(quit));
    CHECK(!qs.poll(quit));  // only once
    raise(sig);
    CHECK(!qs.poll(quit));
    CHECK_EQ(quits, 1);
  }

  // Previous handler restored after destruction.
  g_prev_hits = 0;
  raise(SIGHUP);
  CHECK_EQ(static_cast<int>(g_prev_hits), 1);

  {  // ignored during the final save: the process survives
    IgnoreQuitSignals ign;
    raise(SIGHUP);
    raise(SIGTERM);
    raise(SIGQUIT);
  }
  g_prev_hits = 0;
  raise(SIGHUP);
  CHECK_EQ(static_cast<int>(g_prev_hits), 1);

  sigaction(SIGHUP, &orig_hup, nullptr);
  return 0;
}
