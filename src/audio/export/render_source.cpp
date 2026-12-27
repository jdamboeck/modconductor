#include "audio/export/render_source.hpp"

#include <stdexcept>

namespace modconductor {

DryRenderSource::DryRenderSource(const std::vector<std::byte>& bytes) {
  if (bytes.empty()) throw std::runtime_error("empty file");
  try {
    module_ = std::make_unique<openmpt::module>(static_cast<const void*>(bytes.data()), bytes.size(), log_);
  } catch (const std::exception&) {
    throw std::runtime_error("unsupported module");
  }
  module_->set_repeat_count(0);
  duration_s_ = module_->get_duration_seconds();
}

std::size_t DryRenderSource::render(int sample_rate, std::size_t frames, float* lr) {
  return module_->read_interleaved_stereo(sample_rate, frames, lr);
}

std::unique_ptr<RenderSource> make_dry_source(std::shared_ptr<const std::vector<std::byte>> bytes,
                                              const ExportRequest&) {
  return std::make_unique<DryRenderSource>(*bytes);
}

}  // namespace modconductor
