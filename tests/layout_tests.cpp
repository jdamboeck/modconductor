// computeLayout: tier ids and box corners against both snapshot sets, width and
// height sweeps, hard-coded reference rects, mapRows. Needs no song.

#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "support/check.hpp"
#include "ui/layout.hpp"

using namespace modconductor::ui;

namespace {

using Pos = std::pair<int, int>;  // {x, y}

// Decodes UTF-8 to code points (a malformed byte becomes U+FFFD).
std::vector<char32_t> decode(const std::string& s) {
  std::vector<char32_t> out;
  size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (n < 0 || i + n >= s.size() + (n == 0 ? 1 : 0)) {
      out.push_back(0xFFFD);
      ++i;
      continue;
    }
    char32_t cp = n == 0 ? c : (c & (0x3F >> n));
    for (int k = 1; k <= n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    out.push_back(cp);
    i += n + 1;
  }
  return out;
}

std::string fmt(const std::set<Pos>& s) {
  std::ostringstream os;
  for (auto& p : s) os << "(" << p.first << "," << p.second << ") ";
  return os.str();
}

std::string fmt(const Rect& r) {
  std::ostringstream os;
  os << "{" << r.x << "," << r.y << "," << r.w << "," << r.h << "}";
  return os.str();
}

void collectCorners(const Layout& L, std::set<Pos>& tl, std::set<Pos>& br) {
  auto add = [&](const Rect& r) {
    tl.insert({r.x, r.y});
    br.insert({r.right() - 1, r.bottom() - 1});
  };
  add(L.playlist);
  for (const auto& b : L.boxes)
    if (b) add(*b);
}

struct Size {
  int cols, rows;
  const char* tier;
};
const Size kSizes[] = {{44, 18, "T6"},  {64, 22, "T5"},  {96, 32, "T4"}, {120, 30, "T3"},
                       {140, 44, "T2"}, {160, 48, "T1"}, {180, 54, "T0"}};

std::string tierOf(int cols, int rows, int mr) { return computeLayout(cols, rows, mr).tier->id; }

void snapshotTests() {
  const std::string root = MODCONDUCTOR_SNAPSHOT_DIR;
  for (auto [dir, mr] : {std::pair{"4ch", 4}, std::pair{"18ch", 7}}) {
    for (const Size& sz : kSizes) {
      const std::string name = std::to_string(sz.cols) + "x" + std::to_string(sz.rows) + "_" + sz.tier;
      const std::string ctx = std::string(dir) + " " + name + " mapRows=" + std::to_string(mr);
      std::ifstream f(root + "/" + dir + "/" + name + ".txt");
      REQUIRE(f.good());
      std::set<Pos> tlFile, brFile;
      std::string line;
      int y = 0;
      while (std::getline(f, line)) {
        auto cps = decode(line);
        for (size_t x = 0; x < cps.size(); ++x) {
          if (cps[x] == U'┌') tlFile.insert({static_cast<int>(x), y});
          if (cps[x] == U'┘') brFile.insert({static_cast<int>(x), y});
        }
        ++y;
      }
      Layout L = computeLayout(sz.cols, sz.rows, mr);
      if (!CHECK_EQ(std::string(L.tier->id), std::string(sz.tier))) std::cerr << "  in " << ctx << "\n";
      std::set<Pos> tl, br;
      collectCorners(L, tl, br);
      if (!CHECK(tl == tlFile))
        std::cerr << "  " << ctx << ": top-left corners expected (file) " << fmt(tlFile) << "actual " << fmt(tl) << "\n";
      if (!CHECK(br == brFile))
        std::cerr << "  " << ctx << ": bottom-right corners expected (file) " << fmt(brFile) << "actual " << fmt(br)
                  << "\n";
    }
  }
  CHECK_EQ(computeLayout(44, 18, 4).playlist.w, 44);
}

struct Band {
  int lo, hi;
  const char* t;
};

void sweeps() {
  const Band widths[] = {{30, 59, "T6"},   {60, 69, "T5"},   {70, 103, "T4"},  {104, 109, "T2"},
                         {110, 111, "T4"}, {112, 155, "T2"}, {156, 161, "T1"}, {162, 300, "T0"}};
  for (int mr : {4, 7})
    for (const Band& b : widths)
      for (int c = b.lo; c <= b.hi; ++c) {
        const std::string got = tierOf(c, 60, mr);
        if (!CHECK_EQ(got, std::string(b.t))) std::cerr << "  width sweep cols=" << c << " mapRows=" << mr << "\n";
      }
  const Band h4[] = {{4, 6, "T6"}, {7, 20, "T5"}, {21, 30, "T3"}, {31, 120, "T0"}};
  const Band h7[] = {{4, 6, "T6"}, {7, 23, "T5"}, {24, 33, "T3"}, {34, 120, "T0"}};
  for (int pass = 0; pass < 2; ++pass) {
    const int mr = pass == 0 ? 4 : 7;
    const Band* bands = pass == 0 ? h4 : h7;
    for (int i = 0; i < 4; ++i)
      for (int r = bands[i].lo; r <= bands[i].hi; ++r) {
        const std::string got = tierOf(180, r, mr);
        if (!CHECK_EQ(got, std::string(bands[i].t))) std::cerr << "  height sweep rows=" << r << " mapRows=" << mr << "\n";
      }
  }
}

struct Expect {
  int cols, rows, mr;
  const char* tier;
  Rect pl;
  std::vector<std::pair<BoxId, Rect>> boxes;
};

void rects() {
  const BoxId M = BoxId::Map, I = BoxId::Inst, S = BoxId::Stage, H = BoxId::Harm, P = BoxId::Pulse, G = BoxId::Log;
  const std::vector<Expect> table = {
      {44, 18, 4, "T6", {0, 1, 44, 15}, {}},
      {44, 18, 7, "T6", {0, 1, 44, 15}, {}},
      {64, 22, 4, "T5", {0, 1, 30, 19}, {{M, {30, 1, 34, 19}}}},
      {64, 22, 7, "T5", {0, 1, 30, 19}, {{M, {30, 1, 34, 19}}}},
      {96, 32, 4, "T4", {0, 1, 34, 29}, {{M, {34, 1, 62, 18}}, {I, {34, 19, 62, 11}}}},
      {96, 32, 7, "T4", {0, 1, 34, 29}, {{M, {34, 1, 62, 17}}, {I, {34, 18, 62, 12}}}},
      {120, 30, 4, "T3", {0, 1, 42, 27}, {{M, {42, 1, 78, 16}}, {I, {42, 17, 40, 11}}, {S, {82, 17, 38, 11}}}},
      {120, 30, 7, "T3", {0, 1, 42, 27}, {{M, {42, 1, 78, 16}}, {I, {42, 17, 40, 11}}, {S, {82, 17, 38, 11}}}},
      {140, 44, 4, "T2", {0, 1, 42, 41},
       {{M, {42, 1, 98, 19}}, {I, {42, 20, 40, 22}}, {S, {82, 20, 58, 11}}, {P, {82, 31, 58, 11}}}},
      {140, 44, 7, "T2", {0, 1, 42, 41},
       {{M, {42, 1, 98, 17}}, {I, {42, 18, 40, 24}}, {S, {82, 18, 58, 13}}, {P, {82, 31, 58, 11}}}},
      {160, 48, 4, "T1", {0, 1, 42, 45},
       {{M, {42, 1, 118, 19}}, {I, {42, 20, 40, 26}}, {S, {82, 20, 34, 14}}, {H, {116, 20, 44, 14}},
        {P, {82, 34, 78, 12}}}},
      {160, 48, 7, "T1", {0, 1, 42, 45},
       {{M, {42, 1, 118, 17}}, {I, {42, 18, 40, 28}}, {S, {82, 18, 34, 15}}, {H, {116, 18, 44, 15}},
        {P, {82, 33, 78, 13}}}},
      {180, 54, 4, "T0", {0, 1, 42, 51},
       {{M, {42, 1, 138, 19}}, {I, {42, 20, 40, 32}}, {S, {82, 20, 54, 18}}, {H, {136, 20, 44, 18}},
        {P, {82, 38, 40, 14}}, {G, {122, 38, 58, 14}}}},
      {180, 54, 7, "T0", {0, 1, 42, 51},
       {{M, {42, 1, 138, 17}}, {I, {42, 18, 40, 34}}, {S, {82, 18, 54, 19}}, {H, {136, 18, 44, 19}},
        {P, {82, 37, 40, 15}}, {G, {122, 37, 58, 15}}}},
  };
  for (const Expect& e : table) {
    Layout L = computeLayout(e.cols, e.rows, e.mr);
    const std::string ctx = std::to_string(e.cols) + "x" + std::to_string(e.rows) + " mapRows=" + std::to_string(e.mr);
    if (!CHECK_EQ(std::string(L.tier->id), std::string(e.tier))) std::cerr << "  in " << ctx << "\n";
    if (!CHECK(L.playlist == e.pl))
      std::cerr << "  " << ctx << " playlist expected " << fmt(e.pl) << " got " << fmt(L.playlist) << "\n";
    size_t present = 0;
    for (const auto& b : L.boxes) present += b.has_value();
    if (!CHECK_EQ(present, e.boxes.size())) std::cerr << "  box count in " << ctx << "\n";
    for (const auto& [id, r] : e.boxes) {
      const auto& got = L.box(id);
      if (!CHECK(got.has_value())) {
        std::cerr << "  " << ctx << " missing box " << static_cast<int>(id) << "\n";
        continue;
      }
      if (!CHECK(*got == r))
        std::cerr << "  " << ctx << " box " << static_cast<int>(id) << " expected " << fmt(r) << " got " << fmt(*got)
                  << "\n";
    }
  }
}

void misc() {
  CHECK_EQ(mapRows(18, 7, false), 7);
  CHECK_EQ(mapRows(18, 7, true), 18);
  CHECK_EQ(mapRows(4, 4, false), 4);
  CHECK_EQ(mapRows(8, 3, false), 8);
  // mapMinH (27) > mapFullH (21): the reference clamp returns 21; std::clamp would be UB.
  Layout L = computeLayout(180, 80, 24);
  REQUIRE(L.box(BoxId::Map).has_value());
  CHECK_EQ(L.box(BoxId::Map)->h, 21);
  Rect r{2, 3, 4, 5};
  CHECK_EQ(r.right(), 6);
  CHECK_EQ(r.bottom(), 8);
  CHECK(r.contains(2, 3) && r.contains(5, 7) && !r.contains(6, 7) && !r.contains(5, 8) && !r.contains(1, 3));
  // Tiny terminal: T6 with a non-positive playlist height is returned unchanged.
  Layout t = computeLayout(10, 2, 4);
  CHECK_EQ(std::string(t.tier->id), std::string("T6"));
  CHECK_EQ(t.playlist.h, -1);
}

}  // namespace

int main() {
  snapshotTests();
  sweeps();
  rects();
  misc();
  return check::report();
}
