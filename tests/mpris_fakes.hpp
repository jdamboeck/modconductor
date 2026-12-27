#pragma once

// Shared by the MPRIS tests: a recording Commands and a few made-up tracks.

#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/session.hpp"
#include "ui/panel.hpp"

namespace mpris_test {

inline std::vector<modconductor::Track> tracks(int n) {
  std::vector<modconductor::Track> out;
  for (int i = 0; i < n; ++i) {
    modconductor::Track t;
    t.id = static_cast<modconductor::TrackId>(i);
    t.path = "/music/track " + std::to_string(i) + ".xm";
    t.title = "Track " + std::to_string(i);
    t.type = "xm";
    out.push_back(t);
  }
  return out;
}

class FakeCommands final : public modconductor::ui::Commands {
 public:
  std::vector<std::string> calls;
  std::vector<std::thread::id> threads;  // one per call

  void togglePause() override { log("togglePause"); }
  void seekOrder(int order) override { log("order " + std::to_string(order)); }
  void seekSeconds(double s) override { log("seek " + number(s)); }
  void setVolume(float v) override { log("volume " + number(v)); }
  void toggleLoop() override { log("toggleLoop"); }
  void play(modconductor::TrackId id) override { log("play " + std::to_string(id)); }
  void toggleFav(modconductor::TrackId) override { log("toggleFav"); }
  void remove(modconductor::TrackId) override { log("remove"); }
  void undo() override { log("undo"); }
  void setMute(int, bool) override { log("setMute"); }
  void solo(const std::vector<int>&) override { log("solo"); }
  void setFilter(std::string_view) override { log("setFilter"); }
  void setTab(modconductor::PlaylistTab) override { log("setTab"); }
  void quit() override { log("quit"); }

 private:
  static std::string number(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
  }
  void log(std::string s) {
    calls.push_back(std::move(s));
    threads.push_back(std::this_thread::get_id());
  }
};

}  // namespace mpris_test
