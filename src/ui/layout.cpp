#include "ui/layout.hpp"

#include <algorithm>
#include <cmath>

namespace modconductor::ui {

namespace {

// Minimums from MIN in layoutcore.js.
constexpr int kMinMap = 30, kMinInst = 40, kMinStage = 30, kMinHarm = 44, kMinPulse = 30,
              kMinLog = 40, kMinPulseW = 40, kMinInstH = 11, kMinStageH = 10, kMinPulseH = 11;

// engine.js clamp. Deliberately not std::clamp: when a > b (mapRows >= 19) the
// reference returns b, and std::clamp would be UB.
int clampRef(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

// Math.round for the non-negative values used here.
int jsRound(double x) { return static_cast<int>(std::floor(x + 0.5)); }

bool has(const Tier& t, BoxId id) { return std::find(t.set.begin(), t.set.end(), id) != t.set.end(); }

}  // namespace

const std::vector<Tier>& tiers() {
  static const std::vector<Tier> t = {
      {"T0", "full", {BoxId::Map, BoxId::Inst, BoxId::Stage, BoxId::Harm, BoxId::Pulse, BoxId::Log}},
      {"T1", "no event log", {BoxId::Map, BoxId::Inst, BoxId::Stage, BoxId::Harm, BoxId::Pulse}},
      {"T2", "no harmony", {BoxId::Map, BoxId::Inst, BoxId::Stage, BoxId::Pulse}},
      {"T3", "no pulse", {BoxId::Map, BoxId::Inst, BoxId::Stage}},
      {"T4", "no stereo stage", {BoxId::Map, BoxId::Inst}},
      {"T5", "no instruments", {BoxId::Map}},
      {"T6", "playlist + now playing", {}},
  };
  return t;
}

int mapRows(int nch, int ngroups, bool expanded) { return (nch <= 8 || expanded) ? nch : ngroups; }

Layout computeLayout(int cols, int rows, int mapRowsIn) {
  const int nch = mapRowsIn;
  const int hh = rows - 3;
  const int PLW = cols >= 110 ? 42 : cols >= 84 ? 34 : 30;
  const int mw = cols - PLW;
  const int mapMinH = 3 + nch;
  const int mapFullH = std::min(21, 3 + nch * (nch <= 4 ? 4 : nch <= 8 ? 2 : 1));

  Layout out;
  out.cols = cols;
  out.rows = rows;

  const auto& all = tiers();
  for (const Tier& C : all) {
    if (C.set.empty()) {
      out.tier = &C;
      out.playlist = {0, 1, cols, hh};
      return out;
    }
    const bool sInst = has(C, BoxId::Inst), sStage = has(C, BoxId::Stage), sHarm = has(C, BoxId::Harm),
               sPulse = has(C, BoxId::Pulse), sLog = has(C, BoxId::Log);

    const int mapNeed = C.set.size() == 1 ? 4 : mapMinH;
    if (mw < kMinMap || hh < mapNeed) continue;
    const int instW = sInst ? kMinInst : 0;
    const int R = mw - instW;
    const int rightW = std::max(sStage ? kMinStage + (sHarm ? kMinHarm : 0) : 0,
                                sPulse ? (sLog ? kMinPulseW + kMinLog : kMinPulse) : 0);
    if (sInst && mw < kMinInst) continue;
    if (rightW && R < rightW) continue;
    const int rightH = (sStage ? kMinStageH : 0) + (sPulse ? kMinPulseH : 0);
    const int bottomNeed = std::max(sInst ? kMinInstH : 0, rightH);
    if (hh - bottomNeed < mapNeed) continue;

    // fits: hand out the space
    const int mx = PLW;
    const int mapH = bottomNeed ? clampRef(hh - bottomNeed, std::min(mapNeed, hh - bottomNeed), mapFullH) : hh;
    auto set = [&](BoxId id, Rect r) { out.boxes[static_cast<int>(id)] = r; };
    set(BoxId::Map, {mx, 1, mw, mapH});
    const int by = 1 + mapH;
    const int BH = hh - mapH;
    if (sInst) set(BoxId::Inst, {mx, by, rightW ? instW : mw, BH});
    if (rightW) {
      const int rx = mx + instW;
      const int pH = sPulse ? (sStage ? clampRef(jsRound(BH * 0.45), kMinPulseH, 15) : BH) : 0;
      const int tH = BH - pH;
      if (sStage) {
        const int hw = sHarm ? std::max(kMinHarm, jsRound(R * 0.42)) : 0;
        set(BoxId::Stage, {rx, by, R - hw, tH});
        if (sHarm) set(BoxId::Harm, {rx + R - hw, by, hw, tH});
      }
      if (sPulse) {
        const int lw = sLog ? R - kMinPulseW : 0;
        set(BoxId::Pulse, {rx, by + tH, R - lw, pH});
        if (sLog) set(BoxId::Log, {rx + R - lw, by + tH, lw, pH});
      }
    }
    out.tier = &C;
    out.playlist = {0, 1, PLW, hh};
    return out;
  }
  // Unreachable: the last tier always returns.
  out.tier = &all.back();
  out.playlist = {0, 1, cols, hh};
  return out;
}

}  // namespace modconductor::ui
