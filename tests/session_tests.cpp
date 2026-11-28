// Session: tabs, filter hook, counts, selection, next/prev, on_finished,
// favourites, remove/undo.

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "core/session.hpp"
#include "support/check.hpp"

using namespace modconductor;
namespace fs = std::filesystem;

namespace {

Track make(const std::string& type, const std::string& name) {
  Track t;
  t.type = type;
  t.path = fs::path("/music") / name;
  t.title = name;
  t.nch = 4;
  t.duration_s = 60.0;
  return t;
}

// Deliberately unsorted; the session orders them xm, mod, s3m, it.
std::vector<Track> sample_tracks() {
  return {
      make("it", "f.it"),    // id 0
      make("mod", "c.mod"),  // id 1
      make("xm", "b.xm"),    // id 2
      make("s3m", "e.s3m"),  // id 3
      make("xm", "a.xm"),    // id 4
      make("mod", "d.mod"),  // id 5
  };
}

std::vector<std::string> titles(const Session& s, const std::vector<TrackId>& ids) {
  std::vector<std::string> out;
  for (TrackId id : ids) out.push_back(s.track(id)->title);
  return out;
}

using Names = std::vector<std::string>;

TrackId id_of(const Session& s, const std::string& title) {
  for (const Track& t : s.tracks())
    if (t.title == title) return t.id;
  return static_cast<TrackId>(-1);
}

}  // namespace

