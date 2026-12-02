// Conductor chrome: header, transport, key hints. See chrome.hpp.

#include "ui/panels/chrome.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "core/cli_args.hpp"
#include "core/library.hpp"
#include "ui/palette.hpp"
#include "ui/text_fmt.hpp"

namespace modconductor::ui {
namespace {

int cps(std::string_view s) {
  int n = 0;
  for (unsigned char c : s) {
    if ((c & 0xC0) != 0x80) ++n;
  }
  return n;
}

bool finitePos(double v) { return std::isfinite(v) && v > 0; }

// Static header data, SongInfo first; empty fields fall back to the scanned
// Track (SongInfo is still the 0.1 stub until issue 0.4 lands).
struct HeaderInfo {
  std::string title, artist, tracker, type;  // sanitized copies (control characters -> space)
  int nch = 0, nins = 0, npat = 0, norders = 0;
  bool any = false;
};

// SongInfo and Track strings come from module metadata or file names and may
// hold control bytes (ESC, newline) or invalid UTF-8; the grid would emit them
// verbatim.
std::string safe(std::string_view raw) { return clean_title(sanitize_utf8(raw)); }

// The track whose data backs the header: the one whose song is swapped in, or
// the playing track while no song is shown yet.
const Track* headerTrack(const FrameModel& m) {
  if (m.shown) return m.session.track(*m.shown);
  return m.session.playingTrack();
}

void buildHeaderInfo(const FrameModel& m, const Track* t, HeaderInfo& h) {
  const SongInfo* s = m.song.get();
  h = HeaderInfo{};
  h.any = s != nullptr || t != nullptr;
  if (s) {
    h.title = safe(s->title);
    h.artist = safe(s->artist);
    h.tracker = safe(s->tracker);
    h.type = safe(s->type);
    h.nch = s->nch;
    h.nins = s->nins;
    h.npat = s->npat;
    h.norders = s->norders;
  }
  if (t) {
    if (h.title.empty()) h.title = safe(t->title);
    if (h.artist.empty()) h.artist = safe(t->artist);
    if (h.type.empty()) h.type = safe(t->type);
    if (h.nch <= 0) h.nch = t->nch;
  }
}

// Sanitizing allocates, so the result is cached until the song object or the
// fallback track's raw strings change; steady-state frames only compare.
const HeaderInfo& headerInfo(const FrameModel& m) {
  struct Cache {
    std::weak_ptr<const SongInfo> song;  // keeps the control block, so an address cannot be reused
    bool valid = false, hasSong = false, hasTrack = false;
    std::string title, artist, type;
    int nch = 0;
    HeaderInfo info;
  };
  thread_local Cache c;
  const Track* t = headerTrack(m);
  bool hit = c.valid && c.hasSong == (m.song != nullptr) && c.hasTrack == (t != nullptr);
  if (hit && m.song) hit = !c.song.owner_before(m.song) && !m.song.owner_before(c.song);
  if (hit && t) hit = c.title == t->title && c.artist == t->artist && c.type == t->type && c.nch == t->nch;
  if (hit) return c.info;
  buildHeaderInfo(m, t, c.info);
  c.song = m.song;
  c.hasSong = m.song != nullptr;
  c.hasTrack = t != nullptr;
  if (t) {
    c.title = t->title;
    c.artist = t->artist;
    c.type = t->type;
    c.nch = t->nch;
  }
  c.valid = true;
  return c.info;
}

// Reused across frames so the steady state does not allocate.
std::string& scratch() {
  thread_local std::string s;
  return s;
}

void appendSep(std::string& s, std::string_view field) {
  if (field.empty()) return;
  s += s.empty() ? "· " : " · ";
  s += field;
}

constexpr KeyHint kSpace{"space", "play"};
constexpr KeyHint kSearch{"/", "search"};
constexpr KeyHint kLoop{"r", "loop"};
constexpr KeyHint kTab{"tab", "focus"};
constexpr KeyHint kQuit{"q", "quit"};
constexpr KeyHint kEscClear{"esc", "clear"};

}  // namespace

double songTotal(const FrameModel& m) {
  if (m.song && finitePos(m.song->duration_s)) return m.song->duration_s;
  if (const Track* t = headerTrack(m); t && finitePos(t->duration_s)) return t->duration_s;
  return 0;
}

std::span<const double> orderStarts(const FrameModel& m) {
  if (!m.order_start_s.empty()) return m.order_start_s;
  if (m.song) return std::span<const double>(m.song->order_start_s);
  return {};
}

int transportTickX(const TransportGeom& t, double start_s) {
  double f = t.total_s > 0 ? start_s / t.total_s : 0.0;
  if (!(f > 0)) f = 0;  // also NaN
  if (f > 1) f = 1;
  return t.x0 + static_cast<int>(std::floor(f * t.bw));
}

void collectHints(const FrameModel& m, const Panel& focused, std::vector<KeyHint>& out) {
  out.clear();
  if (m.ui.search_editing) {
    out.push_back({"type", "filter"});
    out.push_back({"enter", "keep"});
    out.push_back(kEscClear);
    out.push_back({"↑/↓", "track"});
    return;
  }
  out.push_back(kSpace);
  focused.hints(m, out);
  if (!m.ui.search_query.empty()) out.push_back(kEscClear);
  out.push_back(kSearch);
  out.push_back(kLoop);
  if (m.layout.box(BoxId::Map)) out.push_back(kTab);
  out.push_back(kQuit);
}

void drawHeader(CellGrid& g, const FrameModel& m, std::vector<Hit>& hits) {
  const int W = g.width();
  if (W <= 0 || g.height() <= 0) return;
  g.fill(0, 0, W, 1, U' ', pal::fg, pal::head);
  g.text(0, 0, kBrand, pal::bg, pal::acc);

  const HeaderInfo& h = headerInfo(m);

  // The position readout (from 150 cols) ends at W-12; the button sits at W-10.
  const int bx = W - 10;
  char pos[96];
  int posW = 0;
  if (h.any && W >= 150) {
    const Frame& f = m.snap.frame;
    const long bpm = std::isfinite(f.tempo) ? std::lround(f.tempo) : 0;
    std::snprintf(pos, sizeof pos, "ord %02d/%02d  pat %02X  row %02X  spd %d  bpm %ld  ", f.order + 1, h.norders,
                  static_cast<unsigned>(std::max(0, f.pattern)), static_cast<unsigned>(std::max(0, f.row)), f.speed,
                  bpm);
    posW = cps(pos);
  }

  // Playback error chip: right part of the header, before the right-side items.
  // It may truncate the title and the info text (#23 owns the final rules).
  std::string_view chip;
  int chipX = W, chipW = 0;
  if (m.snap.error_kind != PlaybackError::none) {
    chip = m.snap.error_kind == PlaybackError::device ? "! audio device error · retrying" : "! playback error";
    const int itemsLeft = !h.any ? W : (posW > 0 ? bx - 2 - posW : bx - 1);
    const int right = itemsLeft - 1;  // one blank cell before the items; last chip column
    const int avail = right - kTitleX + 1;
    if (avail > 0) {
      chipW = std::min(cps(chip), avail);
      chipX = right - chipW + 1;
    }
  }
  const int chipReserve = chipW > 0 ? W - chipX + 1 : 0;
  auto drawChip = [&] {
    if (chipW > 0) g.text(chipX, 0, chip, pal::warn, pal::head, chipW);
  };

  if (!h.any) {
    drawChip();
    return;
  }
  const int reserve = std::max(W >= 150 ? 76 : 12, chipReserve);
  int x = kTitleX;
  x += g.text(x, 0, h.title, pal::hi, pal::head, std::max(0, W - x - reserve)) + 1;

  std::string& s = scratch();
  s.clear();
  appendSep(s, h.artist);
  appendSep(s, h.tracker);
  appendSep(s, h.type);
  char buf[96];
  std::snprintf(buf, sizeof buf, "%d ch", h.nch);
  appendSep(s, buf);
  std::snprintf(buf, sizeof buf, "%d ins", h.nins);
  appendSep(s, buf);
  std::snprintf(buf, sizeof buf, "%d pat", h.npat);
  appendSep(s, buf);
  g.text(x, 0, s, pal::dim, pal::head, std::max(0, W - x - reserve));

  const bool paused = m.snap.paused;
  g.text(bx, 0, paused ? "[ >  ]" : "[ || ]", pal::hi, pal::head);
  // Hit only where the button is drawn: clip to the grid.
  const int hx0 = std::max(bx, 0);
  const int hx1 = std::min(bx + 6, W);
  Hit pause;
  pause.r = Rect{hx0, 0, hx1 - hx0, 1};
  pause.owner = PanelId::Chrome;
  pause.action.kind = Action::Kind::TogglePause;
  pause.action.owner = PanelId::Chrome;
  pause.action.code = kChromePause;
  if (pause.r.w > 0) hits.push_back(pause);

  if (posW > 0) g.rtext(bx - 2, 0, pos, pal::dim, pal::head);
  drawChip();
  if (m.loop) g.text(W - 3, 0, "↻1", pal::acc, pal::head);
}

TransportGeom drawTransport(CellGrid& g, const FrameModel& m, std::vector<Hit>& hits) {
  TransportGeom t;
  const int W = g.width(), H = g.height();
  const int y = H - 2;
  if (y <= 0 || W <= 0) return t;  // the row would be the header, or does not exist
  if (!m.song && !headerTrack(m)) return t;

  const double total = songTotal(m);
  const double pos = m.snap.has_frame ? m.snap.frame.pos_s : 0.0;
  g.text(1, y, fmtTime(pos), pal::hi);
  if (total > 0) g.text(W - 6, y, fmtTime(total), pal::dim);
  else g.text(W - 6, y, "··:··", pal::dim);

  const int x0 = 7, x1 = W - 8, bw = x1 - x0;
  if (bw <= 0) return t;
  t.y = y;
  t.x0 = x0;
  t.bw = bw;
  t.total_s = total;

  double p = total > 0 && std::isfinite(pos) ? pos / total : 0.0;
  if (!(p > 0)) p = 0;
  if (p > 1) p = 1;
  const int head = static_cast<int>(std::floor(p * bw));
  for (int i = 0; i < bw; ++i) g.set(x0 + i, y, i < head ? U'━' : U'─', i < head ? pal::acc : pal::faint);

  const std::span<const double> starts = total > 0 ? orderStarts(m) : std::span<const double>{};
  const int n = static_cast<int>(starts.size());
  const int cur = m.snap.frame.order;
  for (int o = 0; o < n; ++o) {
    g.set(transportTickX(t, starts[o]), y, o == cur ? U'┃' : U'╵', o <= cur ? pal::acc : pal::dim);
  }
  g.set(x0 + head, y, U'█', pal::hi);

  Hit h;
  h.owner = PanelId::Chrome;
  h.action.owner = PanelId::Chrome;
  h.action.capture = true;
  if (n > 0) {
    // Last order first: where orders share a column (an unvisited order takes
    // the next one's start), the first match, i.e. the later order, wins, as
    // the later hit lies on top in the reference.
    for (int o = n - 1; o >= 0; --o) {
      const int a = transportTickX(t, starts[o]);
      const int b = o + 1 < n ? transportTickX(t, starts[o + 1]) : x1;
      h.r = Rect{a, y, std::max(1, b - a), 1};
      h.action.kind = Action::Kind::SeekOrder;
      h.action.code = kChromeOrder;
      h.action.a = o;
      hits.push_back(h);
    }
  } else if (total > 0) {
    // No order table: the whole bar seeks by fraction (a/b filled on press).
    h.r = Rect{x0, y, bw, 1};
    h.action.kind = Action::Kind::SeekFraction;
    h.action.code = kChromeSeek;
    h.action.b = bw;
    hits.push_back(h);
  }
  return t;
}

void drawHints(CellGrid& g, const FrameModel& m, std::span<const KeyHint> hints) {
  const int W = g.width(), H = g.height();
  const int y = H - 1;
  if (y <= 0 || W <= 0) return;
  char label[96] = "";
  if (m.layout.tier) std::snprintf(label, sizeof label, "%s · %s", m.layout.tier->id, m.layout.tier->name);
  const int llen = cps(label);
  const int lim = W - llen - 3;
  int kx = 1;
  for (const KeyHint& k : hints) {
    if (kx + cps(k.key) + cps(k.action) + 1 > lim) continue;
    kx += g.text(kx, y, k.key, pal::acc) + 1;
    kx += g.text(kx, y, k.action, pal::dim) + 3;
  }
  if (llen > 0 && llen < W - 2) g.rtext(W - 2, y, label, pal::dim);
}

}  // namespace modconductor::ui
