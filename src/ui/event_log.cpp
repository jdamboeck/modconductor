#include "ui/event_log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace modconductor::ui {

bool ChannelList::contains(int ch) const {
  return std::find(begin(), end(), static_cast<std::uint16_t>(ch)) != end();
}

bool ChannelList::add(int ch) {
  if (ch < 0 || ch > 0xFFFF) return false;
  const auto id = static_cast<std::uint16_t>(ch);
  const auto it = std::lower_bound(ids_.begin(), ids_.begin() + n_, id);
  if (it != ids_.begin() + n_ && *it == id) return false;
  if (total_ < 0xFFFF) ++total_;
  if (n_ < kStored) {
    std::copy_backward(it, ids_.begin() + n_, ids_.begin() + n_ + 1);
    *it = id;
    ++n_;
  }
  return true;
}

void EventLog::clear() {
  count_ = 0;
  for (auto& l : logged_) l = InlineStr<4>{};
}

void EventLog::onRow(double t, std::span<const ChannelEffect> effects) {
  for (const ChannelEffect& e : effects) {
    if (e.ch < 0 || e.ch >= kMaxChannels) continue;
    InlineStr<4>& logged = logged_[static_cast<std::size_t>(e.ch)];
    if (!e.has_note && logged == e.code) continue;
    logged.assign(e.code);

    const std::size_t window = std::min(kMergeWindow, count_);
    bool merged = false;
    for (std::size_t q = 0; q < window; ++q) {
      Entry& en = entries_[q];
      if (en.code == e.code && en.desc == e.desc && std::fabs(en.t - t) < kMergeSeconds) {
        en.chs.add(e.ch);
        merged = true;
        break;
      }
    }
    if (merged) continue;

    // Push to the front, dropping the oldest when full.
    const std::size_t keep = std::min(count_, kCapacity - 1);
    std::copy_backward(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(keep),
                       entries_.begin() + static_cast<std::ptrdiff_t>(keep) + 1);
    Entry& n = entries_[0];
    n = Entry{};
    n.t = t;
    n.chs.add(e.ch);
    n.code.assign(e.code);
    n.desc.assign(e.desc);
    n.ins = e.ins;
    count_ = keep + 1;
  }
}

namespace {

std::string two(int v) {
  char b[16];
  std::snprintf(b, sizeof b, "%02d", v);
  return b;
}

// chs: ascending 0-based; total >= chs.size().
std::string make_label(std::span<const int> chs, std::size_t total) {
  if (chs.empty()) return {};
  if (chs.size() == 1 && total == 1) return "ch" + two(chs[0] + 1);
  bool contiguous = total == chs.size();
  for (std::size_t i = 1; contiguous && i < chs.size(); ++i) contiguous = chs[i] == chs[0] + static_cast<int>(i);
  if (contiguous) return two(chs.front() + 1) + "–" + two(chs.back() + 1);
  return "ch×" + std::to_string(total);
}

}  // namespace

std::string EventLog::label(std::span<const int> chs) {
  if (std::is_sorted(chs.begin(), chs.end())) return make_label(chs, chs.size());
  std::vector<int> sorted(chs.begin(), chs.end());
  std::sort(sorted.begin(), sorted.end());
  return make_label(sorted, sorted.size());
}

std::string EventLog::label(std::initializer_list<int> chs) {
  return label(std::span<const int>(chs.begin(), chs.size()));
}

std::string EventLog::label(const ChannelList& chs) {
  std::vector<int> v(chs.begin(), chs.end());
  return make_label(v, chs.total());
}

std::string EventLog::suffix(std::size_t channel_count) {
  return channel_count > 1 ? "  ×" + std::to_string(channel_count) : std::string();
}

}  // namespace modconductor::ui
