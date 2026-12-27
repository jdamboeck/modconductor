// Export engine: writers, ExportQueue (order, cancel, overwrite policies, write
// failures) and the --export command line. No song or audio device needed; the
// module is generated. Run as: export_tests <modconductor executable>.

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <libopenmpt/libopenmpt.hpp>

#ifdef HAVE_FLAC
#include <FLAC/stream_decoder.h>
#endif

#include "audio/export/export_job.hpp"
#include "support/check.hpp"
#include "support/make_module.hpp"

using namespace modconductor;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::byte>;

std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

void spit(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

std::uint32_t le(const std::string& s, std::size_t at, int n) {
  std::uint32_t v = 0;
  for (int i = 0; i < n; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
  return v;
}

std::vector<std::int16_t> wav_samples(const std::string& file) {
  std::vector<std::int16_t> out;
  for (std::size_t at = 44; at + 1 < file.size(); at += 2) out.push_back(static_cast<std::int16_t>(le(file, at, 2)));
  return out;
}

std::vector<float> test_signal(std::size_t frames) {
  std::vector<float> v(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    v[i * 2] = 0.8f * std::sin(static_cast<float>(i) * 0.05f);
    v[i * 2 + 1] = 0.5f * std::sin(static_cast<float>(i) * 0.11f);
  }
  return v;
}

// Writes `signal` through a fresh writer in one call, or in random-sized calls.
std::string encode(ExportFormat format, const fs::path& path, const std::vector<float>& signal, bool split) {
  auto w = make_writer(format);
  REQUIRE(w != nullptr);
  std::string err;
  REQUIRE(w->open(path, WriterParams{}, err));
  std::mt19937 rng(7);
  const std::size_t frames = signal.size() / 2;
  for (std::size_t at = 0; at < frames;) {
    const std::size_t n = split ? std::min<std::size_t>(1 + rng() % 6000, frames - at) : frames - at;
    REQUIRE(w->write(signal.data() + at * 2, n, err));
    at += n;
  }
  CHECK(!fs::exists(path));
  REQUIRE(w->finish(err));
  CHECK(!fs::exists(fs::path(path) += ".part"));
  w->abort();  // no effect after finish
  CHECK(fs::exists(path));
  CHECK_EQ(w->bytes_written(), static_cast<std::uint64_t>(fs::file_size(path)));
  return slurp(path);
}

bool no_part_files(const fs::path& dir) {
  for (const auto& e : fs::directory_iterator(dir))
    if (e.path().extension() == ".part") return false;
  return true;
}

void test_helpers() {
  CHECK(format_from_path("a/b.WAV") == ExportFormat::Wav);
  CHECK(format_from_path("b.Flac") == ExportFormat::Flac);
  CHECK(format_from_path("b.mp3") == ExportFormat::Mp3);
  CHECK(!format_from_path("b.ogg"));
  CHECK(!format_from_path("wav"));
  CHECK(extension(ExportFormat::Flac) == ".flac");
  CHECK(display_name(ExportFormat::Mp3) == "MP3");
  CHECK(format_available(ExportFormat::Wav));
  CHECK_EQ(format_available(ExportFormat::Flac), make_writer(ExportFormat::Flac) != nullptr);
  CHECK_EQ(format_available(ExportFormat::Mp3), make_writer(ExportFormat::Mp3) != nullptr);
  CHECK(unavailable_reason(ExportFormat::Flac).find("libFLAC not found") != std::string::npos);
  CHECK_EQ(float_to_int16(1.5f), std::int16_t{32767});
  CHECK_EQ(float_to_int16(-1.5f), std::int16_t{-32768});
  CHECK_EQ(float_to_int16(0.0f), std::int16_t{0});
  CHECK_EQ(float_to_int16(std::nanf("")), std::int16_t{0});
}

void test_wav(const fs::path& dir) {
  constexpr std::size_t kFrames = 20000;
  std::vector<float> signal = test_signal(kFrames);
  signal[0] = 1.5f;
  signal[1] = -1.5f;
  const std::string one = encode(ExportFormat::Wav, dir / "one.wav", signal, false);
  CHECK(one == encode(ExportFormat::Wav, dir / "many.wav", signal, true));
  REQUIRE(one.size() == 44 + kFrames * 4);
  CHECK(one.substr(0, 4) == "RIFF");
  CHECK_EQ(le(one, 4, 4), static_cast<std::uint32_t>(36 + kFrames * 4));
  CHECK(one.substr(8, 8) == "WAVEfmt ");
  CHECK_EQ(le(one, 16, 4), 16u);
  CHECK_EQ(le(one, 20, 2), 1u);
  CHECK_EQ(le(one, 22, 2), 2u);
  CHECK_EQ(le(one, 24, 4), 48000u);
  CHECK_EQ(le(one, 28, 4), 192000u);
  CHECK_EQ(le(one, 32, 2), 4u);
  CHECK_EQ(le(one, 34, 2), 16u);
  CHECK(one.substr(36, 4) == "data");
  CHECK_EQ(le(one, 40, 4), static_cast<std::uint32_t>(kFrames * 4));
  const auto pcm = wav_samples(one);
  CHECK_EQ(pcm[0], std::int16_t{32767});
  CHECK_EQ(pcm[1], std::int16_t{-32768});

  // No frames at all still gives a valid header.
  const std::string empty = encode(ExportFormat::Wav, dir / "empty.wav", {}, false);
  REQUIRE(empty.size() == 44);
  CHECK_EQ(le(empty, 4, 4), 36u);
  CHECK_EQ(le(empty, 40, 4), 0u);
}

void test_abort(const fs::path& dir) {
  const std::vector<float> signal = test_signal(10000);
  for (const ExportFormat f : {ExportFormat::Wav, ExportFormat::Flac, ExportFormat::Mp3}) {
    if (!format_available(f)) continue;
    const fs::path target = dir / ("abort" + std::string(extension(f)));
    const fs::path part = fs::path(target) += ".part";
    std::string err;
    {
      auto w = make_writer(f);
      REQUIRE(w->open(target, WriterParams{}, err));
      REQUIRE(w->write(signal.data(), 10000, err));
      CHECK(fs::exists(part));
      w->abort();
      CHECK(!fs::exists(part));
      CHECK(!fs::exists(target));
    }
    {  // destruction without finish() is an abort
      auto w = make_writer(f);
      REQUIRE(w->open(target, WriterParams{}, err));
    }
    CHECK(!fs::exists(part));
    auto w = make_writer(f);
    err.clear();
    CHECK(!w->open(dir / "no_such_dir" / "x", WriterParams{}, err));
    CHECK(!err.empty());
  }
}

// Lowers the file size limit, so real writes fail with EFBIG.
class FileSizeLimit {
 public:
  explicit FileSizeLimit(rlim_t bytes) {
    old_handler_ = std::signal(SIGXFSZ, SIG_IGN);
    REQUIRE(getrlimit(RLIMIT_FSIZE, &old_) == 0);
    const rlimit low{bytes, old_.rlim_max};
    REQUIRE(setrlimit(RLIMIT_FSIZE, &low) == 0);
  }
  ~FileSizeLimit() {
    setrlimit(RLIMIT_FSIZE, &old_);
    std::signal(SIGXFSZ, old_handler_);
  }

 private:
  rlimit old_{};
  void (*old_handler_)(int) = SIG_DFL;
};

void test_os_error_text(const fs::path& dir) {
  std::mt19937 rng(1);
  std::uniform_real_distribution<float> noise(-0.9f, 0.9f);
  std::vector<float> signal(200000 * 2);
  for (float& v : signal) v = noise(rng);
  const std::string reason = std::generic_category().message(EFBIG);
  for (const ExportFormat f : {ExportFormat::Wav, ExportFormat::Flac, ExportFormat::Mp3}) {
    if (!format_available(f)) continue;
    const fs::path target = dir / ("limit" + std::string(extension(f)));
    std::string err;
    {
      const FileSizeLimit limit(20000);
      auto w = make_writer(f);
      REQUIRE(w->open(target, WriterParams{}, err));
      CHECK(!(w->write(signal.data(), signal.size() / 2, err) && w->finish(err)));
    }
    CHECK_EQ(err, "write failed: " + reason);
    CHECK(!fs::exists(target));
  }
  CHECK(no_part_files(dir));
}

// An existing part file (another export, or anyone's file) is left alone.
void test_part_collision(const fs::path& dir) {
  const std::vector<float> a = test_signal(10000), b = test_signal(30000);
  for (const ExportFormat f : {ExportFormat::Wav, ExportFormat::Flac, ExportFormat::Mp3}) {
    if (!format_available(f)) continue;
    const std::string ext(extension(f));
    const std::string want = encode(f, dir / ("alone" + ext), a, false);
    const fs::path target = dir / ("same" + ext);
    const fs::path other = fs::path(target) += ".part";
    spit(other, "someone else's");
    std::string err;
    auto first = make_writer(f);
    auto second = make_writer(f);
    REQUIRE(first->open(target, WriterParams{}, err));
    REQUIRE(second->open(target, WriterParams{}, err));
    CHECK(first->part_path() != other);
    CHECK(second->part_path() != other);
    CHECK(first->part_path() != second->part_path());
    REQUIRE(first->write(a.data(), a.size() / 2, err));
    REQUIRE(second->write(b.data(), b.size() / 2, err));
    REQUIRE(first->finish(err));
    CHECK(slurp(target) == want);
    second->abort();
    CHECK(slurp(target) == want);
    CHECK_EQ(slurp(other), std::string("someone else's"));
    fs::remove(other);
  }
  CHECK(no_part_files(dir));
}

#ifdef HAVE_FLAC
struct Decoded {
  std::vector<std::int16_t> samples;
  unsigned rate = 0, channels = 0, bits = 0;
  bool error = false;
};

Decoded decode_flac(const fs::path& path) {
  Decoded d;
  FLAC__StreamDecoder* dec = FLAC__stream_decoder_new();
  REQUIRE(dec != nullptr);
  const auto write = [](const FLAC__StreamDecoder*, const FLAC__Frame* frame, const FLAC__int32* const buf[],
                        void* data) {
    auto& out = *static_cast<Decoded*>(data);
    out.rate = frame->header.sample_rate;
    out.channels = frame->header.channels;
    out.bits = frame->header.bits_per_sample;
    for (unsigned i = 0; i < frame->header.blocksize; ++i)
      for (unsigned c = 0; c < frame->header.channels; ++c) out.samples.push_back(static_cast<std::int16_t>(buf[c][i]));
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
  };
  const auto error = [](const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void* data) {
    static_cast<Decoded*>(data)->error = true;
  };
  REQUIRE(FLAC__stream_decoder_init_file(dec, path.c_str(), write, nullptr, error, &d) ==
          FLAC__STREAM_DECODER_INIT_STATUS_OK);
  CHECK(FLAC__stream_decoder_process_until_end_of_stream(dec));
  FLAC__stream_decoder_delete(dec);
  return d;
}
#endif

void test_flac(const fs::path& dir) {
#ifdef HAVE_FLAC
  std::vector<float> signal = test_signal(20000);
  signal[2] = 1.5f;
  signal[3] = -1.5f;
  encode(ExportFormat::Flac, dir / "t.flac", signal, true);
  const Decoded d = decode_flac(dir / "t.flac");
  CHECK(!d.error);
  CHECK_EQ(d.rate, 48000u);
  CHECK_EQ(d.channels, 2u);
  CHECK_EQ(d.bits, 16u);
  std::vector<std::int16_t> want;
  for (const float v : signal) want.push_back(float_to_int16(v));
  CHECK(d.samples == want);
#else
  (void)dir;
  std::puts("SKIP: FLAC not built");
#endif
}

void test_mp3(const fs::path& dir) {
  if (!format_available(ExportFormat::Mp3)) {
    std::puts("SKIP: MP3 not built");
    return;
  }
  constexpr std::size_t kFrames = 96000;
  const std::string mp3 = encode(ExportFormat::Mp3, dir / "t.mp3", test_signal(kFrames), true);
  REQUIRE(mp3.size() > 1000);
  const auto u = [&](std::size_t i) { return static_cast<unsigned char>(mp3[i]); };
  // MPEG-1 Layer III, 320 kbit/s, 48 kHz: 960 bytes per unpadded frame.
  CHECK_EQ(int{u(0)}, 0xFF);
  CHECK_EQ(u(1) & 0xE0, 0xE0);
  CHECK_EQ((u(1) >> 1) & 0x0F, 0x0D);  // version 1, layer III
  CHECK_EQ(u(2) >> 4, 14);             // 320 kbit/s
  CHECK_EQ((u(2) >> 2) & 3, 1);        // 48000 Hz
  // The first frame is LAME's Info tag, which carries encoder delay and padding.
  const std::size_t info = mp3.find("Info");
  REQUIRE(info != std::string::npos && info < 960);
  const std::size_t lame = mp3.find("LAME", info);
  REQUIRE(lame != std::string::npos && lame < 960);
  const int delay = (u(lame + 21) << 4) | (u(lame + 22) >> 4);
  const int padding = ((u(lame + 22) & 0x0F) << 8) | u(lame + 23);
  std::size_t frames = 0;
  for (std::size_t at = 0; at + 4 <= mp3.size();) {
    REQUIRE(u(at) == 0xFF);
    at += 960 + ((u(at + 2) >> 1) & 1);
    ++frames;
  }
  const double samples = static_cast<double>(frames - 1) * 1152 - delay - padding;
  CHECK(std::abs(samples / 48000.0 - 2.0) < 0.1);
}

Bytes test_module(int patterns) {
  test::ModuleSpec spec;
  spec.title = "export test";
  test::ModSample s;
  s.name = "saw";
  for (int i = 0; i < 64; ++i) s.data.push_back(static_cast<std::int8_t>(i * 4 - 128));
  s.loop_length = 64;
  spec.samples.push_back(s);
  test::ModPattern p;
  p.at(0, 0) = {49, 1, 0, 0};
  p.at(16, 1) = {56, 1, 0, 0};
  p.at(32, 2) = {61, 1, 0, 0};
  spec.patterns.push_back(p);
  spec.orders.assign(static_cast<std::size_t>(patterns), 0);
  return test::make_module(spec);
}

std::vector<std::int16_t> reference_render(const Bytes& bytes) {
  openmpt::module mod(static_cast<const void*>(bytes.data()), bytes.size());
  mod.set_repeat_count(0);
  std::vector<std::int16_t> out;
  std::vector<float> buf(kExportBlockFrames * 2);  // same block size as the export
  while (const std::size_t n = mod.read_interleaved_stereo(48000, kExportBlockFrames, buf.data())) {
    for (std::size_t i = 0; i < n * 2; ++i) out.push_back(float_to_int16(buf[i]));
  }
  return out;
}

ExportRequest request(const fs::path& input, const fs::path& output) {
  ExportRequest r;
  r.input = input;
  r.output = output;
  r.format = ExportFormat::Wav;
  return r;
}

// Polls until the predicate holds; fails the test after 20 s.
template <typename F>
void await(F done) {
  const auto end = std::chrono::steady_clock::now() + 20s;
  while (!done()) {
    REQUIRE(std::chrono::steady_clock::now() < end);
    std::this_thread::sleep_for(1ms);
  }
}

ExportState finished(const std::shared_ptr<ExportStatus>& s) {
  await([&] { return is_terminal(s->state.load(std::memory_order_acquire)); });
  return s->state.load(std::memory_order_acquire);
}

void await_state(const std::shared_ptr<ExportStatus>& s, ExportState want) {
  await([&] { return s->state.load(std::memory_order_acquire) == want; });
}

void await_idle(const ExportQueue& q) {
  await([&] { return q.state() == QueueState::Idle; });
}

// Holds every source at its first block until release() is called.
struct Gate {
  std::atomic<bool> open{false};
  std::atomic<int> started{0};
  std::atomic<int> renders{0};  // render() calls over all sources
};

class GatedSource final : public RenderSource {
 public:
  GatedSource(std::shared_ptr<const Bytes> b, std::shared_ptr<Gate> g) : inner_(*b), gate_(std::move(g)) {}
  std::size_t render(int rate, std::size_t frames, float* lr) override {
    ++gate_->renders;
    if (first_) {
      first_ = false;
      ++gate_->started;
      while (!gate_->open) std::this_thread::sleep_for(1ms);
    }
    return inner_.render(rate, frames, lr);
  }
  double duration_seconds() const override { return inner_.duration_seconds(); }

 private:
  DryRenderSource inner_;
  std::shared_ptr<Gate> gate_;
  bool first_ = true;
};

RenderSourceFactory gated(std::shared_ptr<Gate> gate) {
  return [gate](std::shared_ptr<const Bytes> b, const ExportRequest&) -> std::unique_ptr<RenderSource> {
    return std::make_unique<GatedSource>(std::move(b), gate);
  };
}

class EndlessSource final : public RenderSource {
 public:
  std::size_t render(int, std::size_t frames, float* lr) override {
    std::fill(lr, lr + frames * 2, 0.0f);
    return frames;
  }
  double duration_seconds() const override { return 0.1; }
};

// A real WAV writer whose write() fails while `failures` is positive.
class FailingWriter final : public Writer {
 public:
  explicit FailingWriter(std::shared_ptr<std::atomic<int>> f) : failures_(std::move(f)) {}
  bool open(const fs::path& t, const WriterParams& p, std::string& err) override { return wav_->open(t, p, err); }
  bool write(const float* lr, std::size_t frames, std::string& err) override {
    if (!wav_->write(lr, frames, err)) return false;
    if (failures_->load() > 0) {
      --*failures_;
      err = "No space left on device";
      return false;
    }
    return true;
  }
  bool finish(std::string& err) override { return wav_->finish(err); }
  void abort() noexcept override { wav_->abort(); }
  void set_target(const fs::path& t) override { wav_->set_target(t); }
  fs::path part_path() const override { return wav_->part_path(); }
  std::uint64_t bytes_written() const noexcept override { return wav_->bytes_written(); }

 private:
  std::unique_ptr<Writer> wav_ = make_writer(ExportFormat::Wav);
  std::shared_ptr<std::atomic<int>> failures_;
};

void test_dry_job(const fs::path& dir, const fs::path& mod, const Bytes& bytes) {
  const auto want = reference_render(bytes);
  REQUIRE(!want.empty());
  ExportQueue q;
  const auto s = q.enqueue(request(mod, dir / "dry.wav"));
  CHECK(finished(s) == ExportState::Done);
  CHECK(s->output == dir / "dry.wav");
  CHECK(!s->effects_applied);
  CHECK_EQ(s->frames_done.load(), static_cast<std::uint64_t>(want.size() / 2));
  CHECK(s->frames_total.load() > 0);
  CHECK_EQ(s->bytes_written.load(), static_cast<std::uint64_t>(fs::file_size(dir / "dry.wav")));
  CHECK(s->progress() > 0.9 && s->progress() <= 1.0);
  CHECK(wav_samples(slurp(dir / "dry.wav")) == want);

  // apply_effects without an effects source renders dry; bytes may replace the file.
  ExportRequest r = request("unused", dir / "fx.wav");
  r.bytes = std::make_shared<const Bytes>(bytes);
  r.apply_effects = true;
  const auto fx = q.enqueue(std::move(r));
  CHECK(finished(fx) == ExportState::Done);
  CHECK(!fx->effects_applied);
  CHECK(slurp(dir / "fx.wav") == slurp(dir / "dry.wav"));
}

void test_failures(const fs::path& dir, const fs::path& mod) {
  ExportQueue q;
  const auto missing = q.enqueue(request(dir / "missing.mod", dir / "missing.wav"));
  spit(dir / "junk.mod", "not a module");
  const auto junk = q.enqueue(request(dir / "junk.mod", dir / "junk.wav"));
  const auto good = q.enqueue(request(mod, dir / "after.wav"));
  CHECK(finished(missing) == ExportState::Failed);
  CHECK(finished(junk) == ExportState::Failed);
  CHECK(!missing->error.empty() && !junk->error.empty());
  CHECK(finished(good) == ExportState::Done);  // render failures do not pause
  CHECK(!fs::exists(dir / "missing.wav") && !fs::exists(dir / "junk.wav"));

  ExportQueue endless([](std::shared_ptr<const Bytes>, const ExportRequest&) -> std::unique_ptr<RenderSource> {
    return std::make_unique<EndlessSource>();
  });
  const auto e = endless.enqueue(request(mod, dir / "endless.wav"));
  CHECK(finished(e) == ExportState::Failed);
  CHECK(e->error.find("did not end") != std::string::npos);
  CHECK(!fs::exists(dir / "endless.wav"));
  CHECK(no_part_files(dir));

  ExportQueue none(make_dry_source, [](ExportFormat) -> std::unique_ptr<Writer> { return nullptr; });
  ExportRequest r = request(mod, dir / "none.flac");
  r.format = ExportFormat::Flac;
  const auto n = none.enqueue(std::move(r));
  CHECK(finished(n) == ExportState::Failed);
  CHECK(n->error.find("libFLAC") != std::string::npos);
}

void test_order_and_cancel(const fs::path& dir, const fs::path& mod) {
  {  // strictly one after another; cancel(status) continues with the next
    auto gate = std::make_shared<Gate>();
    ExportQueue q(gated(gate));
    const auto a = q.enqueue(request(mod, dir / "a.wav"));
    const auto b = q.enqueue(request(mod, dir / "b.wav"));
    const auto c = q.enqueue(request(mod, dir / "c.wav"));
    const auto d = q.enqueue(request(mod, dir / "d.wav"));
    await([&] { return gate->started == 1; });
    CHECK(a->state == ExportState::Running);
    CHECK(b->state == ExportState::Queued);
    CHECK_EQ(q.job_index(), 1u);
    CHECK_EQ(q.queue_length(), 4u);
    q.cancel(c);  // queued
    CHECK(c->state == ExportState::Cancelled);
    q.cancel(a);  // running
    gate->open = true;
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK(finished(b) == ExportState::Done);
    CHECK(finished(d) == ExportState::Done);
    CHECK(!fs::exists(dir / "a.wav") && !fs::exists(dir / "c.wav"));
    CHECK(fs::exists(dir / "b.wav") && fs::exists(dir / "d.wav"));
    await_idle(q);
    CHECK_EQ(q.job_index(), 4u);
  }
  {  // a cancelled later job does not move the positions of the others
    auto gate = std::make_shared<Gate>();
    std::atomic<std::uint32_t> index_at_build[4] = {};
    std::atomic<int> builds{0};
    ExportQueue* queue = nullptr;
    ExportQueue q([&](std::shared_ptr<const Bytes> b, const ExportRequest&) -> std::unique_ptr<RenderSource> {
      index_at_build[builds++] = queue->job_index();
      return std::make_unique<GatedSource>(std::move(b), gate);
    });
    queue = &q;
    const auto a = q.enqueue(request(mod, dir / "i.wav"));
    const auto b = q.enqueue(request(mod, dir / "j.wav"));
    const auto c = q.enqueue(request(mod, dir / "k.wav"));
    const auto d = q.enqueue(request(mod, dir / "l.wav"));
    await([&] { return gate->started == 1; });
    q.cancel(c);
    gate->open = true;
    CHECK(finished(d) == ExportState::Done);
    CHECK(finished(a) == ExportState::Done && finished(b) == ExportState::Done);
    CHECK_EQ(builds.load(), 3);
    CHECK_EQ(index_at_build[0].load(), 1u);
    CHECK_EQ(index_at_build[1].load(), 2u);
    CHECK_EQ(index_at_build[2].load(), 4u);
  }
  {  // a running job stops within one block: no render() after the one in flight
    auto gate = std::make_shared<Gate>();
    ExportQueue q(gated(gate));
    const auto a = q.enqueue(request(mod, dir / "block.wav"));
    await([&] { return gate->started == 1; });
    q.cancel(a);
    gate->open = true;
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK_EQ(gate->renders.load(), 1);
    CHECK(!fs::exists(dir / "block.wav"));
  }
  {  // cancel_all stops the queue, which stays usable
    auto gate = std::make_shared<Gate>();
    ExportQueue q(gated(gate));
    const auto a = q.enqueue(request(mod, dir / "e.wav"));
    const auto b = q.enqueue(request(mod, dir / "f.wav"));
    await([&] { return gate->started == 1; });
    const auto start = std::chrono::steady_clock::now();
    q.cancel_all();
    gate->open = true;
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK(finished(b) == ExportState::Cancelled);
    CHECK(std::chrono::steady_clock::now() - start < 1s);
    await_idle(q);
    CHECK(!fs::exists(dir / "e.wav") && !fs::exists(dir / "f.wav"));
    CHECK(finished(q.enqueue(request(mod, dir / "g.wav"))) == ExportState::Done);
    CHECK_EQ(q.queue_length(), 1u);
  }
  {  // cancel right after start; the destructor cancels and joins
    ExportQueue q;
    const auto a = q.enqueue(request(mod, dir / "h.wav"));
    q.cancel(a);
    const auto start = std::chrono::steady_clock::now();
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK(std::chrono::steady_clock::now() - start < 1s);
    CHECK(!fs::exists(dir / "h.wav"));
  }
  CHECK(no_part_files(dir));
}

void test_overwrite(const fs::path& dir, const fs::path& mod) {
  const fs::path x = dir / "x.wav", y = dir / "y.wav";
  spit(x, "old x");
  spit(y, "old y");
  ExportQueue q;
  {  // keep_both
    ExportRequest r = request(mod, x);
    r.overwrite = OverwritePolicy::KeepBoth;
    const auto a = q.enqueue(r);
    const auto b = q.enqueue(r);
    CHECK(finished(a) == ExportState::Done);
    CHECK(finished(b) == ExportState::Done);
    CHECK(a->output == dir / "x_2.wav");
    CHECK(b->output == dir / "x_3.wav");
    CHECK_EQ(slurp(x), std::string("old x"));
  }
  {  // skip
    ExportRequest r = request(mod, x);
    r.overwrite = OverwritePolicy::Skip;
    CHECK(finished(q.enqueue(r)) == ExportState::Skipped);
    CHECK_EQ(slurp(x), std::string("old x"));
  }
  {  // ask: the queue waits; an answer without "apply to the rest" asks again
    const auto a = q.enqueue(request(mod, x));
    const auto b = q.enqueue(request(mod, y));
    await_state(a, ExportState::NeedsDecision);
    CHECK(q.state() == QueueState::NeedsDecision);
    CHECK(a->target == x);
    CHECK(b->state == ExportState::Queued);
    q.resolve(OverwritePolicy::Ask);  // ignored
    q.retry();                        // not paused: ignored
    CHECK(a->state == ExportState::NeedsDecision);
    q.resolve(OverwritePolicy::Skip);
    CHECK(finished(a) == ExportState::Skipped);
    await_state(b, ExportState::NeedsDecision);
    q.resolve(OverwritePolicy::KeepBoth);
    CHECK(finished(b) == ExportState::Done);
    CHECK(b->output == dir / "y_2.wav");
  }
  {  // apply to the rest
    const auto a = q.enqueue(request(mod, x));
    const auto b = q.enqueue(request(mod, y));
    await_state(a, ExportState::NeedsDecision);
    q.resolve(OverwritePolicy::Overwrite, true);
    CHECK(finished(a) == ExportState::Done);
    CHECK(finished(b) == ExportState::Done);
    CHECK(slurp(x).substr(0, 4) == "RIFF");
    CHECK(slurp(y).substr(0, 4) == "RIFF");
  }
  {  // cancel while waiting goes on with the next; cancel_all stops
    const auto a = q.enqueue(request(mod, x));
    const auto b = q.enqueue(request(mod, dir / "z.wav"));
    await_state(a, ExportState::NeedsDecision);
    q.cancel(a);
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK(finished(b) == ExportState::Done);
    const auto c = q.enqueue(request(mod, x));
    const auto d = q.enqueue(request(mod, y));
    await_state(c, ExportState::NeedsDecision);
    q.cancel_all();
    CHECK(finished(c) == ExportState::Cancelled);
    CHECK(finished(d) == ExportState::Cancelled);
    await_idle(q);
  }
  {  // a file that appears during the render is asked about, not replaced
    auto gate = std::make_shared<Gate>();
    ExportQueue g(gated(gate));
    const auto a = g.enqueue(request(mod, dir / "late.wav"));
    await([&] { return gate->started == 1; });
    spit(dir / "late.wav", "someone else's");
    gate->open = true;
    await_state(a, ExportState::NeedsDecision);
    CHECK(a->target == dir / "late.wav");
    CHECK(no_part_files(dir));
    g.resolve(OverwritePolicy::KeepBoth);
    CHECK(finished(a) == ExportState::Done);
    CHECK(a->output == dir / "late_2.wav");
    CHECK_EQ(slurp(dir / "late.wav"), std::string("someone else's"));
  }
  {  // the same with KeepBoth renames without asking
    auto gate = std::make_shared<Gate>();
    ExportQueue g(gated(gate));
    ExportRequest r = request(mod, dir / "late_keep.wav");
    r.overwrite = OverwritePolicy::KeepBoth;
    const auto a = g.enqueue(r);
    await([&] { return gate->started == 1; });
    spit(dir / "late_keep.wav", "someone else's");
    gate->open = true;
    CHECK(finished(a) == ExportState::Done);
    CHECK(a->output == dir / "late_keep_2.wav");
    CHECK_EQ(slurp(dir / "late_keep.wav"), std::string("someone else's"));
  }
  {  // never onto the input
    const fs::path in = dir / "self.wav";
    fs::copy_file(mod, in);
    ExportRequest r = request(in, in);
    r.overwrite = OverwritePolicy::Overwrite;
    const auto a = q.enqueue(r);
    CHECK(finished(a) == ExportState::Failed);
    CHECK(slurp(in) == slurp(mod));
  }
}

void test_write_failure(const fs::path& dir, const fs::path& mod) {
  auto failures = std::make_shared<std::atomic<int>>(0);
  ExportQueue q(make_dry_source, [failures](ExportFormat) -> std::unique_ptr<Writer> {
    return std::make_unique<FailingWriter>(failures);
  });
  const auto pause = [&](const std::shared_ptr<ExportStatus>& s, const fs::path& target) {
    await_state(s, ExportState::Paused);
    CHECK(q.state() == QueueState::Paused);
    CHECK_EQ(s->error, std::string("No space left on device"));
    CHECK(s->bytes_written.load() > 44);
    CHECK(s->bytes_total.load() > s->bytes_written.load());
    CHECK(s->deleted_file == (fs::path(target) += ".part"));
    CHECK(!fs::exists(target));
    CHECK(no_part_files(dir));
  };
  {  // retry
    *failures = 1;
    const auto a = q.enqueue(request(mod, dir / "r.wav"));
    const auto b = q.enqueue(request(mod, dir / "s.wav"));
    pause(a, dir / "r.wav");
    CHECK(b->state == ExportState::Queued);
    q.retry();
    CHECK(finished(a) == ExportState::Done);
    CHECK(finished(b) == ExportState::Done);
    CHECK(a->error.empty());
  }
  {  // skip
    *failures = 1;
    const auto a = q.enqueue(request(mod, dir / "t.wav"));
    const auto b = q.enqueue(request(mod, dir / "u.wav"));
    pause(a, dir / "t.wav");
    q.skip();
    CHECK(a->state == ExportState::Failed);
    CHECK(finished(b) == ExportState::Done);
    CHECK(!fs::exists(dir / "t.wav"));
  }
  {  // cancel_all; finished files stay
    const auto done = q.enqueue(request(mod, dir / "kept.wav"));
    CHECK(finished(done) == ExportState::Done);
    *failures = 1;
    const auto a = q.enqueue(request(mod, dir / "v.wav"));
    const auto b = q.enqueue(request(mod, dir / "w.wav"));
    pause(a, dir / "v.wav");
    q.cancel_all();
    CHECK(finished(a) == ExportState::Cancelled);
    CHECK(finished(b) == ExportState::Cancelled);
    await_idle(q);
    CHECK(fs::exists(dir / "kept.wav"));
    CHECK(!fs::exists(dir / "w.wav"));
  }
  {  // a folder that does not exist pauses too; nothing was deleted
    ExportQueue real;
    const auto a = real.enqueue(request(mod, dir / "gone" / "a.wav"));
    await_state(a, ExportState::Paused);
    CHECK(!a->error.empty());
    CHECK(a->deleted_file.empty());
  }  // the destructor ends a paused queue
}

// Runs the executable; returns its exit code.
int run(const std::string& exe, std::vector<std::string> args, const fs::path& cwd) {
  std::vector<char*> argv;
  args.insert(args.begin(), exe);
  for (auto& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    if (chdir(cwd.c_str()) != 0) _exit(127);
    execv(exe.c_str(), argv.data());
    _exit(127);
  }
  int status = 0;
  REQUIRE(waitpid(pid, &status, 0) == pid);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Under nohup (SIGHUP and SIGINT ignored on entry) the export is not cancelled.
void test_cli_ignored_signals(const std::string& exe, const fs::path& dir) {
  const fs::path cwd = dir / "nohup";
  fs::create_directory(cwd);
  test::write_file(cwd / "long.mod", test_module(128));
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    std::signal(SIGHUP, SIG_IGN);
    std::signal(SIGINT, SIG_IGN);
    if (chdir(cwd.c_str()) != 0) _exit(127);
    execl(exe.c_str(), exe.c_str(), "--export", "out.wav", "long.mod", static_cast<char*>(nullptr));
    _exit(127);
  }
  await([&] { return fs::exists(cwd / "out.wav.part") || fs::exists(cwd / "out.wav"); });
  CHECK(!fs::exists(cwd / "out.wav"));  // still rendering when the signals arrive
  kill(pid, SIGHUP);
  kill(pid, SIGINT);
  int status = 0;
  REQUIRE(waitpid(pid, &status, 0) == pid);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  CHECK(fs::exists(cwd / "out.wav"));
}

// A signal cancels --export: non-zero exit, neither the file nor its part.
void test_cli_signal_cancels(const std::string& exe, const fs::path& dir) {
  for (const int sig : {SIGINT, SIGTERM}) {
    const fs::path cwd = dir / ("signal" + std::to_string(sig));
    fs::create_directory(cwd);
    test::write_file(cwd / "long.mod", test_module(128));
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
      std::signal(sig, SIG_DFL);  // the test itself may run with it ignored
      if (chdir(cwd.c_str()) != 0) _exit(127);
      execl(exe.c_str(), exe.c_str(), "--export", "out.wav", "long.mod", static_cast<char*>(nullptr));
      _exit(127);
    }
    await([&] { return fs::exists(cwd / "out.wav.part") || fs::exists(cwd / "out.wav"); });
    CHECK(!fs::exists(cwd / "out.wav"));  // still rendering when the signal arrives
    kill(pid, sig);
    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 1);
    CHECK(!fs::exists(cwd / "out.wav"));
    CHECK(no_part_files(cwd));
  }
}

