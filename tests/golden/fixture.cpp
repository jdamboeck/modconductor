#include "golden/fixture.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <libopenmpt/libopenmpt.hpp>
#include <sstream>
#include <span>
#include <stdexcept>

#include "ui/panels/chrome.hpp"

namespace modconductor::golden {

namespace {

// PLAYLIST_SEED of docs/design/reference/playlist4.js: title, line 2, format, favourite.
struct SeedEntry {
  const char* title;
  const char* line2;
  const char* fmt;
  bool fav;
  double len_s;  // 0 = unknown (the playing entry takes the song's length)
};

const SeedEntry kSeed[] = {
    {"Cydonian Sky", "dubmood · xm", "xm", true, 0},
    {"Songs from the synthetic style", "xm · 4ch", "xm", false, 221},
    {"space_debris", "Captain", "mod", false, 0},
    {"Elysium", "Jester", "mod", true, 0},
    {"Stardust Memories", "Jester", "mod", false, 0},
    {"Hybrid Song", "Jester", "mod", false, 0},
    {"Guitar Slinger", "Jogeir Liljedahl", "mod", false, 0},
    {"Klisje paa klisje", "Jogeir Liljedahl", "mod", false, 0},
    {"Aryx", "Karsten Obarski", "mod", false, 0},
    {"Enigma", "Tip & Firefox", "mod", false, 0},
    {"Cream of the Earth", "Romeo Knight", "mod", false, 0},
    {"Second Reality", "Purple Motion", "s3m", true, 0},
    {"Unreal ][", "Purple Motion", "s3m", false, 0},
    {"Satellite One", "Purple Motion", "s3m", false, 0},
    {"Starshine", "Purple Motion", "s3m", false, 0},
    {"Catch That Goblin!!", "Skaven", "s3m", false, 0},
    {"Ice Frontier", "Skaven", "s3m", false, 0},
    {"Point of Departure", "Necros", "s3m", false, 0},
};

// Zero-padded, so that the path order is the seed order within a format.
std::string seedPath(int i, const std::string& fmt) {
  return std::string("/seed/") + (i < 9 ? "0" : "") + std::to_string(i + 1) + "." + fmt;
}

}  // namespace

std::vector<std::byte> readSongBytes(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot open the test song");
  const std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (raw.empty()) throw std::runtime_error("the test song is empty");
  std::vector<std::byte> out(raw.size());
  std::transform(raw.begin(), raw.end(), out.begin(), [](char c) { return static_cast<std::byte>(c); });
  return out;
}

std::vector<Track> seedTracks() {
  std::vector<Track> v;
  int i = 0;
  for (const SeedEntry& e : kSeed) {
    Track t;
    t.id = static_cast<TrackId>(i);
    t.path = seedPath(i, e.fmt);
    t.title = e.title;
    t.artist = e.line2;
    t.type = e.fmt;
    t.nch = 4;
    t.duration_s = e.len_s;
    v.push_back(t);
    ++i;
  }
  return v;
}

std::vector<std::filesystem::path> seedFavourites() {
  std::vector<std::filesystem::path> favs;
  int i = 0;
  for (const SeedEntry& e : kSeed) {
    if (e.fav) favs.push_back(seedPath(i, e.fmt));
    ++i;
  }
  return favs;
}

std::unique_ptr<Session> seedSession() {
  const std::vector<std::filesystem::path> favs = seedFavourites();
  auto s = std::make_unique<Session>(seedTracks(), favs);
  s->set_playing(0);
  s->select(0);
  return s;
}

int variantChannels(const std::string& variant) { return variant == "4ch" ? 4 : 18; }

Snapshot frozenSnapshot(const SongInfo& info) {
  constexpr int kOrder = 6, kRow = 0x0B;
  const TimelineRow* at = nullptr;
  for (const TimelineRow& r : info.timeline) {
    if (r.order == kOrder && r.row == kRow) {
      at = &r;
      break;
    }
  }
  if (!at) throw std::runtime_error("the timeline has no order 07 row 0B");

  Snapshot s;
  s.has_song = true;
  s.has_frame = true;
  s.song_generation = 1;
  s.nch = std::min(info.nch, kMaxChannels);
  s.volume = 1.0f;
  Frame& f = s.frame;
  f.generation = 1;
  f.order = kOrder;
  f.pattern = at->pattern;
  f.row = kRow;
  f.speed = at->speed;
  f.tempo = at->tempo;
  f.pos_s = at->t_s;
  f.row_start_pos_s = at->t_s;
  f.nch = s.nch;
  f.pan.fill(0.5f);  // vu_* are zero-initialised
  return s;
}

Fixture makeFixture(const std::vector<std::byte>& song, const std::string& variant) {
  if (variant != "4ch" && variant != "18ch") throw std::invalid_argument("unknown variant");
  Fixture fx;
  fx.variant = variant;
  fx.art = extract_instrument_art(std::span<const std::byte>(song.data(), song.size()));

  std::ostringstream log;  // swallow libopenmpt's warnings
  openmpt::module mod(song.data(), song.size(), log);
  SongInfoOptions opt;
  if (variant == "4ch") opt.channel_pick = kChannelPick;
  {
    // KNOWN HARNESS DEVIATION (README "Fixture"; hand to #23 for DEVIATIONS.md): XM has no artist field, so the product's now
    // playing card shows `xm · 18 ch` while the snapshot shows `dubmood · xm · 18 ch`. The card
    // cannot fall back to the playlist track as the header does: the seed track's artist is the
    // playlist line 2 ("dubmood · xm"), which the playlist snapshot needs verbatim. So the fixture
    // supplies the artist the way a library would (a copy; SongInfo is otherwise immutable).
    auto info = std::make_shared<SongInfo>(*build_song_info(mod, fx.art.get(), opt));
    if (info->artist.empty()) info->artist = "dubmood";
    fx.info = std::move(info);
  }

  fx.session = seedSession();
  ui::FrameModel& m = fx.model;
  m.snap = frozenSnapshot(*fx.info);
  m.song = fx.info;
  m.art = fx.art;
  // The LiveTracker hears every row of the timeline up to the frozen one (one long stall), so the
  // event log, the notes, the chord and the instrument hits are the ones libopenmpt's rows give.
  // Levels are a constant stand-in: they only feed live-masked cells.
  {
    Snapshot heard = m.snap;
    heard.frame.vu_mono.fill(0.6f);
    heard.frame.vu_l.fill(0.6f);
    heard.frame.vu_r.fill(0.6f);
    bool first = true;
    for (const TimelineRow& r : fx.info->timeline) {
      if (r.t_s > m.snap.frame.pos_s) break;
      RowEvent e;
      e.generation = 1;
      e.order = r.order;
      e.pattern = r.pattern;
      e.row = r.row;
      e.row_start_pos_s = r.t_s;
      e.discontinuity = first;
      first = false;
      heard.rows.push_back(e);
    }
    fx.live = std::make_unique<ui::LiveTracker>();
    fx.live->update(heard, fx.info, TimePoint{});
  }
  m.live = fx.live.get();
  m.session = ui::SessionView(fx.session.get());
  m.ui = ui::UiState{};  // focus Playlist, tab all, scroll 0, map collapsed, no search, no undo, no hover
  m.volume = 1.0f;
  m.loop = false;
  return fx;
}

ui::CellGrid renderGolden(const Fixture& fx, int cols, int rows, ui::FrameLayout* layout_out) {
  ui::FrameModel m = fx.model;
  m.layout = ui::computeLayout(cols, rows, ui::frameMapRows(fx.info.get(), m.ui.map_expand));
  ui::CellGrid g(cols, rows);
  ui::FrameLayout fl;
  ui::drawFrame(g, m, fl);
  if (layout_out) *layout_out = std::move(fl);
  return g;
}

TransportExpect transportExpect(const Fixture& fx, const ui::FrameLayout& drawn) {
  TransportExpect e;
  const ui::TransportGeom& t = drawn.transport;
  e.cur = fx.model.snap.frame.order;
  if (!t.valid()) return e;
  for (double start : ui::orderStarts(fx.model)) e.tick_x.push_back(ui::transportTickX(t, start));
  const double pos = fx.model.snap.frame.pos_s;
  double p = pos / t.total_s;
  if (!(p > 0)) p = 0;
  if (p > 1) p = 1;
  e.head_x = t.x0 + static_cast<int>(std::floor(p * t.bw));
  return e;
}

CaseSpec caseSpec(const Fixture& fx, int cols, int rows, const TransportExpect* transport) {
  CaseSpec s;
  s.variant = fx.variant;
  s.cols = cols;
  s.rows = rows;
  s.layout = ui::computeLayout(cols, rows, ui::frameMapRows(fx.info.get(), fx.model.ui.map_expand));
  s.nch = fx.info->nch;
  s.transport = transport;
  return s;
}

}  // namespace modconductor::golden
