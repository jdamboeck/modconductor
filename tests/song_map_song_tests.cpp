// Song map panel (with the test song): 1.3 stub test (passes trivially). Issue 3.1 fills it.

#include "ui/panels/song_map.hpp"
#include "support/song.hpp"
#include "support/check.hpp"

int main() {
  const auto song = require_test_song();
  CHECK(!song.empty());
  return check::report();
}
