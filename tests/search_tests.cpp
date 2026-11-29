// Playlist search matcher: parse_query, fold, matches, make_filter through a Session.

#include <filesystem>
#include <string>
#include <vector>

#include "core/search.hpp"
#include "core/session.hpp"
#include "support/check.hpp"

using namespace modconductor;

namespace {

struct Seed {
  const char* title;
  const char* artist;
  const char* type;
  const char* file;
  bool fav;
};

const Seed kSeed[] = {
    {"Cydonian Sky", "dubmood", "xm", "lib/dubmood/cydonian.xm", true},
    {"Songs from the synthetic style", "", "xm", "lib/misc/synthetic.xm", false},
    {"space_debris", "Captain", "mod", "lib/captain/space_debris.mod", false},
    {"Elysium", "Jester", "mod", "lib/jester/elysium.mod", true},
    {"Stardust Memories", "Jester", "mod", "lib/jester/stardust.mod", false},
    {"Hybrid Song", "Jester", "mod", "lib/jester/hybrid.mod", false},
    {"Guitar Slinger", "Jogeir Liljedahl", "mod", "lib/jogeir/guitar.mod", false},
    {"Klisje paa klisje", "Jogeir Liljedahl", "mod", "lib/jogeir/klisje.mod", false},
    {"Aryx", "Karsten Obarski", "mod", "lib/obarski/aryx.mod", false},
    {"Enigma", "Tip & Firefox", "mod", "lib/tip/enigma.mod", false},
    {"Cream of the Earth", "Romeo Knight", "mod", "lib/romeo/cream.mod", false},
    {"Second Reality", "Purple Motion", "s3m", "lib/pm/second.s3m", true},
    {"Unreal ][", "Purple Motion", "s3m", "lib/pm/unreal.s3m", false},
    {"Satellite One", "Purple Motion", "s3m", "lib/pm/satellite.s3m", false},
    {"Starshine", "Purple Motion", "s3m", "lib/pm/starshine.s3m", false},
    {"Catch That Goblin!!", "Skaven", "s3m", "lib/skaven/goblin.s3m", false},
    {"Ice Frontier", "Skaven", "s3m", "lib/skaven/ice.s3m", false},
    {"Point of Departure", "Necros", "s3m", "lib/necros/point.s3m", false},
};

std::filesystem::path seedPath(const Seed& s) { return std::filesystem::path("/") / s.file; }

std::vector<Track> seedTracks() {
  std::vector<Track> v;
  for (const Seed& s : kSeed) {
    Track t;
    t.id = v.size();
    t.path = seedPath(s);
    t.title = s.title;
    t.artist = s.artist;
    t.type = s.type;
    v.push_back(t);
  }
  return v;
}

Session makeSession() {
  std::vector<std::filesystem::path> favs;
  for (const Seed& s : kSeed)
    if (s.fav) favs.push_back(seedPath(s));
  return Session(seedTracks(), favs);
}

std::size_t count(const std::vector<Track>& tracks, std::string_view q) {
  auto f = make_filter(q, tracks);
  std::size_t n = 0;
  for (const Track& t : tracks) n += f(t) ? 1 : 0;
  return n;
}

void filterOn(Session& s, std::string_view q) { s.set_filter(make_filter(q, s.tracks())); }

}  // namespace

