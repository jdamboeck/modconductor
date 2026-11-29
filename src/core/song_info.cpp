#include "core/song_info.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <libopenmpt/libopenmpt.hpp>
#include <map>
#include <set>
#include <stdexcept>

#include "core/xmp_art.hpp"

namespace modconductor {

int slice_of(int row, int rows) {
  if (rows <= 0) return 0;
  return std::clamp(row * 16 / rows, 0, 15);
}

std::string chan_list(const std::vector<int>& cs) {
  std::string out;
  std::size_t i = 0;
  while (i < cs.size()) {
    std::size_t j = i;
    while (j + 1 < cs.size() && cs[j + 1] == cs[j] + 1) ++j;
    if (!out.empty()) out += ',';
    out += std::to_string(cs[i]);
    if (j > i) out += "-" + std::to_string(cs[j]);
    i = j + 1;
  }
  return out;
}

namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
  return s;
}

std::string clean_name(const std::string& in) {
  std::string s;
  for (unsigned char c : in)
    if (c >= 0x20 && c != 0x7f) s += static_cast<char>(c);
  const auto b = s.find_first_not_of(' ');
  if (b == std::string::npos) return {};
  const auto e = s.find_last_not_of(' ');
  return s.substr(b, e - b + 1);
}

bool name_is_drum(const std::string& name) {
  static const char* const kWords[] = {"kick", "bd", "snare", "sd", "hat", "hh", "clap", "perc"};
  const std::string n = lower(name);
  for (const char* w : kWords)
    if (n.find(w) != std::string::npos) return true;
  return false;
}

bool known_type(const std::string& t) {
  return t == "mod" || t == "xm" || t == "s3m" || t == "it" || t == "mptm";
}

std::string pad2(int v) { return (v < 10 ? "0" : "") + std::to_string(v); }

