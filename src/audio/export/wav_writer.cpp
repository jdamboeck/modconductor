// 16-bit PCM RIFF/WAVE. The header goes out with zero sizes and is patched in
// finish().

#include <array>
#include <cerrno>
#include <cstring>

#include "audio/export/writer.hpp"

namespace modconductor {
namespace {

constexpr std::size_t kHeaderBytes = 44;
// The RIFF chunk size (36 + data) is a 32-bit field.
constexpr std::uint64_t kMaxDataBytes = 0xFFFFFFFFull - 36;

void put_le(unsigned char* at, std::uint32_t v, int bytes) {
  for (int i = 0; i < bytes; ++i) at[i] = static_cast<unsigned char>(v >> (8 * i));
}

class WavWriter final : public PartFileWriter {
 public:
  ~WavWriter() override { abort(); }

 private:
  bool open_part(const std::filesystem::path& part, const WriterParams& params, std::string& err) override {
    errno = 0;
    file_ = std::fopen(part.c_str(), "wb");
    if (!file_) {
      err = detail::errno_message("cannot create output file");
      return false;
    }
    mark_created();
    data_bytes_ = 0;
    rate_ = static_cast<std::uint32_t>(params.sample_rate);
    return write_header(err);
  }

  bool write_header(std::string& err) {
    std::array<unsigned char, kHeaderBytes> h{};
    std::memcpy(&h[0], "RIFF", 4);
    put_le(&h[4], data_bytes_ ? static_cast<std::uint32_t>(36 + data_bytes_) : 0, 4);
    std::memcpy(&h[8], "WAVEfmt ", 8);
    put_le(&h[16], 16, 4);         // fmt chunk size
    put_le(&h[20], 1, 2);          // PCM
    put_le(&h[22], 2, 2);          // channels
    put_le(&h[24], rate_, 4);
    put_le(&h[28], rate_ * 4, 4);  // byte rate
    put_le(&h[32], 4, 2);          // block align
    put_le(&h[34], 16, 2);         // bits per sample
    std::memcpy(&h[36], "data", 4);
    put_le(&h[40], static_cast<std::uint32_t>(data_bytes_), 4);
    errno = 0;
    if (std::fwrite(h.data(), 1, h.size(), file_) != h.size()) {
      err = detail::errno_message("write failed");
      return false;
    }
    if (bytes_ < kHeaderBytes) bytes_ = kHeaderBytes;
    return true;
  }

  bool write_block(const float* lr, std::size_t frames, std::string& err) override {
    const std::size_t n = frames * 4;
    if (data_bytes_ + n > kMaxDataBytes) {
      err = "output exceeds the 4 GiB WAV limit";
      return false;
    }
    for (std::size_t i = 0; i < frames * 2; ++i) {
      put_le(&buf_[i * 2], static_cast<std::uint16_t>(float_to_int16(lr[i])), 2);
    }
    errno = 0;
    const std::size_t done = std::fwrite(buf_.data(), 1, n, file_);
    bytes_ += done;
    data_bytes_ += done;
    if (done != n) {
      err = detail::errno_message("write failed");
      return false;
    }
    return true;
  }

  bool finish_part(std::string& err) override {
    errno = 0;
    if (std::fseek(file_, 0, SEEK_SET) != 0) {
      err = detail::errno_message("write failed");
      return false;
    }
    if (!write_header(err)) return false;
    errno = 0;
    std::FILE* f = file_;
    file_ = nullptr;
    if (std::fclose(f) != 0) {
      err = detail::errno_message("write failed");
      return false;
    }
    return true;
  }

  void close_part() noexcept override {
    if (file_) std::fclose(file_);
    file_ = nullptr;
  }

  std::FILE* file_ = nullptr;
  std::uint64_t data_bytes_ = 0;
  std::uint32_t rate_ = 48000;
  std::array<unsigned char, kExportBlockFrames * 4> buf_{};
};

}  // namespace

namespace detail {
std::unique_ptr<Writer> make_wav_writer() { return std::make_unique<WavWriter>(); }
}  // namespace detail

}  // namespace modconductor
