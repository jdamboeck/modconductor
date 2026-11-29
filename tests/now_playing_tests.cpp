// now-playing card: 1.3 stub test (passes trivially). Issue 2.2 fills it.

#include "ui/panels/now_playing.hpp"
#include "support/check.hpp"

int main() {
  using namespace modconductor::ui;
  CHECK_EQ(nowPlayingMeterRows(31, 4), 0);
  CHECK_EQ(nowPlayingMeterRows(32, 4), 4);
  CHECK_EQ(nowPlayingMeterRows(32, 18), 3);
  CHECK_EQ(nowPlayingCardHeight(48, 6), 14);
  CHECK_EQ(nowPlayingCardHeight(18, 18), 8);
  return check::report();
}
