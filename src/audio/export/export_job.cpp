#include "audio/export/export_job.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef __linux__
#include <sys/resource.h>
#endif

namespace modconductor {
namespace fs = std::filesystem;

namespace {

bool exists_at(const fs::path& path) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(path, ec));
}

std::shared_ptr<const std::vector<std::byte>> read_file(const fs::path& path) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) throw std::runtime_error("cannot open " + path.string());
  errno = 0;
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) throw std::runtime_error(detail::errno_message("cannot open " + path.string()));
  auto bytes = std::make_shared<std::vector<std::byte>>();
  std::byte chunk[65536];
  try {
    for (std::size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) > 0;) {
      bytes->insert(bytes->end(), chunk, chunk + n);
    }
  } catch (...) {
    std::fclose(f);
    throw;
  }
  const bool bad = std::ferror(f) != 0;
  std::fclose(f);
  if (bad) throw std::runtime_error("cannot read " + path.string());
  return bytes;
}

std::uint64_t estimated_bytes(ExportFormat format, const WriterParams& p, std::uint64_t frames) {
  switch (format) {
    case ExportFormat::Wav: return 44 + frames * 4;
    case ExportFormat::Flac: return frames * 4 * 6 / 10;  // typical for modules
    case ExportFormat::Mp3:
      return frames * static_cast<std::uint64_t>(p.mp3_bitrate) * 125 /
             static_cast<std::uint64_t>(std::max(1, p.sample_rate));
  }
  return 0;
}

}  // namespace

double ExportStatus::progress() const {
  const auto total = frames_total.load(std::memory_order_relaxed);
  if (total == 0) return 0.0;
  const auto done = frames_done.load(std::memory_order_relaxed);
  return std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0);
}

fs::path next_free_name(const fs::path& path) {
  for (unsigned n = 2;; ++n) {
    fs::path name = path.stem();
    name += "_" + std::to_string(n);
    name += path.extension();
    fs::path candidate = path.parent_path() / name;
    if (!exists_at(candidate)) return candidate;
  }
}

ExportJob::ExportJob(ExportRequest request, std::shared_ptr<ExportStatus> status)
    : request_(std::move(request)), status_(std::move(status)) {}

ExportJob::Result ExportJob::run(const RenderSourceFactory& sources, const WriterFactory& writers) {
  std::unique_ptr<Writer> writer;
  Result result = Result::Failed;
  try {
    result = attempt(sources, writers, writer);
  } catch (const std::exception& e) {  // input, render or allocation failure
    status_->error = e.what();
  } catch (...) {
    status_->error = "unknown error";
  }
  // Every outcome but a finished file leaves no .part behind.
  if (writer && result != Result::Done) {
    const fs::path part = writer->part_path();
    writer->abort();
    if (result == Result::Failed) status_->deleted_file = part;
  }
  return result;
}

ExportJob::Result ExportJob::write_failure(Writer& writer, std::string message) {
  status_->error = std::move(message);
  status_->bytes_written = writer.bytes_written();
  status_->deleted_file = writer.part_path();
  writer.abort();
  return Result::WriteFailed;
}

