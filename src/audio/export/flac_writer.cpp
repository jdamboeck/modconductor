#include "audio/export/writer.hpp"

#ifdef HAVE_FLAC

#include <array>
#include <cerrno>

#include <FLAC/stream_encoder.h>

namespace modconductor {
namespace {

class FlacWriter final : public PartFileWriter {
 public:
  ~FlacWriter() override { abort(); }

 private:
  bool open_part(const std::filesystem::path& part, const WriterParams& params, std::string& err) override {
    encoder_ = FLAC__stream_encoder_new();
    if (!encoder_) {
      err = "cannot create the FLAC encoder";
      return false;
    }
    FLAC__stream_encoder_set_channels(encoder_, 2);
    FLAC__stream_encoder_set_bits_per_sample(encoder_, 16);
    FLAC__stream_encoder_set_sample_rate(encoder_, static_cast<std::uint32_t>(params.sample_rate));
    FLAC__stream_encoder_set_compression_level(encoder_, static_cast<std::uint32_t>(params.flac_level));
    errno = 0;
    const auto status = FLAC__stream_encoder_init_file(encoder_, part.c_str(), &FlacWriter::progress, this);
    if (status != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
      // ENCODER_ERROR covers a failed fopen; the state then says IO_ERROR.
      if (status == FLAC__STREAM_ENCODER_INIT_STATUS_ENCODER_ERROR) {
        err = failure("cannot create output file");
      } else {
        err = std::string("cannot start the FLAC encoder: ") + FLAC__StreamEncoderInitStatusString[status];
      }
      return false;
    }
    return true;
  }

  std::string failure(const char* what) const {
    const auto state = FLAC__stream_encoder_get_state(encoder_);
    // A failed write inside libFLAC's file callback gives CLIENT_ERROR, not
    // IO_ERROR. errno is cleared before every libFLAC call.
    const bool os_error = state == FLAC__STREAM_ENCODER_IO_ERROR ||
                          ((state == FLAC__STREAM_ENCODER_CLIENT_ERROR ||
                            state == FLAC__STREAM_ENCODER_FRAMING_ERROR) &&
                           errno != 0);
    if (os_error) return detail::errno_message(what);
    return std::string(what) + ": " + FLAC__StreamEncoderStateString[state];
  }

  static void progress(const FLAC__StreamEncoder*, FLAC__uint64 bytes, FLAC__uint64, std::uint32_t,
                       std::uint32_t, void* self) {
    static_cast<FlacWriter*>(self)->bytes_ = bytes;
  }

  bool write_block(const float* lr, std::size_t frames, std::string& err) override {
    for (std::size_t i = 0; i < frames * 2; ++i) buf_[i] = float_to_int16(lr[i]);
    errno = 0;
    if (!FLAC__stream_encoder_process_interleaved(encoder_, buf_.data(), static_cast<std::uint32_t>(frames))) {
      err = failure("write failed");
      return false;
    }
    return true;
  }

  bool finish_part(std::string& err) override {
    errno = 0;
    if (!FLAC__stream_encoder_finish(encoder_)) {
      err = failure("write failed");
      return false;
    }
    close_part();
    return true;
  }

  void close_part() noexcept override {
    if (encoder_) FLAC__stream_encoder_delete(encoder_);
    encoder_ = nullptr;
  }

  FLAC__StreamEncoder* encoder_ = nullptr;
  std::array<FLAC__int32, kExportBlockFrames * 2> buf_{};
};

}  // namespace

namespace detail {
std::unique_ptr<Writer> make_flac_writer() { return std::make_unique<FlacWriter>(); }
}  // namespace detail

}  // namespace modconductor

#else

namespace modconductor::detail {
std::unique_ptr<Writer> make_flac_writer() { return nullptr; }
}  // namespace modconductor::detail

#endif
