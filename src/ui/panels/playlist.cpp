// Playlist panel (issue 2.1). Port of drawPlaylistX (docs/design/reference/playlist4.js,
// lines 22-76 and 97-99); the now-playing card (lines 77-96) is drawNowPlaying (2.2).

#include "ui/panels/playlist.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/cli_args.hpp"
#include "core/library.hpp"
#include "ui/panels/now_playing.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {
namespace {

int roundHalfUp(double v) { return static_cast<int>(std::floor(v + 0.5)); }

// While a load is in flight m.song still belongs to m.shown, not to the playing track.
bool songIsPlaying(const FrameModel& m) {
  const std::optional<TrackId> playing = m.session.playing();
  return m.song && playing && (!m.shown || *m.shown == *playing);
}
int songChannels(const FrameModel& m) { return m.song ? m.song->nch : 0; }

std::string upper(std::string s) {
  for (char& c : s) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return s;
}

// Cells a text occupies on the grid (wide glyphs take 2).
int cpCount(std::string_view s) { return displayWidth(s); }

PlaylistTab activeTab(const FrameModel& m) { return m.session ? m.session.tab() : m.ui.tab; }

// Tabs row geometry, shared by draw and hitTest.
struct TabsGeom {
  int x0 = 0, len0 = 0;  // " all N "
  int x1 = 0, len1 = 0;  // " * favs N "
  int end = 0;           // first column after the tabs
  std::string l0, l1;
  // The right slot (hint or kept query): [slot_x0, slot_x1]; empty when slot is empty.
  int slot_x0 = 0, slot_x1 = -1;
  std::string slot;  // drawn right-aligned, ending at slot_x1
  bool slot_is_query = false;
};

TabsGeom tabsGeom(const Rect& r, const FrameModel& m) {
  TabsGeom t;
  const TabCounts c = m.session.counts();
  t.l0 = " all " + std::to_string(c.all) + " ";
  t.l1 = " * favs " + std::to_string(c.favs) + " ";
  t.len0 = static_cast<int>(t.l0.size());
  t.len1 = static_cast<int>(t.l1.size());
  t.x0 = r.x + 2;
  t.x1 = t.x0 + t.len0 + 1;
  t.end = t.x1 + t.len1;
  const int xr = r.x + r.w - 3;
  if (!m.ui.search_editing && !m.ui.search_query.empty()) {
    const int free_w = xr - (t.end + 2) + 1;
    t.slot_is_query = true;
    if (free_w < 3) {
      t.slot = "/";
    } else {
      t.slot = "/ " + m.ui.search_query;
      if (cpCount(t.slot) > free_w) {
        // Keep at most free_w - 1 cells (never splitting a wide glyph) and an ellipsis.
        std::size_t i = 0;
        int cells = 0;
        while (i < t.slot.size()) {
          std::size_t j = i;
          decodeUtf8(t.slot, j);
          const int gw = displayWidth(std::string_view(t.slot).substr(i, j - i));
          if (cells + gw > free_w - 1) break;
          cells += gw;
          i = j;
        }
        t.slot = t.slot.substr(0, i) + "…";
      }
    }
    t.slot_x1 = xr;
    t.slot_x0 = xr - cpCount(t.slot) + 1;
  } else if (!m.ui.search_editing && r.w >= 38) {
    t.slot = "/ search";
    t.slot_x1 = xr;
    t.slot_x0 = xr - 7;
  }
  return t;
}

std::string removedLead(std::size_t depth) { return "removed " + std::to_string(depth) + " · "; }

std::optional<std::size_t> indexOf(const std::vector<TrackId>& v, TrackId id) {
  const auto it = std::find(v.begin(), v.end(), id);
  if (it == v.end()) return std::nullopt;
  return static_cast<std::size_t>(it - v.begin());
}

// The effective selection: pl_sel when visible; else the visible entry nearest to
// it in playlist order; else the first visible entry.
std::optional<TrackId> resolveSel(const FrameModel& m) {
  const auto& vis = m.session.visible();
  if (vis.empty()) return std::nullopt;
  if (!m.ui.pl_sel) return vis.front();
  const TrackId want = *m.ui.pl_sel;
  if (indexOf(vis, want)) return want;
  const auto& list = m.session.playlist();
  const auto pit = std::find(list.begin(), list.end(), want);
  if (pit == list.end()) return vis.front();
  const std::size_t p = static_cast<std::size_t>(pit - list.begin());
  std::optional<std::size_t> prev_pos, next_pos;
  std::optional<TrackId> prev_id, next_id;
  std::size_t j = 0;
  for (std::size_t i = 0; i < list.size() && j < vis.size(); ++i) {
    if (list[i] != vis[j]) continue;
    if (i < p) {
      prev_pos = i;
      prev_id = vis[j];
    } else {
      next_pos = i;
      next_id = vis[j];
      break;
    }
    ++j;
  }
  if (prev_pos && next_pos) return (p - *prev_pos) <= (*next_pos - p) ? prev_id : next_id;
  if (prev_pos) return prev_id;
  if (next_pos) return next_id;
  return vis.front();
}

// The entry the selection moves to when `id` leaves the visible list.
std::optional<TrackId> neighbour(const FrameModel& m, TrackId id) {
  const auto& vis = m.session.visible();
  const auto i = indexOf(vis, id);
  if (!i) return std::nullopt;
  if (*i + 1 < vis.size()) return vis[*i + 1];
  if (*i > 0) return vis[*i - 1];
  return std::nullopt;
}

int clampScroll(int sc, int vis, int lines) { return clamp(sc, 0, std::max(0, lines - vis)); }

// Scrolls so that both lines of the entry starting at `first_line` are in view.
void keepInView(int first_line, int nlines, int vis, UiState& ui) {
  if (vis < 3) return;
  int sc = clampScroll(ui.pl_scroll, vis, nlines);
  if (first_line == 1) sc = 0;  // the first entry shows its group header
  if (first_line < sc) sc = first_line;
  if (first_line + 2 > sc + vis) sc = first_line + 2 - vis;
  ui.pl_scroll = clampScroll(sc, vis, nlines);
}

Action panelAction(int code, int a = 0, int b = 0, bool capture = false) {
  Action x;
  x.kind = Action::Kind::Panel;
  x.owner = PanelId::Playlist;
  x.code = code;
  x.a = a;
  x.b = b;
  x.capture = capture;
  return x;
}

}  // namespace

