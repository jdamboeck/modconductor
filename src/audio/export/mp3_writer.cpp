#include "audio/export/writer.hpp"

#ifdef HAVE_LAME

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdarg>

#include <lame/lame.h>

namespace modconductor {
namespace {

void silent(const char*, va_list) {}  // LAME must not print to the terminal

class Mp3Writer final : public PartFileWriter {
 public:
  ~Mp3Writer() override { abort(); }

 private:
  bool open_part(const std::filesystem::path& part, const WriterParams& params, std::string& err) override {
    lame_ = lame_init();
    if (!lame_) {
      err = "cannot create the MP3 encoder";
      return false;
    }
    lame_set_errorf(lame_, &silent);
    lame_set_debugf(lame_, &silent);
    lame_set_msgf(lame_, &silent);
    lame_set_num_channels(lame_, 2);
    lame_set_in_samplerate(lame_, params.sample_rate);
    lame_set_out_samplerate(lame_, params.sample_rate);
    lame_set_brate(lame_, params.mp3_bitrate);
    lame_set_mode(lame_, STEREO);
    lame_set_quality(lame_, 2);
    if (lame_init_params(lame_) < 0) {
      err = "invalid MP3 encoder settings";
      return false;
    }
    errno = 0;
    file_ = std::fopen(part.c_str(), "wb");
    if (!file_) {
      err = detail::errno_message("cannot create output file");
      return false;
    }
    mark_created();
    return true;
  }

  bool emit(int n, std::string& err) {
    if (n < 0) {
      err = "MP3 encoding error " + std::to_string(n);
      return false;
    }
    errno = 0;
    const std::size_t want = static_cast<std::size_t>(n);
    const std::size_t done = std::fwrite(out_.data(), 1, want, file_);
    bytes_ += done;
    if (done != want) {
      err = detail::errno_message("write failed");
      return false;
    }
    return true;
  }

  bool write_block(const float* lr, std::size_t frames, std::string& err) override {
    for (std::size_t i = 0; i < frames * 2; ++i) {
      in_[i] = std::isnan(lr[i]) ? 0.0f : std::clamp(lr[i], -1.0f, 1.0f);
    }
    return emit(lame_encode_buffer_interleaved_ieee_float(lame_, in_.data(), static_cast<int>(frames),
                                                          out_.data(), static_cast<int>(out_.size())),
                err);
  }

  bool finish_part(std::string& err) override {
    if (!emit(lame_encode_flush(lame_, out_.data(), static_cast<int>(out_.size())), err)) return false;
    // LAME left an empty Info frame at the start; fill in length, delay and padding.
    const std::size_t tag = lame_get_lametag_frame(lame_, out_.data(), out_.size());
    if (tag > 0 && tag <= out_.size()) {
      errno = 0;
      if (std::fseek(file_, 0, SEEK_SET) != 0 || std::fwrite(out_.data(), 1, tag, file_) != tag) {
        err = detail::errno_message("write failed");
        return false;
      }
    }
    errno = 0;
    std::FILE* f = file_;
    file_ = nullptr;
    if (std::fclose(f) != 0) {
      err = detail::errno_message("write failed");
      return false;
    }
    close_part();
    return true;
  }

  void close_part() noexcept override {
    if (lame_) lame_close(lame_);
    lame_ = nullptr;
    if (file_) std::fclose(file_);
    file_ = nullptr;
  }

  lame_t lame_ = nullptr;
  std::FILE* file_ = nullptr;
  std::array<float, kExportBlockFrames * 2> in_{};
  std::array<unsigned char, kExportBlockFrames * 5 / 4 + 7200> out_{};
};

}  // namespace

namespace detail {
std::unique_ptr<Writer> make_mp3_writer() { return std::make_unique<Mp3Writer>(); }
}  // namespace detail

}  // namespace modconductor

#else

namespace modconductor::detail {
std::unique_ptr<Writer> make_mp3_writer() { return nullptr; }
}  // namespace modconductor::detail

#endif
