#pragma once

// Streaming audio file writers for export. Each takes interleaved stereo float
// blocks of any size and keeps at most kExportBlockFrames of them in memory, so
// memory use does not depend on the length of the song. Output is 16-bit PCM
// (WAV, FLAC) or CBR MP3.
//
// A writer writes to "<target>.part" and renames it to <target> only after
// finish() succeeds; abort() (also run by the destructor) removes the .part, so
// a failed or cancelled export leaves nothing behind. The part file is created
// exclusively: if "<target>.part" exists (another export to the same target, or
// someone's file), "<target>.<pid>[.<n>].part" is used and the other file is
// left alone.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace modconductor {

enum class ExportFormat { Wav, Flac, Mp3 };

// Frames per block: the render loop's buffer and the writers' largest scratch.
inline constexpr std::size_t kExportBlockFrames = 4096;

struct WriterParams {
  int sample_rate = 48000;
  int channels = 2;       // only stereo is supported
  int mp3_bitrate = 320;  // kbit/s, constant
  int flac_level = 5;     // 0..8
};

// False when the library for the format was not found at build time.
bool format_available(ExportFormat format);
// The error text for an unavailable format; names the missing library.
std::string unavailable_reason(ExportFormat format);
// ".wav" / ".flac" / ".mp3", case-insensitive; nullopt for anything else.
std::optional<ExportFormat> format_from_path(const std::filesystem::path& path);
std::string_view extension(ExportFormat format);     // ".wav"
std::string_view display_name(ExportFormat format);  // "WAV"

// Clamps to [-1, 1] and converts (+1 -> 32767, -1 -> -32768; NaN -> 0).
std::int16_t float_to_int16(float sample);

class Writer {
 public:
  Writer() = default;
  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;
  virtual ~Writer() = default;

  virtual bool open(const std::filesystem::path& target, const WriterParams& params, std::string& err) = 0;
  // `lr` holds `frames` interleaved stereo frames.
  virtual bool write(const float* lr, std::size_t frames, std::string& err) = 0;
  // Completes the file and renames it to the target (replacing what is there).
  virtual bool finish(std::string& err) = 0;
  // Closes and deletes the .part file. Does nothing after a successful finish().
  virtual void abort() noexcept = 0;

  // Changes the name finish() renames to; the .part file stays where it is.
  virtual void set_target(const std::filesystem::path& target) = 0;
  // The .part file while one exists, else empty.
  virtual std::filesystem::path part_path() const = 0;
  // Bytes of output produced so far.
  virtual std::uint64_t bytes_written() const noexcept = 0;
};

// The .part / rename logic shared by the three writers. A derived class must
// call abort() in its destructor.
class PartFileWriter : public Writer {
 public:
  bool open(const std::filesystem::path& target, const WriterParams& params, std::string& err) final;
  bool write(const float* lr, std::size_t frames, std::string& err) final;
  bool finish(std::string& err) final;
  void abort() noexcept final;
  void set_target(const std::filesystem::path& target) final { target_ = target; }
  std::filesystem::path part_path() const final { return created_ ? part_ : std::filesystem::path{}; }
  std::uint64_t bytes_written() const noexcept final { return bytes_; }

 protected:
  // `part` already exists, empty and owned by this writer; opens it.
  virtual bool open_part(const std::filesystem::path& part, const WriterParams& params, std::string& err) = 0;
  // At most kExportBlockFrames frames.
  virtual bool write_block(const float* lr, std::size_t frames, std::string& err) = 0;
  // Writes trailers and closes the file.
  virtual bool finish_part(std::string& err) = 0;
  // Releases the encoder and closes the file; safe to call repeatedly.
  virtual void close_part() noexcept = 0;

  std::uint64_t bytes_ = 0;

 private:
  // Creates a new, empty part file for target_ and sets part_.
  bool reserve_part(std::string& err);

  std::filesystem::path target_, part_;
  bool open_ = false;
  bool created_ = false;
};

// nullptr when the format was not built.
std::unique_ptr<Writer> make_writer(ExportFormat format);

namespace detail {
std::unique_ptr<Writer> make_wav_writer();
std::unique_ptr<Writer> make_flac_writer();  // nullptr without HAVE_FLAC
std::unique_ptr<Writer> make_mp3_writer();   // nullptr without HAVE_LAME
// "<what>: <strerror(errno)>"
std::string errno_message(std::string_view what);
}  // namespace detail

}  // namespace modconductor
