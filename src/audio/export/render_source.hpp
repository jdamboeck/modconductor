#pragma once

// What an export renders from. DryRenderSource is a private libopenmpt instance
// without effects; the effects-capable source (issue 9.2) implements the same
// interface and is installed with a RenderSourceFactory (export_job.hpp).
// A source lives on the export worker thread only.

#include <cstddef>
#include <memory>
#include <ostream>
#include <streambuf>
#include <vector>

#include <libopenmpt/libopenmpt.hpp>

namespace modconductor {

struct ExportRequest;

class RenderSource {
 public:
  virtual ~RenderSource() = default;
  // Renders up to `frames` interleaved stereo frames; 0 = end of the song.
  // May throw.
  virtual std::size_t render(int sample_rate, std::size_t frames, float* lr) = 0;
  // Estimated length, for progress and the safety cap.
  virtual double duration_seconds() const = 0;
  virtual bool effects_applied() const { return false; }
};

// Renders the song once (repeat count 0), at unity gain, with libopenmpt's
// default render parameters, which are what the Player uses.
class DryRenderSource final : public RenderSource {
 public:
  // Throws when libopenmpt cannot load the bytes.
  explicit DryRenderSource(const std::vector<std::byte>& bytes);
  std::size_t render(int sample_rate, std::size_t frames, float* lr) override;
  double duration_seconds() const override { return duration_s_; }

 private:
  class NullBuf final : public std::streambuf {
   protected:
    int_type overflow(int_type c) override { return traits_type::not_eof(c); }
  };
  NullBuf null_buf_;
  std::ostream log_{&null_buf_};  // libopenmpt must not write to the terminal
  std::unique_ptr<openmpt::module> module_;
  double duration_s_ = 0.0;
};

std::unique_ptr<RenderSource> make_dry_source(std::shared_ptr<const std::vector<std::byte>> bytes,
                                              const ExportRequest& request);

}  // namespace modconductor