// --- pure helpers ----------------------------------------------------------------

std::vector<PlLine> flattenPlaylist(std::span<const TrackId> visible, std::span<const Track> tracks) {
  std::vector<PlLine> out;
  out.reserve(visible.size() * 2 + 8);
  std::size_t i = 0;
  while (i < visible.size()) {
    const std::string& type = tracks[visible[i]].type;
    std::size_t j = i;
    while (j < visible.size() && tracks[visible[j]].type == type) ++j;
    PlLine h;
    h.kind = PlLine::Kind::Header;
    h.type = type;
    h.n = static_cast<int>(j - i);
    out.push_back(std::move(h));
    for (std::size_t k = i; k < j; ++k) {
      PlLine l;
      l.id = visible[k];
      l.kind = PlLine::Kind::Line1;
      out.push_back(l);
      l.kind = PlLine::Kind::Line2;
      out.push_back(l);
    }
    i = j;
  }
  return out;
}

int playlistVisibleLines(int h, int nch) {
  const int vis = h - 4 - nowPlayingCardHeight(h, nch);
  return vis < 3 ? 0 : vis;
}

PlaylistBar playlistBar(int vis, int lines, int scroll) {
  PlaylistBar b;
  b.maxS = std::max(0, lines - vis);
  b.trackH = vis - 2;
  const int sc = clamp(scroll, 0, b.maxS);
  b.th = b.maxS ? std::max(2, roundHalfUp(static_cast<double>(b.trackH) * vis / lines)) : b.trackH;
  b.ty = b.maxS ? roundHalfUp(static_cast<double>(b.trackH - b.th) * sc / b.maxS) : 0;
  return b;
}