// Krumhansl-Schmuckler profiles, as in engine.js.
constexpr double kMaj[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr double kMin[12] = {6.33, 2.68, 3.52, 5.38, 2.6, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
constexpr const char* kPcn[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

double corr(const std::array<int, 12>& pc, const double* prof, int rot) {
  double mx = 0, my = 0;
  for (int i = 0; i < 12; ++i) {
    mx += pc[static_cast<std::size_t>((i + rot) % 12)];
    my += prof[i];
  }
  mx /= 12;
  my /= 12;
  double a = 0, b = 0, d = 0;
  for (int i = 0; i < 12; ++i) {
    const double x = pc[static_cast<std::size_t>((i + rot) % 12)] - mx, y = prof[i] - my;
    a += x * y;
    b += x * x;
    d += y * y;
  }
  return a / std::sqrt(b * d);
}

std::string detect_key(const std::array<int, 12>& pc) {
  if (std::all_of(pc.begin(), pc.end(), [](int v) { return v == 0; })) return {};
  double best = -2;
  std::string key;
  for (int r = 0; r < 12; ++r) {
    const double a = corr(pc, kMaj, r), b = corr(pc, kMin, r);
    if (a > best) best = a, key = std::string(kPcn[r]) + " major";
    if (b > best) best = b, key = std::string(kPcn[r]) + " minor";
  }
  return key;
}

// Highest-count key; ties go to the lowest key (ascending map, strict >).
int dominant(const std::map<int, int>& m) {
  int best = 0, bv = 0;
  for (const auto& [k, v] : m)
    if (v > bv) bv = v, best = k;
  return best;
}

}  // namespace

std::shared_ptr<const SongInfo> build_song_info(openmpt::module& mod, const InstrumentArt* art) {
  return build_song_info(mod, art, SongInfoOptions{});
}

std::shared_ptr<const SongInfo> build_song_info(openmpt::module& mod, const InstrumentArt* art,
                                                const SongInfoOptions& options) {
  auto info = std::make_shared<SongInfo>();
  SongInfo& s = *info;
  using openmpt::module;

  s.title = mod.get_metadata("title");
  s.artist = mod.get_metadata("artist");
  s.tracker = mod.get_metadata("tracker");
  s.type = lower(mod.get_metadata("type"));
  s.nch = mod.get_num_channels();
  s.nins = mod.get_num_instruments();
  const bool sample_only = s.nins == 0;
  if (sample_only) s.nins = mod.get_num_samples();
  s.npat = mod.get_num_patterns();
  s.norders = mod.get_num_orders();
  s.duration_s = mod.get_duration_seconds();
  // Source channel of each output channel (identity unless a test picks channels).
  std::vector<int> src_chan;
  if (options.channel_pick.empty()) {
    src_chan.resize(static_cast<std::size_t>(s.nch));
    for (int c = 0; c < s.nch; ++c) src_chan[static_cast<std::size_t>(c)] = c;
  } else {
    src_chan = options.channel_pick;
    for (int c : src_chan)
      if (c < 0 || c >= s.nch) throw std::out_of_range("channel_pick: channel out of range");
    s.nch = static_cast<int>(src_chan.size());
  }
  const int nch = s.nch, norders = s.norders;

  // Instrument names (sample names for sample-only formats), with the libxmp fallback.
  {
    std::vector<std::string> names = sample_only ? mod.get_sample_names() : mod.get_instrument_names();
    s.inst_names.assign(static_cast<std::size_t>(s.nins), std::string());
    for (std::size_t i = 0; i < s.inst_names.size(); ++i) {
      if (i < names.size()) s.inst_names[i] = clean_name(names[i]);
      if (s.inst_names[i].empty() && art && i < art->inst.size())
        s.inst_names[i] = clean_name(art->inst[i].sample_name);
    }
  }

  // Pattern copy. One channel loop; src_chan maps output channels to module channels.
  bool digit_effect = false;
  s.patterns.resize(static_cast<std::size_t>(s.npat));
  for (int p = 0; p < s.npat; ++p) {
    Pattern& pat = s.patterns[static_cast<std::size_t>(p)];
    pat.rows = mod.get_pattern_num_rows(p);
    pat.cells.resize(static_cast<std::size_t>(pat.rows) * static_cast<std::size_t>(nch));
    for (int r = 0; r < pat.rows; ++r) {
      for (int c = 0; c < nch; ++c) {
        const int sc = src_chan[static_cast<std::size_t>(c)];
        Cell& cell = pat.cells[static_cast<std::size_t>(r) * static_cast<std::size_t>(nch) +
                               static_cast<std::size_t>(c)];
        cell.note = mod.get_pattern_row_channel_command(p, r, sc, module::command_note);
        cell.ins = mod.get_pattern_row_channel_command(p, r, sc, module::command_instrument);
        cell.volcmd = mod.get_pattern_row_channel_command(p, r, sc, module::command_volumeffect);
        cell.vol = mod.get_pattern_row_channel_command(p, r, sc, module::command_volume);
        cell.fx = mod.get_pattern_row_channel_command(p, r, sc, module::command_effect);
        cell.param = mod.get_pattern_row_channel_command(p, r, sc, module::command_parameter);
        if (cell.fx != 0 || cell.param != 0) {
          const std::string e = mod.format_pattern_row_channel_command(p, r, sc, module::command_effect);
          const std::string a = mod.format_pattern_row_channel_command(p, r, sc, module::command_parameter);
          cell.code[0] = e.empty() ? '.' : e[0];
          cell.code[1] = a.size() > 0 ? a[0] : '.';
          cell.code[2] = a.size() > 1 ? a[1] : '.';
          if (cell.code[0] >= '0' && cell.code[0] <= '9') digit_effect = true;
        }
      }
    }
  }
  s.family = known_type(s.type) ? family_from_type(s.type)
                                : (digit_effect ? FxFamily::ModXm : FxFamily::S3mIt);

  // Timeline (port of buildTimeline).
  s.order_pattern.resize(static_cast<std::size_t>(norders));
  s.order_first_row.assign(static_cast<std::size_t>(norders), -1);
  int speed = std::max(1, mod.get_current_speed());
  double tempo = mod.get_current_tempo2();
  if (tempo <= 0) tempo = 125;
  double t = 0;
  int start = 0;
  bool stop = false;
  bool speed0_ignored = false;  // libopenmpt ran past an F00 row once: skip the probes after that
  for (int o = 0; o < norders; ++o) s.order_pattern[static_cast<std::size_t>(o)] = mod.get_order_pattern(o);
  for (int o = 0; o < norders && !stop; ++o) {
    if (mod.is_order_stop_entry(o)) break;
    if (mod.is_order_skip_entry(o)) continue;
    const int p = s.order_pattern[static_cast<std::size_t>(o)];
    if (p < 0 || p >= s.npat) continue;
    const Pattern& pat = s.patterns[static_cast<std::size_t>(p)];
    if (pat.rows <= 0) continue;
    int brk = -1, jump = -1;
    if (start >= pat.rows) start = 0;
    for (int r = start; r < pat.rows; ++r) {
      bool speed0 = false;
      for (int c = 0; c < nch; ++c) {
        const Cell& cell = s.cell(p, r, c);
        if (cell.fx == 0 && cell.param == 0) continue;
        switch (classify(s.family, cell.code[0], cell.param)) {
          case FxKind::Speed:
            if (s.family == FxFamily::ModXm) {
              if (cell.param == 0) speed0 = true;
              else speed = cell.param;
            } else if (cell.param != 0) {
              speed = cell.param;
            }
            break;
          case FxKind::Tempo:
            if (s.family == FxFamily::ModXm || cell.param >= 0x20) tempo = cell.param;
            break;
          case FxKind::PatternBreak: brk = cell.param; break;
          case FxKind::PositionJump: jump = cell.param; break;
          default: break;
        }
      }
      // Speed 0 in the MOD/XM family. The reference engine always stops here, but libopenmpt
      // (the source of truth) does not: probed with libopenmpt 0.8, a speed-0 effect in
      // MOD and XM is ignored and playback runs on to the end of the song, as it does for
      // S3M/IT A00. So the timeline stops only if libopenmpt itself has nothing after this
      // row: the next position (next row, or row 0 of the next order) is unreachable
      // (time -1) or not later than this row. Rows that also break or jump keep their own rule.
      if (speed0 && !speed0_ignored && brk < 0 && jump < 0) {
        const bool last_row = r + 1 >= pat.rows;
        const double here = mod.get_time_at_position(o, r);
        const double next = last_row ? mod.get_time_at_position(o + 1, 0)
                                     : mod.get_time_at_position(o, r + 1);
        if (here >= 0 && (next < 0 || next <= here)) stop = true;
        else if (here >= 0) speed0_ignored = true;  // a property of the format, not of the row
      }
      TimelineRow row;
      row.order = o;
      row.pattern = p;
      row.row = r;
      row.speed = speed;
      row.tempo = tempo;
      row.t_s = t;
      row.tick_s = 2.5 / tempo;
      if (s.order_first_row[static_cast<std::size_t>(o)] < 0)
        s.order_first_row[static_cast<std::size_t>(o)] = static_cast<int>(s.timeline.size());
      s.timeline.push_back(row);
      t += row.tick_s * speed;
      if (brk >= 0 || jump >= 0 || stop) break;
    }
    if (jump >= 0) {
      if (jump <= o) break;  // backward jump: the song loops, the timeline ends
      o = jump - 1;          // the loop increment lands on the target order
    }
    start = brk >= 0 ? brk : 0;
  }
  s.timeline_total_s = t;

  // order_start_s: libopenmpt's time; unvisited orders take the next visited order's start.
  s.order_start_s.assign(static_cast<std::size_t>(norders), 0.0);
  {
    double next = s.timeline_total_s;
    for (int o = norders - 1; o >= 0; --o) {
      double v = next;
      const int fr = s.order_first_row[static_cast<std::size_t>(o)];
      if (fr >= 0) {
        v = mod.get_time_at_position(o, 0);
        if (v < 0) v = s.timeline[static_cast<std::size_t>(fr)].t_s;
      }
      s.order_start_s[static_cast<std::size_t>(o)] = v;
      next = v;
    }
  }

  // Notes (port of buildNotes).
  const int nt = static_cast<int>(s.timeline.size());
  s.notes_by_start.assign(static_cast<std::size_t>(nt), {});
  {
    std::vector<int> open(static_cast<std::size_t>(nch), -1), last(static_cast<std::size_t>(nch), 0);
    auto close = [&](int c, int i) {
      int& o = open[static_cast<std::size_t>(c)];
      if (o < 0) return;
      Note& n = s.notes[static_cast<std::size_t>(o)];
      n.end = std::min(i, n.start + 32);
      o = -1;
    };
    auto is_drum = [&](int ins) {
      if (art && ins >= 1 && static_cast<std::size_t>(ins) <= art->inst.size()) {
        const auto& e = art->inst[static_cast<std::size_t>(ins - 1)];
        if (e.has_art && !e.loop) return true;
      }
      return ins >= 1 && static_cast<std::size_t>(ins) <= s.inst_names.size() &&
             name_is_drum(s.inst_names[static_cast<std::size_t>(ins - 1)]);
    };
    for (int i = 0; i < nt; ++i) {
      const TimelineRow& tr = s.timeline[static_cast<std::size_t>(i)];
      for (int c = 0; c < nch; ++c) {
        const Cell& cell = s.cell(tr.pattern, tr.row, c);
        const std::size_t cu = static_cast<std::size_t>(c);
        if (cell.ins) last[cu] = cell.ins;
        if (cell.note >= 1 && cell.note <= 120 && last[cu]) {
          close(c, i);
          Note n;
          n.ch = c;
          n.note = cell.note;
          n.ins = last[cu];
          n.start = i;
          n.end = i + 1;
          n.drum = is_drum(n.ins);
          open[cu] = static_cast<int>(s.notes.size());
          s.notes_by_start[static_cast<std::size_t>(i)].push_back(static_cast<int>(s.notes.size()));
          s.notes.push_back(n);
        } else if (cell.note == kNoteOff || cell.note == kNoteCut || cell.note == kNoteFade) {
          close(c, i);
        }
      }
    }
    for (int c = 0; c < nch; ++c) close(c, nt);
  }

  // Analysis (port of analyse).
  int max_ins = s.nins;
  for (const Note& n : s.notes) max_ins = std::max(max_ins, n.ins);
  s.fine.assign(static_cast<std::size_t>(norders),
                std::vector<std::array<int, 16>>(static_cast<std::size_t>(nch), std::array<int, 16>{}));
  std::vector<std::map<int, int>> dom(static_cast<std::size_t>(norders) * static_cast<std::size_t>(nch));
  std::vector<std::map<int, int>> chm(static_cast<std::size_t>(nch));
  std::vector<std::set<int>> chans(static_cast<std::size_t>(max_ins));
  s.inst.assign(static_cast<std::size_t>(max_ins), {});
  std::set<int> drums;
  for (const Note& n : s.notes) {
    const TimelineRow& tr = s.timeline[static_cast<std::size_t>(n.start)];
    const std::size_t c = static_cast<std::size_t>(n.ch);
    const int rows = s.patterns[static_cast<std::size_t>(tr.pattern)].rows;
    ++s.fine[static_cast<std::size_t>(tr.order)][c][static_cast<std::size_t>(slice_of(tr.row, rows))];
    ++dom[static_cast<std::size_t>(tr.order) * static_cast<std::size_t>(nch) + c][n.ins];
    ++chm[c][n.ins];
    ++s.inst[static_cast<std::size_t>(n.ins - 1)].hits;
    chans[static_cast<std::size_t>(n.ins - 1)].insert(n.ch + 1);
    if (n.drum) drums.insert(n.ins);
    else s.pc_hist[static_cast<std::size_t>((n.note - 1) % 12)] += n.end - n.start;
  }
  s.dom_ins.assign(static_cast<std::size_t>(norders), std::vector<int>(static_cast<std::size_t>(nch), 0));
  for (int o = 0; o < norders; ++o)
    for (int c = 0; c < nch; ++c)
      s.dom_ins[static_cast<std::size_t>(o)][static_cast<std::size_t>(c)] =
          dominant(dom[static_cast<std::size_t>(o) * static_cast<std::size_t>(nch) + static_cast<std::size_t>(c)]);
  s.ch_ins.resize(static_cast<std::size_t>(nch));
  for (int c = 0; c < nch; ++c) s.ch_ins[static_cast<std::size_t>(c)] = dominant(chm[static_cast<std::size_t>(c)]);
  for (std::size_t i = 0; i < chans.size(); ++i) s.inst[i].chans.assign(chans[i].begin(), chans[i].end());
  s.drums.assign(drums.begin(), drums.end());

  for (int c = 0; c < nch; ++c) {
    const int ins = s.ch_ins[static_cast<std::size_t>(c)];
    if (!s.groups.empty() && s.groups.back().ins == ins && s.groups.back().to == c - 1) {
      s.groups.back().to = c;
    } else {
      Group g;
      g.from = g.to = c;
      g.ins = ins;
      s.groups.push_back(g);
    }
  }
  for (Group& g : s.groups)
    g.label = g.from == g.to ? pad2(g.from + 1) : std::to_string(g.from + 1) + "-" + std::to_string(g.to + 1);

  s.key = detect_key(s.pc_hist);
  return info;
}

}  // namespace modconductor
