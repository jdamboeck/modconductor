#include "audio/export/writer.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <system_error>

#include <unistd.h>

namespace modconductor {

bool format_available(ExportFormat format) {
  switch (format) {
    case ExportFormat::Wav:
      return true;
    case ExportFormat::Flac:
#ifdef HAVE_FLAC
      return true;
#else
      return false;
#endif
    case ExportFormat::Mp3:
#ifdef HAVE_LAME
      return true;
#else
      return false;
#endif
  }
  return false;
}

std::string unavailable_reason(ExportFormat format) {
  if (format == ExportFormat::Flac) return "FLAC support not built (libFLAC not found)";
  if (format == ExportFormat::Mp3) return "MP3 support not built (LAME not found)";
  return "format not supported";
}

std::optional<ExportFormat> format_from_path(const std::filesystem::path& path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const ExportFormat f : {ExportFormat::Wav, ExportFormat::Flac, ExportFormat::Mp3}) {
    if (ext == extension(f)) return f;
  }
  return std::nullopt;
}

std::string_view extension(ExportFormat format) {
  switch (format) {
    case ExportFormat::Wav: return ".wav";
    case ExportFormat::Flac: return ".flac";
    case ExportFormat::Mp3: return ".mp3";
  }
  return ".wav";
}

std::string_view display_name(ExportFormat format) {
  switch (format) {
    case ExportFormat::Wav: return "WAV";
    case ExportFormat::Flac: return "FLAC";
    case ExportFormat::Mp3: return "MP3";
  }
  return "WAV";
}

std::int16_t float_to_int16(float sample) {
  if (std::isnan(sample)) return 0;
  sample = std::clamp(sample, -1.0f, 1.0f);
  return static_cast<std::int16_t>(sample >= 0.0f ? sample * 32767.0f : sample * 32768.0f);
}

bool PartFileWriter::open(const std::filesystem::path& target, const WriterParams& params, std::string& err) {
  abort();
  bytes_ = 0;
  if (params.channels != 2 || params.sample_rate <= 0) {
    err = "unsupported channel count or sample rate";
    return false;
  }
  target_ = target;
  if (!reserve_part(err)) return false;
  if (!open_part(part_, params, err)) {
    abort();
    return false;
  }
  open_ = true;
  return true;
}

bool PartFileWriter::reserve_part(std::string& err) {
  const std::string pid = std::to_string(getpid());
  for (int attempt = 0; attempt < 100; ++attempt) {
    part_ = target_;
    if (attempt > 0) part_ += "." + pid;
    if (attempt > 1) part_ += "." + std::to_string(attempt);
    part_ += ".part";
    errno = 0;
    if (std::FILE* f = std::fopen(part_.c_str(), "wbx")) {  // x: O_EXCL
      std::fclose(f);
      created_ = true;
      return true;
    }
    if (errno != EEXIST) break;
  }
  err = detail::errno_message("cannot create output file");
  return false;
}

bool PartFileWriter::write(const float* lr, std::size_t frames, std::string& err) {
  if (!open_) {
    err = "writer is not open";
    return false;
  }
  while (frames > 0) {
    const std::size_t n = std::min(frames, kExportBlockFrames);
    if (!write_block(lr, n, err)) return false;
    lr += n * 2;
    frames -= n;
  }
  return true;
}

bool PartFileWriter::finish(std::string& err) {
  if (!open_) {
    err = "writer is not open";
    return false;
  }
  open_ = false;
  if (!finish_part(err)) return false;  // the .part stays until abort()
  std::error_code ec;
  std::filesystem::rename(part_, target_, ec);
  if (ec) {
    err = "cannot rename to " + target_.string() + ": " + ec.message();
    return false;
  }
  created_ = false;
  return true;
}

void PartFileWriter::abort() noexcept {
  close_part();
  open_ = false;
  if (created_) {
    std::error_code ec;
    std::filesystem::remove(part_, ec);
    created_ = false;
  }
}

std::unique_ptr<Writer> make_writer(ExportFormat format) {
  switch (format) {
    case ExportFormat::Wav: return detail::make_wav_writer();
    case ExportFormat::Flac: return detail::make_flac_writer();
    case ExportFormat::Mp3: return detail::make_mp3_writer();
  }
  return nullptr;
}

namespace detail {
std::string errno_message(std::string_view what) {
  const int e = errno;
  std::string s(what);
  if (e != 0) s += ": " + std::generic_category().message(e);
  return s;
}
}  // namespace detail

}  // namespace modconductor