ExportJob::Result ExportJob::attempt(const RenderSourceFactory& sources, const WriterFactory& writers,
                                     std::unique_ptr<Writer>& writer) {
  ExportStatus& st = *status_;
  st.frames_done = 0;
  st.bytes_written = 0;
  st.error.clear();
  st.deleted_file.clear();
  st.output.clear();
  st.target = request_.output;
  if (cancelled()) return Result::Cancelled;

  writer = writers(request_.format);
  if (!writer) {
    st.error = unavailable_reason(request_.format);
    return Result::Failed;
  }

  if (exists_at(request_.output)) {
    switch (request_.overwrite) {
      case OverwritePolicy::Ask: return Result::NeedsDecision;
      case OverwritePolicy::Skip: return Result::Skipped;
      case OverwritePolicy::KeepBoth: st.target = next_free_name(request_.output); break;
      case OverwritePolicy::Overwrite: break;
    }
  }
  std::error_code ec;
  if (fs::equivalent(request_.input, st.target, ec)) {
    st.error = "the output file is the input file";
    return Result::Failed;
  }
  st.state.store(ExportState::Running, std::memory_order_release);

  const auto bytes = request_.bytes ? request_.bytes : read_file(request_.input);
  const std::unique_ptr<RenderSource> source = sources(bytes, request_);
  if (!source) {
    st.error = "cannot render this song";
    return Result::Failed;
  }
  st.effects_applied = source->effects_applied();

  const int rate = request_.params.sample_rate;
  const double seconds = source->duration_seconds();
  const std::uint64_t estimate =
      std::isfinite(seconds) && seconds > 0.0 ? static_cast<std::uint64_t>(seconds * rate) : 0;
  const std::uint64_t cap = 2 * estimate + 10 * static_cast<std::uint64_t>(std::max(0, rate));
  st.frames_total = estimate;
  st.bytes_total = estimated_bytes(request_.format, request_.params, estimate);

  std::string err;
  if (!writer->open(st.target, request_.params, err)) return write_failure(*writer, err);

  std::vector<float> block(kExportBlockFrames * 2);
  std::uint64_t done = 0;
  for (;;) {
    if (cancelled()) return Result::Cancelled;
    const std::size_t n = source->render(rate, kExportBlockFrames, block.data());
    if (n == 0) break;
    done += n;
    if (done > cap) {
      st.error = "the song did not end (stopped at twice its estimated length)";
      return Result::Failed;
    }
    if (!writer->write(block.data(), n, err)) return write_failure(*writer, err);
    st.frames_done = done;
    st.bytes_written = writer->bytes_written();
  }
  if (cancelled()) return Result::Cancelled;

  // The target may have appeared while rendering; only Overwrite replaces it.
  // Ask discards the part file and renders again once answered.
  fs::path target = st.target;
  if (request_.overwrite != OverwritePolicy::Overwrite && exists_at(target)) {
    if (request_.overwrite == OverwritePolicy::Ask) return Result::NeedsDecision;
    if (request_.overwrite == OverwritePolicy::Skip) return Result::Skipped;
    target = next_free_name(request_.output);
    writer->set_target(target);
  }
  if (!writer->finish(err)) return write_failure(*writer, err);
  st.bytes_written = writer->bytes_written();
  st.output = std::move(target);
  return Result::Done;
}

ExportQueue::ExportQueue(RenderSourceFactory sources, WriterFactory writers)
    : sources_(std::move(sources)),
      writers_(std::move(writers)),
      worker_([this](std::stop_token stop) { work(stop); }) {}

ExportQueue::~ExportQueue() {
  cancel_all();
  worker_.request_stop();
  worker_.join();
}

std::shared_ptr<ExportStatus> ExportQueue::enqueue(ExportRequest request) {
  auto status = std::make_shared<ExportStatus>();
  {
    const std::lock_guard lock(mutex_);
    if (!current_ && pending_.empty()) {
      job_index_ = 0;
      queue_length_ = 0;
      state_.store(QueueState::Running, std::memory_order_release);
    }
    auto job = std::make_unique<ExportJob>(std::move(request), status);
    job->set_position(++queue_length_);
    pending_.push_back(std::move(job));
  }
  cv_.notify_all();
  return status;
}

void ExportQueue::cancel(const std::shared_ptr<ExportStatus>& status) {
  if (!status) return;
  {
    const std::lock_guard lock(mutex_);
    const auto it = std::find_if(pending_.begin(), pending_.end(),
                                 [&](const auto& job) { return job->status() == status; });
    if (it != pending_.end()) {
      status->cancel_requested = true;
      status->state.store(ExportState::Cancelled, std::memory_order_release);
      pending_.erase(it);
      if (!current_ && pending_.empty()) state_.store(QueueState::Idle, std::memory_order_release);
    } else if (current_ && current_->status() == status) {
      status->cancel_requested = true;
    }
  }
  cv_.notify_all();
}

