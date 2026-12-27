// A dry export of the test song (MODCONDUCTOR_TEST_SONG): length against
// libopenmpt's duration and the first 10 s against an independent render. FLAC
// when built, else WAV.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>

#ifdef HAVE_FLAC
#include <FLAC/stream_decoder.h>
#endif

#include "audio/export/export_job.hpp"
#include "support/check.hpp"
#include "support/song.hpp"

using namespace modconductor;
namespace fs = std::filesystem;

namespace {

std::vector<std::int16_t> read_output(const fs::path& path) {
  std::vector<std::int16_t> out;
#ifdef HAVE_FLAC
  FLAC__StreamDecoder* dec = FLAC__stream_decoder_new();
  REQUIRE(dec != nullptr);
  const auto write = [](const FLAC__StreamDecoder*, const FLAC__Frame* frame, const FLAC__int32* const buf[],
                        void* data) {
    auto& v = *static_cast<std::vector<std::int16_t>*>(data);
    for (unsigned i = 0; i < frame->header.blocksize; ++i)
      for (unsigned c = 0; c < frame->header.channels; ++c) v.push_back(static_cast<std::int16_t>(buf[c][i]));
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
  };
  const auto error = [](const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) {};
  REQUIRE(FLAC__stream_decoder_init_file(dec, path.c_str(), write, nullptr, error, &out) ==
          FLAC__STREAM_DECODER_INIT_STATUS_OK);
  CHECK(FLAC__stream_decoder_process_until_end_of_stream(dec));
  FLAC__stream_decoder_delete(dec);
#else
  std::ifstream f(path, std::ios::binary);
  f.seekg(44);
  char two[2];
  while (f.read(two, 2)) {
    out.push_back(static_cast<std::int16_t>(static_cast<unsigned char>(two[0]) |
                                            (static_cast<unsigned char>(two[1]) << 8)));
  }
#endif
  return out;
}

}  // namespace

int main() {
  const fs::path song = require_test_song();
  std::string tmpl = (fs::temp_directory_path() / "modconductor-export-song-XXXXXX").string();
  REQUIRE(mkdtemp(tmpl.data()) != nullptr);
  const fs::path dir = tmpl;

  ExportRequest r;
  r.input = song;
  r.format = format_available(ExportFormat::Flac) ? ExportFormat::Flac : ExportFormat::Wav;
  r.output = dir / ("song" + std::string(extension(r.format)));
  {
    ExportQueue q;
    const auto s = q.enqueue(r);
    while (!is_terminal(s->state.load()) && s->state != ExportState::Paused) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(s->state == ExportState::Done);
  }
  const std::vector<std::int16_t> got = read_output(r.output);

  std::ifstream f(song, std::ios::binary);
  openmpt::module mod(f);
  mod.set_repeat_count(0);
  const double expected = mod.get_duration_seconds() * 48000.0;
  CHECK(std::abs(static_cast<double>(got.size() / 2) - expected) <= expected * 0.01);

  constexpr std::size_t kSamples = 10 * 48000 * 2;
  std::vector<std::int16_t> want;
  // libopenmpt output can differ by one float ulp with the block size, so use the export's.
  std::vector<float> buf(kExportBlockFrames * 2);
  while (want.size() < kSamples) {
    const std::size_t n = mod.read_interleaved_stereo(48000, kExportBlockFrames, buf.data());
    if (n == 0) break;
    for (std::size_t i = 0; i < n * 2; ++i) want.push_back(float_to_int16(buf[i]));
  }
  REQUIRE(!want.empty() && got.size() >= want.size());
  CHECK(std::equal(want.begin(), want.end(), got.begin()));

  std::error_code ec;
  fs::remove_all(dir, ec);
  return check::report();
}