const PlaylistPanel::Flat& PlaylistPanel::flat(const FrameModel& m) const {
  const auto& vis = m.session.visible();
  std::uint64_t key = 1469598103934665603ull;
  auto mix64 = [&key](std::uint64_t v) {
    key ^= v;
    key *= 1099511628211ull;
  };
  mix64(vis.size());
  mix64(reinterpret_cast<std::uintptr_t>(m.session.get()));
  for (TrackId id : vis) mix64(id);
  if (!flat_.valid || flat_.key != key) {
    flat_.key = key;
    flat_.valid = true;
    flat_.lines = flattenPlaylist(vis, m.session.tracks());
    flat_.first_line.assign(vis.size(), 0);
    std::size_t e = 0;
    for (std::size_t i = 0; i < flat_.lines.size(); ++i) {
      if (flat_.lines[i].kind == PlLine::Kind::Line1 && e < vis.size()) flat_.first_line[e++] = static_cast<int>(i);
    }
  }
  return flat_;
}

// --- draw ------------------------------------------------------------------------

void PlaylistPanel::draw(CellGrid& g, const Rect& r, const FrameModel& m) const {
  if (!drawable(r)) return;
  ClipScope clip(g, ClipRect{r.x, r.y, r.w, r.h});
  const SessionView& s = m.session;
  const int x = r.x, y = r.y, w = r.w, h = r.h;

  const std::size_t total = s.playlist().size();
  const std::string right = std::to_string(total) + (total == 1 ? " module" : " modules");
  g.box(x, y, w, h, "Playlist", m.ui.focus == Focus::Playlist ? pal::acc : pal::line, pal::acc, right);

  // Tabs row, or the search line while editing.
  const TabCounts counts = s.counts();
  const PlaylistTab tab = activeTab(m);
  if (m.ui.search_editing) {
    g.text(x + 2, y + 1, "/", pal::acc);
    const std::size_t n = tab == PlaylistTab::Favs ? counts.favs : counts.all;
    const std::size_t t = tab == PlaylistTab::Favs ? counts.favs_total : counts.all_total;
    const std::string nt = std::to_string(n) + " of " + std::to_string(t);
    g.rtext(x + w - 3, y + 1, nt, pal::dim);
    const int first_nt = x + w - 3 - static_cast<int>(nt.size()) + 1;
    const int iw = first_nt - 1 - (x + 4);
    if (iw > 0) m.ui.search.draw(g, x + 4, y + 1, iw, pal::fg, pal::bg, pal::acc);
  } else {
    const TabsGeom t = tabsGeom(r, m);
    const bool on0 = tab == PlaylistTab::All;
    g.text(t.x0, y + 1, t.l0, on0 ? pal::bg : pal::dim, on0 ? OptRgb(pal::acc) : OptRgb{});
    g.text(t.x1, y + 1, t.l1, !on0 ? pal::bg : pal::dim, !on0 ? OptRgb(pal::acc) : OptRgb{});
    if (!t.slot.empty()) g.rtext(t.slot_x1, y + 1, t.slot, t.slot_is_query ? pal::acc : pal::faint);
  }
  g.fill(x + 1, y + 2, w - 2, 1, U'─', pal::line);

  // List.
  const int nch = songChannels(m);
  const int vis = playlistVisibleLines(h, nch);
  const int top = y + 3;
  const Flat& f = flat(m);
  const int nlines = static_cast<int>(f.lines.size());
  const PlaylistBar bar = playlistBar(vis, nlines, m.ui.pl_scroll);
  const int sc = clampScroll(m.ui.pl_scroll, vis, nlines);
  const std::optional<TrackId> sel = resolveSel(m);
  const std::optional<TrackId> playing = s.playing();

  for (int i = 0; i < vis && sc + i < nlines; ++i) {
    const PlLine& L = f.lines[static_cast<std::size_t>(sc + i)];
    const int ly = top + i;
    if (L.kind == PlLine::Kind::Header) {
      const std::string name = upper(L.type);
      g.text(x + 2, ly, name, pal::faint);
      g.text(x + 3 + cpCount(name), ly, "·" + std::to_string(L.n), pal::faint);
      continue;
    }
    const Track* t = s.track(L.id);
    if (!t) continue;
    if (sel && *sel == L.id) g.bgfill(x + 1, ly, w - 3, 1, pal::sel);
    const bool is_playing = playing && *playing == L.id;
    if (L.kind == PlLine::Kind::Line1) {
      g.text(x + 2, ly, is_playing ? (m.snap.paused ? "=" : ">") : " ", pal::acc);
      g.text(x + 4, ly, clean_title(sanitize_utf8(t->title)), is_playing ? pal::hi : pal::fg, {}, w - 13);
      g.text(x + w - 8, ly, "*", s.is_fav(L.id) ? pal::fav : pal::faint);
      g.text(x + w - 6, ly, "x", pal::dim);
    } else {
      const std::string l2 = !t->artist.empty() ? clean_title(sanitize_utf8(t->artist)) : t->type + " · " + std::to_string(t->nch) + "ch";
      g.text(x + 4, ly, l2, pal::dim, {}, w - 18);
      double dur = t->duration_s;
      if (is_playing && songIsPlaying(m)) dur = m.song->duration_s;
      g.rtext(x + w - 5, ly, dur > 0 && std::isfinite(dur) ? fmtTime(dur) : std::string("··:··"), pal::dim);
    }
  }
  if (nlines == 0) {
    const bool filtered = s.has_filter() || !m.ui.search_query.empty();
    const char* msg = filtered                    ? "no matches · esc clears"
                      : tab == PlaylistTab::Favs ? "no favourites yet · press f"
                                                 : "playlist empty";
    g.text(x + 4, y + 4, msg, pal::dim);
  }

  // Scrollbar.
  if (vis >= 3) {
    const int sx = x + w - 2, track_top = top + 1;
    const Rgb arrow = bar.maxS ? pal::dim : pal::faint;
    g.set(sx, top, U'▲', arrow);
    g.set(sx, top + vis - 1, U'▼', arrow);
    for (int i = 0; i < bar.trackH; ++i) {
      const bool thumb = i >= bar.ty && i < bar.ty + bar.th;
      g.set(sx, track_top + i, thumb ? U'█' : U'│', thumb ? (bar.maxS ? pal::acc : pal::line) : pal::line);
    }
  }

  // Now-playing card (2.2): divider row, 5 card lines and the meter rows.
  Rect card{x, top + vis, w, 6 + nowPlayingMeterRows(h, nch)};
  card.h = std::min(card.h, (y + h - 2) - card.y);
  if (card.h > 0) drawNowPlaying(g, card, m);

  // Footer.
  const int fy = y + h - 2;
  if (fy > y + 2) {
    if (s.undo_depth() > 0) {
      const std::string lead = removedLead(s.undo_depth());
      g.text(x + 2, fy, lead, pal::dim);
      g.text(x + 2 + cpCount(lead), fy, "[u]ndo", pal::acc);
    } else if (m.ui.search_editing) {
      g.text(x + 2, fy, "enter keep · esc clear", pal::faint);
    } else {
      g.text(x + 2, fy, "f fav · d delete · ↑↓ move", pal::faint);
    }
  }
}