int main() {
  // parse_query
  {
    auto q = parse_query("  purple   STAR ");
    CHECK_EQ(q.terms.size(), std::size_t(2));
    CHECK_EQ(q.terms[0], std::string("purple"));
    CHECK_EQ(q.terms[1], std::string("star"));
    CHECK(parse_query("").empty());
    CHECK(parse_query("   ").empty());
  }
  // fold
  CHECK_EQ(fold("AbC"), std::string("abc"));
  CHECK_EQ(fold("\xC3\x84"), std::string("\xC3\xA4"));  // A-diaeresis -> a-diaeresis
  CHECK_EQ(fold("\xC3\xA4"), std::string("\xC3\xA4"));
  CHECK_EQ(fold("\xC3\x97"), std::string("\xC3\x97"));  // multiplication sign unchanged
  CHECK_EQ(fold("\xC3\x9E"), std::string("\xC3\xBE"));  // Thorn
  CHECK_EQ(fold("\xE2\x82\xAC"), std::string("\xE2\x82\xAC"));
  CHECK_EQ(fold("\xC3"), std::string("\xC3"));  // truncated sequence is kept
  CHECK_EQ(fold("\xC3" "A"), std::string("\xC3" "a"));  // stray lead byte does not hide ASCII

  const std::vector<Track> tracks = seedTracks();
  CHECK_EQ(count(tracks, ""), std::size_t(18));
  CHECK_EQ(count(tracks, "   "), std::size_t(18));
  CHECK_EQ(count(tracks, "STAR"), std::size_t(2));
  CHECK_EQ(count(tracks, "purple star"), std::size_t(1));
  CHECK_EQ(count(tracks, "star purple"), std::size_t(1));
  CHECK_EQ(count(tracks, "  purple   star  "), std::size_t(1));
  CHECK_EQ(count(tracks, "elysium.mod"), std::size_t(1));
  CHECK_EQ(count(tracks, "ELYSIUM.MOD"), std::size_t(1));
  CHECK_EQ(count(tracks, "lib/"), std::size_t(0));  // only the basename is searched
  CHECK_EQ(count(tracks, "nomatch"), std::size_t(0));
  CHECK_EQ(count(tracks, "mod purple"), std::size_t(0));
  CHECK_EQ(count(tracks, "]["), std::size_t(1));

  // matches() agrees with make_filter
  CHECK(matches(parse_query("jester elysium"), tracks[3]));
  CHECK(!matches(parse_query("jester elysium"), tracks[4]));
  CHECK(matches(parse_query(""), tracks[0]));
  // a term does not match across fields (title | artist)
  CHECK(!matches(parse_query("elysiumjester"), tracks[3]));

  // Latin-1 pair
  {
    std::vector<Track> v(2);
    v[0].id = 0;
    v[0].path = "/x/a.mod";
    v[0].title = "B\xC3\xA4r";  // Bar with a-diaeresis
    v[1].id = 1;
    v[1].path = "/x/b.mod";
    v[1].title = "\xC3\x84sche";  // A-diaeresis + sche
    CHECK_EQ(count(v, "\xC3\x84r"), std::size_t(1));
    CHECK_EQ(count(v, "\xC3\xA4sche"), std::size_t(1));
    CHECK_EQ(count(v, "\xC3\xA4"), std::size_t(2));
    CHECK_EQ(count(v, "\xC3\x84"), std::size_t(2));
  }

  // Empty title / artist: matching still works on the file name
  {
    std::vector<Track> v(1);
    v[0].path = "/x/zed.xm";
    CHECK_EQ(count(v, "zed"), std::size_t(1));
    CHECK_EQ(count(v, "zed other"), std::size_t(0));
  }

  // Through a Session
  {
    Session s = makeSession();
    CHECK_EQ(s.counts().all, std::size_t(18));
    CHECK_EQ(s.counts().favs, std::size_t(3));

    filterOn(s, "purple");
    CHECK_EQ(s.counts().all, std::size_t(4));
    CHECK_EQ(s.counts().favs, std::size_t(1));
    CHECK_EQ(s.counts().all_total, std::size_t(18));
    CHECK_EQ(s.counts().favs_total, std::size_t(3));

    filterOn(s, "jester");
    CHECK_EQ(s.counts().all, std::size_t(3));
    CHECK_EQ(s.counts().favs, std::size_t(1));
    CHECK_EQ(s.counts().all_total, std::size_t(18));
    CHECK_EQ(s.counts().favs_total, std::size_t(3));

    filterOn(s, "");
    CHECK_EQ(s.counts().all, std::size_t(18));
    CHECK_EQ(s.counts().favs, std::size_t(3));

    filterOn(s, "elysium.mod");
    CHECK_EQ(s.counts().all, std::size_t(1));

    // favs tab with a filter
    filterOn(s, "jester");
    s.set_tab(PlaylistTab::Favs);
    CHECK_EQ(s.visible().size(), std::size_t(1));
    s.set_tab(PlaylistTab::All);

    // delete and undo while filtered
    filterOn(s, "jester");
    bool found = false;
    TrackId favId = 0;
    for (TrackId id : s.visible()) {
      if (s.is_fav(id)) {
        found = true;
        favId = id;
      }
    }
    CHECK(found);
    CHECK(s.remove(favId));
    CHECK_EQ(s.counts().all, std::size_t(2));
    CHECK_EQ(s.counts().favs, std::size_t(0));
    CHECK_EQ(s.counts().all_total, std::size_t(17));
    CHECK_EQ(s.counts().favs_total, std::size_t(2));
    CHECK(s.undo());
    CHECK_EQ(s.counts().all, std::size_t(3));
    CHECK_EQ(s.counts().favs, std::size_t(1));
    CHECK_EQ(s.counts().all_total, std::size_t(18));
    CHECK_EQ(s.counts().favs_total, std::size_t(3));
  }

  return check::report();
}
