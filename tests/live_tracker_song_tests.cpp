// LiveTracker on "Cydonian Sky" (XM): replaying the timeline up to 1:06.8 gives
// the event log lines of docs/design/snapshots/18ch/180x54_T0.txt. Skips
// (exit 77) when MODCONDUCTOR_TEST_SONG is unset.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <libopenmpt/libopenmpt.hpp>
#include <memory>
#include <string>
#include <vector>

#include "core/song_info.hpp"
#include "core/xmp_art.hpp"
#include "support/check.hpp"
#include "support/song.hpp"
#include "ui/live_tracker.hpp"

using namespace modconductor;
using namespace modconductor::ui;

int main() {
  const std::filesystem::path path = require_test_song();
  std::ifstream f(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  REQUIRE(!bytes.empty());
  openmpt::module mod(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
  InstrumentArt art;
  const std::shared_ptr<const SongInfo> si = build_song_info(mod, &art);
  REQUIRE(si->nch == 18);

  const TimePoint t0 = PlayerClock::now();
  Snapshot s;
  s.has_song = true;
  s.song_generation = 1;
  s.nch = si->nch;
  // Every row heard up to the snapshot's position, in one frame (a long stall).
  const double stop = 66.85;
  bool first = true;
  for (const TimelineRow& r : si->timeline) {
    if (r.t_s > stop) break;
    RowEvent e;
    e.generation = 1;
    e.order = r.order;
    e.pattern = r.pattern;
    e.row = r.row;
    e.row_start_pos_s = r.t_s;
    e.discontinuity = first;
    first = false;
    s.rows.push_back(e);
  }
  REQUIRE(s.rows.size() > 100);

  LiveTracker lt;
  lt.update(s, si, t0);
  CHECK_EQ(lt.nch(), 18);

  bool a00 = false, porta = false;
  for (const EventLog::Entry& e : lt.log().entries()) {
    if (e.t < 66.0 || e.t > 67.0) continue;
    if (e.code == "A00" && e.desc == "vol slide down 6" && e.chs.contains(3)) a00 = true;
    if (e.code == "225" && e.desc == "porta down 37" && e.chs.contains(15)) porta = true;
  }
  CHECK(a00);    // ch04
  CHECK(porta);  // ch16
  return check::report();
}
