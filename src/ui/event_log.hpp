#pragma once

// EventLog: the effect log behind the Log panel (SPEC.md -> Event log). A port
// of the log rule in Engine.prototype.rowStart (docs/design/reference/engine.js):
//
//   - an effect is logged when its code differs from the last one logged for
//     that channel, or when it comes with a note;
//   - an entry with the same code and description at the same time (within
//     0.01 s, among the 8 newest entries) takes the channel instead of a new
//     entry being added;
//   - 24 entries are kept, newest first.
//
// Standalone: no libopenmpt, no FTXUI, no allocation after construction
// (entries hold their text and channel list inline). Display formatting
// (times, colours, fading) belongs to the Log panel (5.3).

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace modconductor::ui {

// Fixed-capacity string (truncates), so entries need no heap.
template <std::size_t N>
class InlineStr {
 public:
  InlineStr() = default;
  void assign(std::string_view s) {
    len_ = static_cast<std::uint8_t>(s.size() < N ? s.size() : N);
    for (std::size_t i = 0; i < len_; ++i) buf_[i] = s[i];
  }
  std::string_view view() const { return {buf_.data(), len_}; }
  operator std::string_view() const { return view(); }  // NOLINT: deliberate
  std::string str() const { return std::string(view()); }
  bool empty() const { return len_ == 0; }
  bool operator==(const InlineStr& o) const { return view() == o.view(); }
  bool operator==(std::string_view o) const { return view() == o; }

 private:
  std::array<char, N> buf_{};
  std::uint8_t len_ = 0;
};

// Ascending 0-based channel numbers: up to kStored inline; beyond that the
// count keeps growing (total()) but the numbers are no longer stored.
class ChannelList {
 public:
  static constexpr std::size_t kStored = 64;

  std::size_t size() const { return n_; }         // stored numbers
  std::size_t total() const { return total_; }    // all channels, stored or not
  int operator[](std::size_t i) const { return ids_[i]; }
  const std::uint16_t* begin() const { return ids_.data(); }
  const std::uint16_t* end() const { return ids_.data() + n_; }
  bool contains(int ch) const;
  // Inserts keeping ascending order; returns false when already present.
  bool add(int ch);
  void clear() { n_ = 0; total_ = 0; }

 private:
  std::array<std::uint16_t, kStored> ids_{};
  std::uint8_t n_ = 0;
  std::uint16_t total_ = 0;
};

struct ChannelEffect {
  int ch = 0;             // 0-based
  bool has_note = false;
  std::string_view code;  // three characters, e.g. "A00"
  std::string_view desc;  // e.g. "vol slide down 6"
  int ins = 0;
};

class EventLog {
 public:
  static constexpr std::size_t kCapacity = 24;
  static constexpr std::size_t kMergeWindow = 8;  // newest entries searched for a merge
  static constexpr double kMergeSeconds = 0.01;
  static constexpr int kMaxChannels = 128;

  struct Entry {
    double t = 0;  // song time of the row
    ChannelList chs;
    InlineStr<4> code;
    InlineStr<32> desc;
    int ins = 0;
  };

  // One row's effect cells, in ascending channel order; channels without an
  // effect are simply absent.
  void onRow(double t, std::span<const ChannelEffect> effects);

  // Newest first.
  std::span<const Entry> entries() const { return {entries_.data(), count_}; }
  std::size_t size() const { return count_; }

  void clear();

  // "ch04" (one channel), "05" + EN DASH + "08" (a contiguous range),
  // "ch" + MULTIPLICATION SIGN + "3" (scattered). Channels are 0-based and
  // ascending; the label shows them 1-based.
  static std::string label(std::span<const int> chs);
  static std::string label(std::initializer_list<int> chs);
  static std::string label(const ChannelList& chs);
  // Two spaces, the multiplication sign and the count for more than one channel
  // ("  x4"), otherwise "".
  static std::string suffix(std::size_t channel_count);
  static std::string suffix(const ChannelList& chs) { return suffix(chs.total()); }

 private:
  std::array<Entry, kCapacity> entries_{};
  std::size_t count_ = 0;
  std::array<InlineStr<4>, kMaxChannels> logged_{};
};

}  // namespace modconductor::ui
