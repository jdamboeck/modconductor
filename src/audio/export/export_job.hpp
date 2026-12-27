#pragma once

// Background export. An ExportJob renders one request on the calling (worker)
// thread; ExportQueue owns one worker that runs jobs strictly one after
// another. Neither touches the Player, its module, its locks or PortAudio: each
// job loads its own libopenmpt instance from the file bytes, so playback
// continues and no lock is shared with the audio thread.
//
// The effects seam: the queue builds every RenderSource through a
// RenderSourceFactory, called on the worker thread once per attempt. The default
// is make_dry_source. An effects-capable factory builds its own AudioGraph from
// the same bytes plus an offline chain from a chain-spec snapshot taken at
// enqueue time, calls Effect::prepare(sample_rate, kExportBlockFrames) and
// process() directly, and returns true from effects_applied(). Until one is
// installed, apply_effects = true renders dry with effects_applied = false.
//
// Threading: all ExportQueue methods are called from one controlling thread
// (the UI or the CLI), which reads ExportStatus without locks.

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "audio/export/render_source.hpp"
#include "audio/export/writer.hpp"

namespace modconductor {

// What to do when the target file exists. Ask stops in NeedsDecision (also when
// the file appears during the render; the job is then rendered again); KeepBoth writes name_2.ext (then _3, ...).
enum class OverwritePolicy { Ask, KeepBoth, Overwrite, Skip };

struct ExportRequest {
  std::filesystem::path input;
  std::shared_ptr<const std::vector<std::byte>> bytes;  // optional; else `input` is read
  std::filesystem::path output;
  ExportFormat format = ExportFormat::Wav;
  WriterParams params;
  bool apply_effects = false;
  OverwritePolicy overwrite = OverwritePolicy::Ask;
};

enum class ExportState {
  Queued,
  Running,
  NeedsDecision,  // the target exists: ExportQueue::resolve()
  Paused,         // writing failed: retry(), skip() or cancel_all()
  Done,
  Skipped,  // the target exists and the policy was Skip
  Cancelled,
  Failed
};

inline bool is_terminal(ExportState s) {
  return s == ExportState::Done || s == ExportState::Skipped || s == ExportState::Cancelled ||
         s == ExportState::Failed;
}

// Shared between the worker and the controlling thread. Load `state` (acquire)
// first. The plain fields are published by that store:
//   target        any state after Queued (empty if the job never started)
//   output        Done
//   error         Paused, Failed (kept when a paused job is cancelled)
//   deleted_file  Paused, Failed: the partial file that was removed, if any
// They do not change again until the controlling thread itself calls resolve()
// or retry(), which put the job back to Queued before returning.
struct ExportStatus {
  std::atomic<ExportState> state{ExportState::Queued};
  std::atomic<std::uint64_t> frames_done{0}, frames_total{0};
  std::atomic<std::uint64_t> bytes_written{0}, bytes_total{0};  // total is an estimate
  std::atomic<bool> cancel_requested{false};
  std::atomic<bool> effects_applied{false};
  std::filesystem::path target, output, deleted_file;
  std::string error;

  double progress() const;  // 0..1
};

using RenderSourceFactory = std::function<std::unique_ptr<RenderSource>(
    std::shared_ptr<const std::vector<std::byte>>, const ExportRequest&)>;
using WriterFactory = std::function<std::unique_ptr<Writer>(ExportFormat)>;

// stem_2.ext, stem_3.ext, ...: the first that does not exist.
std::filesystem::path next_free_name(const std::filesystem::path& path);

class ExportJob {
 public:
  enum class Result { Done, Skipped, Cancelled, Failed, WriteFailed, NeedsDecision };

  ExportJob(ExportRequest request, std::shared_ptr<ExportStatus> status);

  // One attempt on the calling thread. Fills the status fields but not `state`
  // beyond Running: the caller publishes the outcome.
  Result run(const RenderSourceFactory& sources, const WriterFactory& writers);

  ExportRequest& request() { return request_; }
  const std::shared_ptr<ExportStatus>& status() const { return status_; }
  // 1-based place in the queue, fixed when the queue accepts the job.
  std::uint32_t position() const { return position_; }
  void set_position(std::uint32_t position) { position_ = position; }

 private:
  Result attempt(const RenderSourceFactory& sources, const WriterFactory& writers,
                 std::unique_ptr<Writer>& writer);
  Result write_failure(Writer& writer, std::string message);
  bool cancelled() const { return status_->cancel_requested.load(std::memory_order_relaxed); }

  ExportRequest request_;
  std::shared_ptr<ExportStatus> status_;
  std::uint32_t position_ = 0;
};

enum class QueueState { Idle, Running, NeedsDecision, Paused };

class ExportQueue {
 public:
  explicit ExportQueue(RenderSourceFactory sources = make_dry_source, WriterFactory writers = make_writer);
  ~ExportQueue();  // cancels everything and joins
  ExportQueue(const ExportQueue&) = delete;
  ExportQueue& operator=(const ExportQueue&) = delete;

  std::shared_ptr<ExportStatus> enqueue(ExportRequest request);
  // Cancels this job only; the queue goes on with the next.
  void cancel(const std::shared_ptr<ExportStatus>& status);
  // Cancels the running, waiting and queued jobs.
  void cancel_all();

  // Answers NeedsDecision with KeepBoth, Overwrite or Skip (Ask is ignored).
  // apply_to_rest gives the queued jobs the same policy.
  void resolve(OverwritePolicy choice, bool apply_to_rest = false);
  // Answer Paused: run the failed job again, or count it as Failed and go on.
  void retry();
  void skip();

  QueueState state() const { return state_.load(std::memory_order_acquire); }
  // 1-based position of the current job and the number of jobs, both counted
  // since the queue was last idle. A cancelled job keeps its place in both.
  std::uint32_t job_index() const { return job_index_.load(std::memory_order_relaxed); }
  std::uint32_t queue_length() const { return queue_length_.load(std::memory_order_relaxed); }

 private:
  enum class Answer { None, Again, Skip };

  void work(std::stop_token stop);
  void execute(ExportJob& job, std::stop_token stop);
  void answer(QueueState expected, Answer a);  // mutex_ held

  RenderSourceFactory sources_;
  WriterFactory writers_;
  std::mutex mutex_;
  std::condition_variable_any cv_;
  std::deque<std::unique_ptr<ExportJob>> pending_;
  std::unique_ptr<ExportJob> current_;
  Answer answer_ = Answer::None;
  std::atomic<QueueState> state_{QueueState::Idle};
  std::atomic<std::uint32_t> job_index_{0}, queue_length_{0};
  std::jthread worker_;  // last: starts after everything it uses
};

}  // namespace modconductor