// --- hit test --------------------------------------------------------------------

Action PlaylistPanel::hitTest(const Rect& r, const MouseEvent& e, const FrameModel& m) const {
  if (!drawable(r)) return {};
  using MK = MouseEvent::Kind;
  const int x = r.x, y = r.y, w = r.w, h = r.h;
  const int vis = playlistVisibleLines(h, songChannels(m));
  const int top = y + 3;
  const Flat& f = flat(m);
  const int nlines = static_cast<int>(f.lines.size());
  const PlaylistBar bar = playlistBar(vis, nlines, m.ui.pl_scroll);
  const int sc = clampScroll(m.ui.pl_scroll, vis, nlines);

  if (e.kind == MK::Release) return {};
  if (e.kind == MK::Drag) {
    if (m.ui.drag.owner != PanelId::Playlist || m.ui.drag.kind != kPlThumb || vis < 3 || !bar.maxS) return {};
    const int range = bar.trackH - bar.th;
    if (range <= 0) {
      // No room for the thumb to travel: map the pointer row across the whole bar.
      const int i = clamp(e.y - top, 0, vis - 1);
      return panelAction(kPlScrollTo, clamp(roundHalfUp(static_cast<double>(i) * bar.maxS / (vis - 1)), 0, bar.maxS));
    }
    // Absolute mapping: the thumb centre follows the pointer row.
    const int ty = clamp(e.y - (y + 3 + 1) - bar.th / 2, 0, range);
    return panelAction(kPlScrollTo, clamp(roundHalfUp(static_cast<double>(ty) * bar.maxS / range), 0, bar.maxS));
  }
  if (e.kind == MK::WheelUp || e.kind == MK::WheelDown) {
    if (!r.contains(e.x, e.y) || vis < 3 || !bar.maxS) return {};
    return panelAction(kPlScroll, e.kind == MK::WheelUp ? -2 : 2);
  }
  if (!r.contains(e.x, e.y)) return {};

  const int px = e.x, py = e.y;
  if (py == y + 1) {  // tabs row
    if (m.ui.search_editing) return {};
    const TabsGeom t = tabsGeom(r, m);
    if (px >= t.x0 && px < t.x0 + t.len0) return panelAction(kPlTab, 0);
    if (px >= t.x1 && px < t.x1 + t.len1) return panelAction(kPlTab, 1);
    if (!t.slot.empty() && px >= t.slot_x0 && px <= t.slot_x1) return panelAction(kPlSearch);
    return {};
  }
  if (py == y + h - 2 && h - 2 > 2) {  // footer
    if (m.session.undo_depth() > 0) {
      const int u0 = x + 2 + cpCount(removedLead(m.session.undo_depth()));
      // A double-click must not repeat the action on the next entry or undo level.
      if (px >= u0 && px < u0 + 6) return e.clicks >= 2 ? Action{} : panelAction(kPlUndo);
    }
    return {};
  }
  if (vis < 3 || py < top || py >= top + vis) return {};

  if (px == x + w - 2) {  // scrollbar column
    if (py == top) return panelAction(kPlScroll, -2);
    if (py == top + vis - 1) return panelAction(kPlScroll, 2);
    if (!bar.maxS) return {};
    const int i = py - (top + 1);
    if (i < bar.ty) return panelAction(kPlPage, -1);
    if (i >= bar.ty + bar.th) return panelAction(kPlPage, 1);
    return panelAction(kPlThumb, sc, 0, true);
  }

  const int li = sc + (py - top);
  if (li >= nlines) return {};
  const PlLine& L = f.lines[static_cast<std::size_t>(li)];
  if (L.kind == PlLine::Kind::Header) return {};
  const int id = static_cast<int>(L.id);
  if (px >= x + 2 && px <= x + w - 10) {
    return panelAction(e.clicks >= 2 && e.kind == MK::Press ? kPlPlay : kPlSelect, id);
  }
  if (L.kind == PlLine::Kind::Line1) {
    if (e.clicks >= 2) return {};  // a double-click must not repeat fav/delete on the next entry
    if (px == x + w - 8) return panelAction(kPlFav, id);
    if (px == x + w - 6) return panelAction(kPlDelete, id);
  }
  return {};
}

