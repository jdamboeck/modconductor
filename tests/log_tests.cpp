// EventLog: the reference's log rule (code change or note, merge, 24 entries)
// and the channel labels. No song needed.

#include <string>
#include <vector>

#include "support/check.hpp"
#include "ui/event_log.hpp"

using namespace modconductor::ui;

namespace {

ChannelEffect fx(int ch, const char* code, const char* desc, bool note = false, int ins = 1) {
  return ChannelEffect{ch, note, code, desc, ins};
}

void row(EventLog& log, double t, std::vector<ChannelEffect> v) { log.onRow(t, v); }

}  // namespace

int main() {
  const char* kEnDash = "–";
  const char* kTimes = "×";

  {  // repeated A00 on ch04 over 4 rows: one entry
    EventLog log;
    for (int r = 0; r < 4; ++r) row(log, r * 0.1, {fx(3, "A00", "vol slide down 6")});
    CHECK_EQ(log.size(), std::size_t(1));
    CHECK_EQ(log.entries()[0].code.str(), "A00");
    CHECK_EQ(log.entries()[0].desc.str(), "vol slide down 6");
    CHECK_EQ(EventLog::label(log.entries()[0].chs), "ch04");
  }
  {  // the same code with a note is logged again; a new code too
    EventLog log;
    row(log, 0.0, {fx(3, "A00", "vol slide down 6")});
    row(log, 0.1, {fx(3, "A00", "vol slide down 6")});
    row(log, 0.2, {fx(3, "A00", "vol slide down 6", true)});
    CHECK_EQ(log.size(), std::size_t(2));
    CHECK_EQ(log.entries()[0].t, 0.2);  // newest first
    row(log, 0.3, {fx(3, "A01", "vol slide down 1")});
    CHECK_EQ(log.size(), std::size_t(3));
    // a row without an effect for the channel changes nothing: A01 is still the logged code
    row(log, 0.4, {});
    row(log, 0.5, {fx(3, "A01", "vol slide down 1")});
    CHECK_EQ(log.size(), std::size_t(3));
    CHECK_EQ(log.entries()[0].ins, 1);
  }
  {  // 800 / pan L 100% on channels 5-8 in one row: one entry, "05-08", "  x4"
    EventLog log;
    row(log, 1.0, {fx(4, "800", "pan L 100%"), fx(5, "800", "pan L 100%"), fx(6, "800", "pan L 100%"),
                   fx(7, "800", "pan L 100%")});
    REQUIRE(log.size() == 1);
    const auto& e = log.entries()[0];
    CHECK_EQ(EventLog::label(e.chs), std::string("05") + kEnDash + "08");
    CHECK_EQ(EventLog::suffix(e.chs), std::string("  ") + kTimes + "4");
    CHECK_EQ(e.chs.size(), std::size_t(4));
  }
  {  // scattered: channels 1, 3 and 8
    EventLog log;
    row(log, 1.0, {fx(0, "800", "pan L 100%"), fx(2, "800", "pan L 100%"), fx(7, "800", "pan L 100%")});
    REQUIRE(log.size() == 1);
    CHECK_EQ(EventLog::label(log.entries()[0].chs), std::string("ch") + kTimes + "3");
    CHECK_EQ(EventLog::suffix(log.entries()[0].chs), std::string("  ") + kTimes + "3");
  }
  {  // same code, different time: no merge. Within 0.01 s: merge. Different desc: no merge.
    EventLog log;
    row(log, 1.0, {fx(0, "800", "pan L 100%")});
    row(log, 1.5, {fx(1, "800", "pan L 100%")});
    CHECK_EQ(log.size(), std::size_t(2));
    row(log, 1.505, {fx(2, "800", "pan L 100%")});
    CHECK_EQ(log.size(), std::size_t(2));
    CHECK_EQ(log.entries()[0].chs.size(), std::size_t(2));
    row(log, 1.505, {fx(3, "800", "pan R 5%")});
    CHECK_EQ(log.size(), std::size_t(3));
  }
  {  // a match beyond the first 8 entries is not merged
    EventLog log;
    row(log, 5.0, {fx(0, "800", "pan L 100%")});
    for (int i = 0; i < 8; ++i) {
      row(log, 6.0 + i, {fx(1, i % 2 ? "100" : "200", i % 2 ? "porta up 1" : "porta down 2", true)});
    }
    CHECK_EQ(log.size(), std::size_t(9));
    row(log, 5.0, {fx(2, "800", "pan L 100%")});  // the match is entry 9 (index 8)
    CHECK_EQ(log.size(), std::size_t(10));
    // ...whereas within the first 8 it merges
    EventLog log2;
    row(log2, 5.0, {fx(0, "800", "pan L 100%")});
    for (int i = 0; i < 7; ++i) row(log2, 6.0 + i, {fx(1, "200", "porta down 2", true)});
    CHECK_EQ(log2.size(), std::size_t(8));
    row(log2, 5.0, {fx(2, "800", "pan L 100%")});
    CHECK_EQ(log2.size(), std::size_t(8));
    CHECK_EQ(log2.entries()[7].chs.size(), std::size_t(2));
  }
  {  // 30 distinct entries leave 24, newest first
    EventLog log;
    for (int i = 0; i < 30; ++i) {
      const std::string code = "F" + std::string(1, static_cast<char>('0' + i / 10)) + std::string(1, static_cast<char>('0' + i % 10));
      row(log, i * 1.0, {fx(0, code.c_str(), "fx F", true)});
    }
    REQUIRE(log.size() == EventLog::kCapacity);
    CHECK_EQ(log.entries()[0].t, 29.0);
    CHECK_EQ(log.entries()[23].t, 6.0);
    for (std::size_t i = 1; i < log.size(); ++i) CHECK(log.entries()[i - 1].t > log.entries()[i].t);
    log.clear();
    CHECK_EQ(log.size(), std::size_t(0));
    row(log, 0.0, {fx(0, "F00", "fx F")});  // clear() also forgets the logged codes
    CHECK_EQ(log.size(), std::size_t(1));
  }
  {  // labels
    CHECK_EQ(EventLog::label({3}), "ch04");
    CHECK_EQ(EventLog::label({0}), "ch01");
    CHECK_EQ(EventLog::label({4, 5, 6, 7}), std::string("05") + kEnDash + "08");
    CHECK_EQ(EventLog::label({7, 5, 4, 6}), std::string("05") + kEnDash + "08");  // sorted first
    CHECK_EQ(EventLog::label({0, 1}), std::string("01") + kEnDash + "02");
    CHECK_EQ(EventLog::label({0, 2, 7}), std::string("ch") + kTimes + "3");
    CHECK_EQ(EventLog::suffix(1), "");
    CHECK_EQ(EventLog::suffix(12), std::string("  ") + kTimes + "12");
  }
  {  // more than 64 channels: capped, the count is kept
    EventLog log;
    std::vector<ChannelEffect> v;
    for (int c = 0; c < 70; ++c) v.push_back(fx(c, "800", "pan C 0%"));
    row(log, 1.0, v);
    REQUIRE(log.size() == 1);
    CHECK_EQ(log.entries()[0].chs.size(), std::size_t(64));
    CHECK_EQ(log.entries()[0].chs.total(), std::size_t(70));
    CHECK_EQ(EventLog::suffix(log.entries()[0].chs), std::string("  ") + kTimes + "70");
  }
  return check::report();
}
