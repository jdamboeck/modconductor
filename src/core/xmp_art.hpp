#pragma once

// Per-instrument sample and envelope art, extracted with libxmp.
// Read once per song on the loader thread; playback stays on libopenmpt.
//
// Entries are indexed like libxmp's instruments (inst[0] = instrument 1). libxmp and
// libopenmpt may disagree on the instrument count; consumers match by index, and a missing
// entry or one with has_art == false means a compact row.
// Wave and peaks use the whole sample, as the design reference does.
// Unloadable input yields an empty InstrumentArt. No stderr output, no throws.

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace modconductor {

struct InstrumentArt {
  struct Entry {
    bool has_art = false;            // false: the UI uses compact rows
    std::string sample_name;
    bool loop = false;
    int frames = 0, bits = 8;
    std::size_t bytes = 0;
    std::vector<float> wave;         // signed -1..1, at most 64 points
    std::vector<float> peaks;        // 0..1, 32 points (one-shots longer than 64 frames)
    std::vector<std::pair<int,int>> env;  // (tick, 0..64); empty = no envelope
  };
  std::vector<Entry> inst;           // [0] = instrument 1
};

std::shared_ptr<const InstrumentArt> extract_instrument_art(std::span<const std::byte> file);

// In-memory repair for XM files whose instrument headers are shorter than 29 bytes (libxmp
// rejects them, libopenmpt plays them). Returns a normalised copy, or nullopt when the input
// is not an XM, needs no repair, or is inconsistent. Never reads out of bounds.
std::optional<std::vector<std::byte>> normaliseXmInstrumentHeaders(std::span<const std::byte> file);

// Static sparkline glyphs (U+2581..U+2588). Pure helpers, ported from the design reference.
// Loop entries use `wave` (signed, mapped to 0..1); one-shots use `peaks` (or |wave| when
// the sample has at most 64 frames).
std::u32string wave_glyphs(const InstrumentArt::Entry& e, int n);
// Volume envelope sampled at n points; n x U+2500 when the entry has no envelope.
std::u32string env_glyphs(const InstrumentArt::Entry& e, int n);
// "8-bit", "16-bit" or "mixed", over entries with art (none: "8-bit").
std::string bits_label(const InstrumentArt& art);
// Sum of `bytes` over entries with art.
std::size_t total_bytes(const InstrumentArt& art);
// bytes / 1024 with one decimal and " KB", like JS toFixed(1).
std::string kb_label(std::size_t bytes);

}  // namespace modconductor