// --- keys and actions ---------------------------------------------------------------

bool PlaylistPanel::onKey(const KeyEvent& e, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
  using K = KeyEvent::Key;
  const auto& ids = m.session.visible();
  const int vis = playlistVisibleLines(r.h, songChannels(m));
  const Flat& f = flat(m);
  const int nlines = static_cast<int>(f.lines.size());

  auto show = [&](std::size_t idx) {
    ui.pl_sel = ids[idx];
    keepInView(f.first_line[idx], nlines, vis, ui);
  };
  const auto sel = resolveSel(m);
  const auto idx = sel ? indexOf(ids, *sel) : std::nullopt;

  switch (e.key) {
    case K::Up:
    case K::Down: {
      if (!idx) return true;
      show(e.key == K::Up ? (*idx > 0 ? *idx - 1 : 0) : std::min(*idx + 1, ids.size() - 1));
      return true;
    }
    case K::Left:
    case K::Right: {
      if (!idx) return true;
      const auto tr = m.session.tracks();
      auto groupFirst = [&](std::size_t i) {
        while (i > 0 && tr[ids[i - 1]].type == tr[ids[i]].type) --i;
        return i;
      };
      const std::size_t first = groupFirst(*idx);
      if (e.key == K::Left) {
        show(first == 0 ? 0 : groupFirst(first - 1));
      } else {
        std::size_t nx = *idx;
        while (nx < ids.size() && tr[ids[nx]].type == tr[ids[*idx]].type) ++nx;
        if (nx < ids.size()) show(nx);
      }
      return true;
    }
    case K::Enter:
      if (sel) {
        ui.pl_sel = sel;
        cmd.play(*sel);
      }
      return true;
    case K::Char:
      if (e.ch == U'f') {
        if (sel) {
          ui.pl_sel = activeTab(m) == PlaylistTab::Favs ? neighbour(m, *sel) : sel;
          cmd.toggleFav(*sel);
        }
        return true;
      }
      if (e.ch == U'd') {
        if (sel) {
          ui.pl_sel = neighbour(m, *sel);
          cmd.remove(*sel);
        }
        return true;
      }
      if (e.ch == U'u') {
        apply(panelAction(kPlUndo), r, m, ui, cmd);
        return true;
      }
      return false;
    default: return false;
  }
}