void ExportQueue::cancel_all() {
  {
    const std::lock_guard lock(mutex_);
    for (const auto& job : pending_) {
      job->status()->cancel_requested = true;
      job->status()->state.store(ExportState::Cancelled, std::memory_order_release);
    }
    pending_.clear();
    if (current_) {
      current_->status()->cancel_requested = true;
    } else {
      state_.store(QueueState::Idle, std::memory_order_release);
    }
  }
  cv_.notify_all();
}

void ExportQueue::answer(QueueState expected, Answer a) {
  if (!current_ || state() != expected || answer_ != Answer::None) return;
  answer_ = a;
  current_->status()->state.store(a == Answer::Skip ? ExportState::Failed : ExportState::Queued,
                                  std::memory_order_release);
  state_.store(QueueState::Running, std::memory_order_release);
}

void ExportQueue::resolve(OverwritePolicy choice, bool apply_to_rest) {
  if (choice == OverwritePolicy::Ask) return;
  {
    const std::lock_guard lock(mutex_);
    if (!current_ || state() != QueueState::NeedsDecision || answer_ != Answer::None) return;
    current_->request().overwrite = choice;
    if (apply_to_rest) {
      for (const auto& job : pending_) job->request().overwrite = choice;
    }
    answer(QueueState::NeedsDecision, Answer::Again);
  }
  cv_.notify_all();
}

void ExportQueue::retry() {
  {
    const std::lock_guard lock(mutex_);
    answer(QueueState::Paused, Answer::Again);
  }
  cv_.notify_all();
}

void ExportQueue::skip() {
  {
    const std::lock_guard lock(mutex_);
    answer(QueueState::Paused, Answer::Skip);
  }
  cv_.notify_all();
}

void ExportQueue::work(std::stop_token stop) {
#ifdef __linux__
  // On Linux this lowers only the calling thread. Failure is harmless.
  (void)setpriority(PRIO_PROCESS, 0, 10);
#endif
  std::unique_lock lock(mutex_);
  while (cv_.wait(lock, stop, [this] { return !pending_.empty(); })) {
    current_ = std::move(pending_.front());
    pending_.pop_front();
    job_index_ = current_->position();
    state_.store(QueueState::Running, std::memory_order_release);
    ExportJob& job = *current_;  // only this thread resets current_
    lock.unlock();
    execute(job, stop);
    lock.lock();
    current_.reset();
    if (pending_.empty()) state_.store(QueueState::Idle, std::memory_order_release);
  }
}

void ExportQueue::execute(ExportJob& job, std::stop_token stop) {
  ExportStatus& st = *job.status();
  const auto publish = [&st](ExportState s) { st.state.store(s, std::memory_order_release); };
  for (;;) {
    const ExportJob::Result result = job.run(sources_, writers_);
    switch (result) {
      case ExportJob::Result::Done: publish(ExportState::Done); return;
      case ExportJob::Result::Skipped: publish(ExportState::Skipped); return;
      case ExportJob::Result::Cancelled: publish(ExportState::Cancelled); return;
      case ExportJob::Result::Failed: publish(ExportState::Failed); return;
      case ExportJob::Result::WriteFailed:
      case ExportJob::Result::NeedsDecision: break;
    }

    const bool paused = result == ExportJob::Result::WriteFailed;
    std::unique_lock lock(mutex_);
    if (st.cancel_requested) {
      publish(ExportState::Cancelled);
      return;
    }
    answer_ = Answer::None;
    publish(paused ? ExportState::Paused : ExportState::NeedsDecision);
    state_.store(paused ? QueueState::Paused : QueueState::NeedsDecision, std::memory_order_release);
    cv_.wait(lock, stop, [&] { return answer_ != Answer::None || st.cancel_requested.load(); });
    const Answer a = std::exchange(answer_, Answer::None);
    state_.store(QueueState::Running, std::memory_order_release);
    if (a == Answer::Skip) return;  // skip() already published Failed
    if (st.cancel_requested || a == Answer::None) {
      publish(ExportState::Cancelled);
      return;
    }
  }
}

}  // namespace modconductor