void test_cli(const std::string& exe, const fs::path& dir, const Bytes& bytes) {
  const fs::path cwd = dir / "cli";
  fs::create_directory(cwd);
  test::write_file(cwd / "in.mod", bytes);
  CHECK_EQ(run(exe, {"--export", "out.wav", "in.mod"}, cwd), 0);
  CHECK(wav_samples(slurp(cwd / "out.wav")) == reference_render(bytes));
  CHECK_EQ(run(exe, {"--export", "out.wav", "in.mod"}, cwd), 0);
  CHECK(fs::exists(cwd / "out_2.wav"));
  spit(cwd / "out.wav", "old");
  CHECK_EQ(run(exe, {"--export", "out.wav", "--overwrite", "in.mod"}, cwd), 0);
  CHECK(slurp(cwd / "out.wav").substr(0, 4) == "RIFF");
  for (const ExportFormat f : {ExportFormat::Flac, ExportFormat::Mp3}) {
    const std::string name = "o" + std::string(extension(f));
    CHECK_EQ(run(exe, {"--export", name, "in.mod"}, cwd), format_available(f) ? 0 : 1);
    CHECK_EQ(fs::exists(cwd / name), format_available(f));
  }

  CHECK(run(exe, {"--export", "bad.xyz", "in.mod"}, cwd) != 0);
  CHECK(run(exe, {"--export", "m.wav", "missing.mod"}, cwd) != 0);
  CHECK(run(exe, {"--export", "two.wav", "in.mod", "in.mod"}, cwd) != 0);
  spit(cwd / "junk.mod", "not a module");
  CHECK(run(exe, {"--export", "j.wav", "junk.mod"}, cwd) != 0);
  CHECK(run(exe, {"--export", "nodir/n.wav", "in.mod"}, cwd) != 0);
  for (const char* name : {"bad.xyz", "m.wav", "two.wav", "j.wav", "nodir"}) CHECK(!fs::exists(cwd / name));
  CHECK(no_part_files(cwd));
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 2);
  std::string tmpl = (fs::temp_directory_path() / "modconductor-export-XXXXXX").string();
  REQUIRE(mkdtemp(tmpl.data()) != nullptr);
  const fs::path dir = tmpl;
  const Bytes bytes = test_module(2);
  const fs::path mod = dir / "test.mod";
  test::write_file(mod, bytes);

  test_helpers();
  test_wav(dir);
  test_abort(dir);
  test_os_error_text(dir);
  test_part_collision(dir);
  test_flac(dir);
  test_mp3(dir);
  test_dry_job(dir, mod, bytes);
  test_failures(dir, mod);
  test_order_and_cancel(dir, mod);
  test_overwrite(dir, mod);
  test_write_failure(dir, mod);
  test_cli(argv[1], dir, bytes);
  test_cli_ignored_signals(argv[1], dir);
  test_cli_signal_cancels(argv[1], dir);

  std::error_code ec;
  fs::remove_all(dir, ec);
  return check::report();
}