void PlaylistPanel::apply(const Action& a, const Rect& r, const FrameModel& m, UiState& ui, Commands& cmd) {
  const int vis = playlistVisibleLines(r.h, songChannels(m));
  const int nlines = static_cast<int>(flat(m).lines.size());
  auto scrollTo = [&](int v) { ui.pl_scroll = clampScroll(v, vis, nlines); };
  // `id` leaves the visible list: a selection on it moves to its neighbour.
  auto leaving = [&](TrackId id) {
    const auto sel = resolveSel(m);
    ui.pl_sel = (sel && *sel == id) ? neighbour(m, id) : sel;
  };
  const TrackId id = static_cast<TrackId>(a.a);

  switch (a.code) {
    case kPlTab: {
      const PlaylistTab t = a.a == 1 ? PlaylistTab::Favs : PlaylistTab::All;
      ui.tab = t;
      ui.pl_scroll = 0;
      cmd.setTab(t);
      break;
    }
    case kPlSelect:
      ui.focus = Focus::Playlist;
      ui.pl_sel = id;
      break;
    case kPlPlay:
      ui.focus = Focus::Playlist;
      ui.pl_sel = id;
      cmd.play(id);
      break;
    case kPlFav:
      if (activeTab(m) == PlaylistTab::Favs) leaving(id);
      cmd.toggleFav(id);
      break;
    case kPlDelete:
      leaving(id);
      cmd.remove(id);
      break;
    case kPlUndo: {
      if (m.session.undo_depth() == 0) break;
      const std::vector<TrackId> before = m.session.playlist();
      cmd.undo();
      const auto& after = m.session.playlist();
      if (after.size() == before.size()) break;
      std::size_t i = 0;
      while (i < before.size() && before[i] == after[i]) ++i;
      ui.pl_sel = after[i];
      if (const auto vi = indexOf(m.session.visible(), after[i])) {
        const Flat& f = flat(m);
        keepInView(f.first_line[*vi], static_cast<int>(f.lines.size()), vis, ui);
      }
      break;
    }
    case kPlScroll: scrollTo(clampScroll(ui.pl_scroll, vis, nlines) + a.a); break;
    case kPlPage: scrollTo(clampScroll(ui.pl_scroll, vis, nlines) + a.a * vis); break;
    case kPlScrollTo: scrollTo(a.a); break;
    case kPlSearch:
      ui.focus = Focus::Playlist;
      ui.search_editing = true;
      ui.search.set(ui.search_query);
      break;
    default: break;
  }
}

void PlaylistPanel::hints(const FrameModel& /*m*/, std::vector<KeyHint>& out) const {
  out.push_back({"↑/↓", "track"});
  out.push_back({"←/→", "group"});
  out.push_back({"enter", "play"});
  out.push_back({"f", "fav"});
  out.push_back({"d", "delete"});
  out.push_back({"u", "undo"});
}

}  // namespace modconductor::ui