int main() {
  // --- construction, order, favourites from paths ---------------------------------
  {
    const std::vector<fs::path> favs = {"/music/a.xm", "/music/./e.s3m", "/elsewhere/gone.mod"};
    Session s(sample_tracks(), favs);
    CHECK_EQ(s.tracks().size(), std::size_t{6});
    for (std::size_t i = 0; i < s.tracks().size(); ++i) CHECK_EQ(s.tracks()[i].id, i);
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "b.xm", "c.mod", "d.mod", "e.s3m", "f.it"}));
    CHECK(s.is_fav(id_of(s, "a.xm")));
    CHECK(s.is_fav(id_of(s, "e.s3m")));
    CHECK(!s.is_fav(id_of(s, "b.xm")));

    // Unmatched favourites survive a save.
    const auto paths = s.favourite_paths();
    CHECK_EQ(paths.size(), std::size_t{3});
    CHECK(std::find(paths.begin(), paths.end(), fs::path("/elsewhere/gone.mod")) != paths.end());

    // --- tabs and counts -------------------------------------------------------------
    TabCounts c = s.counts();
    CHECK_EQ(c.all, std::size_t{6});
    CHECK_EQ(c.favs, std::size_t{2});
    CHECK_EQ(c.all_total, std::size_t{6});
    CHECK_EQ(c.favs_total, std::size_t{2});

    s.set_tab(PlaylistTab::Favs);
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "e.s3m"}));
    s.set_tab(PlaylistTab::All);
    CHECK_EQ(s.visible().size(), std::size_t{6});

    // --- filter hook -------------------------------------------------------------------
    s.set_filter([](const Track& t) { return t.type == "xm" || t.type == "s3m"; });
    CHECK(s.has_filter());
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "b.xm", "e.s3m"}));
    c = s.counts();
    CHECK_EQ(c.all, std::size_t{3});
    CHECK_EQ(c.favs, std::size_t{2});
    CHECK_EQ(c.all_total, std::size_t{6});
    CHECK_EQ(c.favs_total, std::size_t{2});
    s.set_filter([](const Track& t) { return t.type == "mod"; });
    c = s.counts();
    CHECK_EQ(c.all, std::size_t{2});
    CHECK_EQ(c.favs, std::size_t{0});
    CHECK_EQ(c.all_total, std::size_t{6});
    CHECK_EQ(c.favs_total, std::size_t{2});
    s.set_tab(PlaylistTab::Favs);
    CHECK(s.visible().empty());
    CHECK(!s.selected());
    s.set_tab(PlaylistTab::All);
    s.set_filter(nullptr);
    CHECK(!s.has_filter());
    CHECK_EQ(s.visible().size(), std::size_t{6});
    CHECK_EQ(s.counts().all, std::size_t{6});
  }

  // --- selection --------------------------------------------------------------------
  {
    Session s(sample_tracks());
    REQUIRE(s.selected().has_value());
    CHECK_EQ(s.track(*s.selected())->title, std::string("a.xm"));
    s.move_selection(-5);
    CHECK_EQ(*s.selected_index(), std::size_t{0});
    s.move_selection(3);
    CHECK_EQ(s.track(*s.selected())->title, std::string("d.mod"));
    s.move_selection(100);
    CHECK_EQ(*s.selected_index(), std::size_t{5});

    // The selected track survives a filter that keeps it; its index follows.
    CHECK(s.select(id_of(s, "e.s3m")));
    s.set_filter([](const Track& t) { return t.type != "xm"; });
    CHECK_EQ(s.track(*s.selected())->title, std::string("e.s3m"));
    CHECK_EQ(*s.selected_index(), std::size_t{2});

    // A filter that hides it clamps the index.
    s.set_filter([](const Track& t) { return t.type == "xm"; });
    CHECK_EQ(*s.selected_index(), std::size_t{1});
    CHECK_EQ(s.track(*s.selected())->title, std::string("b.xm"));
    CHECK(!s.select(id_of(s, "f.it")));  // not visible
    s.set_filter(nullptr);
    CHECK_EQ(s.track(*s.selected())->title, std::string("b.xm"));
  }

  // --- next / prev with wrap ---------------------------------------------------------
  {
    Session s(sample_tracks());
    CHECK(!s.playing());
    CHECK_EQ(s.track(*s.next())->title, std::string("a.xm"));  // nothing playing: first
    CHECK_EQ(s.track(*s.prev())->title, std::string("f.it"));  // wraps backwards
    CHECK_EQ(s.track(*s.playing())->title, std::string("f.it"));
    CHECK_EQ(s.track(*s.next())->title, std::string("a.xm"));  // wraps forwards
    CHECK_EQ(s.track(*s.next())->title, std::string("b.xm"));

    // Visible list while the playing track is in it.
    s.set_filter([](const Track& t) { return t.type == "xm" || t.type == "it"; });
    CHECK_EQ(s.track(*s.next())->title, std::string("f.it"));
    CHECK_EQ(s.track(*s.next())->title, std::string("a.xm"));

    // Full list when the playing track is filtered out.
    s.set_playing(id_of(s, "c.mod"));
    CHECK_EQ(s.track(*s.next())->title, std::string("d.mod"));
    s.set_playing(id_of(s, "c.mod"));
    CHECK_EQ(s.track(*s.prev())->title, std::string("b.xm"));

    Session empty({});
    CHECK(!empty.next());
    CHECK(!empty.prev());
    CHECK(!empty.on_finished(1));
  }

  // --- on_finished once per generation ------------------------------------------------
  {
    Session s(sample_tracks());
    s.set_playing(id_of(s, "a.xm"));
    CHECK_EQ(s.track(*s.on_finished(1))->title, std::string("b.xm"));
    CHECK(!s.on_finished(1));
    CHECK(!s.on_finished(1));
    CHECK_EQ(s.track(*s.playing())->title, std::string("b.xm"));
    CHECK_EQ(s.track(*s.on_finished(2))->title, std::string("c.mod"));

    s.set_mode(PlayMode::LoopSong);
    CHECK(s.mode() == PlayMode::LoopSong);
    CHECK_EQ(s.track(*s.on_finished(3))->title, std::string("c.mod"));
    CHECK(!s.on_finished(3));
    s.toggle_mode();
    CHECK(s.mode() == PlayMode::NextWrap);
    s.set_playing(id_of(s, "f.it"));
    CHECK_EQ(s.track(*s.on_finished(4))->title, std::string("a.xm"));  // wraps
  }

  // --- favourites ----------------------------------------------------------------------
  {
    Session s(sample_tracks());
    const TrackId c = id_of(s, "c.mod");
    s.toggle_fav(c);
    CHECK(s.is_fav(c));
    CHECK_EQ(s.counts().favs, std::size_t{1});
    s.set_tab(PlaylistTab::Favs);
    CHECK(titles(s, s.visible()) == (Names{"c.mod"}));
    CHECK_EQ(*s.selected(), c);
    s.toggle_fav(c);
    CHECK(!s.is_fav(c));
    CHECK(s.visible().empty());
    CHECK(!s.selected());
    CHECK(s.favourite_paths().empty());
    s.toggle_fav(c);
    CHECK(s.favourite_paths() == (std::vector<fs::path>{"/music/c.mod"}));
  }

  // --- remove / undo at the old position -------------------------------------------------
  {
    Session s(sample_tracks(), std::vector<fs::path>{"/music/c.mod"});
    const TrackId c = id_of(s, "c.mod");
    const TrackId a = id_of(s, "a.xm");
    CHECK(s.select(c));
    CHECK(s.remove(c));
    CHECK(!s.remove(c));
    CHECK(s.is_removed(c));
    CHECK_EQ(s.undo_depth(), std::size_t{1});
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "b.xm", "d.mod", "e.s3m", "f.it"}));
    CHECK_EQ(s.track(*s.selected())->title, std::string("d.mod"));  // clamped to the same index
    TabCounts k = s.counts();
    CHECK_EQ(k.all_total, std::size_t{5});
    CHECK_EQ(k.favs_total, std::size_t{0});  // removed entries never count
    CHECK_EQ(s.tracks().size(), std::size_t{6});

    CHECK(s.remove(a));
    CHECK_EQ(s.undo_depth(), std::size_t{2});
    CHECK(s.undo());  // a.xm back first
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "b.xm", "d.mod", "e.s3m", "f.it"}));
    CHECK(s.undo());  // then c.mod at index 2
    CHECK(titles(s, s.visible()) == (Names{"a.xm", "b.xm", "c.mod", "d.mod", "e.s3m", "f.it"}));
    CHECK(!s.is_removed(c));
    CHECK(s.is_fav(c));
    CHECK_EQ(s.counts().favs_total, std::size_t{1});
    CHECK(!s.undo());
    CHECK_EQ(s.undo_depth(), std::size_t{0});
  }

  // --- removing the playing track --------------------------------------------------------
  {
    Session s(sample_tracks());
    const TrackId c = id_of(s, "c.mod");
    s.set_playing(c);
    CHECK(s.remove(c));
    CHECK_EQ(*s.playing(), c);  // keeps playing
    CHECK_EQ(s.track(*s.next())->title, std::string("d.mod"));  // continues from its old slot

    s.set_playing(c);
    s.undo();  // c.mod back in the list: next() walks from its own position
    CHECK_EQ(s.track(*s.next())->title, std::string("d.mod"));

    // prev from a removed playing track, with other removals in between.
    s.set_playing(c);
    CHECK(s.remove(c));
    CHECK(s.remove(id_of(s, "a.xm")));  // before the slot: shifts it
    CHECK(s.remove(id_of(s, "d.mod")));  // right after the slot
    CHECK_EQ(s.track(*s.prev())->title, std::string("b.xm"));
    s.set_playing(c);
    s.undo();          // d.mod back
    s.undo();          // a.xm back
    s.undo();          // c.mod back
    CHECK(titles(s, s.playlist()) == (Names{"a.xm", "b.xm", "c.mod", "d.mod", "e.s3m", "f.it"}));

    // Removing the entry right before the removed playing track, then undoing it.
    {
      Session u(sample_tracks());
      const TrackId b = id_of(u, "b.xm");
      u.set_playing(b);
      CHECK(u.remove(b));
      CHECK(u.remove(id_of(u, "a.xm")));
      CHECK(u.undo());  // a.xm back before b.xm's slot
      CHECK_EQ(u.track(*u.next())->title, std::string("c.mod"));
      u.set_playing(b);
      CHECK_EQ(u.track(*u.prev())->title, std::string("a.xm"));
    }

    // Same with the playing track last in the list.
    {
      Session u(sample_tracks());
      const TrackId f = id_of(u, "f.it");
      u.set_playing(f);
      CHECK(u.remove(f));
      CHECK(u.remove(id_of(u, "e.s3m")));
      CHECK(u.undo());  // e.s3m back before f.it's slot
      CHECK_EQ(u.track(*u.next())->title, std::string("a.xm"));  // wraps past f.it
      u.set_playing(f);
      CHECK_EQ(u.track(*u.prev())->title, std::string("e.s3m"));
    }

    // Last entry removed while playing: next wraps to the first.
    Session t(sample_tracks());
    const TrackId f = id_of(t, "f.it");
    t.set_playing(f);
    t.remove(f);
    CHECK_EQ(t.track(*t.next())->title, std::string("a.xm"));
  }

  return check::report();
}
