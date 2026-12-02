#include "core/audio_output.hpp"

#include <fcntl.h>
#include <portaudio.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace modconductor {
namespace {

// Silences stderr while PortAudio probes the host APIs (ALSA prints noise).
class SuppressStderr {
 public:
  SuppressStderr() {
    std::fflush(stderr);
    saved_ = ::dup(STDERR_FILENO);
    const int devnull = ::open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      ::dup2(devnull, STDERR_FILENO);
      ::close(devnull);
    }
  }
  ~SuppressStderr() {
    std::fflush(stderr);
    if (saved_ >= 0) {
      ::dup2(saved_, STDERR_FILENO);
      ::close(saved_);
    }
  }
  SuppressStderr(const SuppressStderr&) = delete;
  SuppressStderr& operator=(const SuppressStderr&) = delete;

 private:
  int saved_ = -1;
};

class PortAudioOutput final : public AudioOutput {
 public:
  PortAudioOutput(int sample_rate, int buffer_frames) : sample_rate_(sample_rate), buffer_frames_(buffer_frames) {
    PaError err = paNoError;
    {
      SuppressStderr quiet;
      err = Pa_Initialize();
    }
    if (err != paNoError) {
      throw std::runtime_error(std::string("cannot initialise PortAudio: ") + Pa_GetErrorText(err));
    }
    {
      SuppressStderr quiet;
      err = Pa_OpenDefaultStream(&stream_, 0, 2, paFloat32, sample_rate_,
                                 static_cast<unsigned long>(buffer_frames_), nullptr, nullptr);
      if (err == paNoError) err = Pa_StartStream(stream_);
    }
    if (err != paNoError) {
      if (stream_ != nullptr) Pa_CloseStream(stream_);
      Pa_Terminate();
      throw std::runtime_error(std::string("cannot open the audio device: ") + Pa_GetErrorText(err));
    }
    if (const PaStreamInfo* info = Pa_GetStreamInfo(stream_)) latency_s_ = info->outputLatency;
  }

  ~PortAudioOutput() override {
    if (stream_ != nullptr) {
      Pa_StopStream(stream_);
      Pa_CloseStream(stream_);
    }
    Pa_Terminate();
  }

  PortAudioOutput(const PortAudioOutput&) = delete;
  PortAudioOutput& operator=(const PortAudioOutput&) = delete;

  int sample_rate() const override { return sample_rate_; }
  int buffer_frames() const override { return buffer_frames_; }
  double latency_s() const override { return latency_s_; }

  bool write(const float* interleaved, int frames) override {
    const PaError err = Pa_WriteStream(stream_, interleaved, static_cast<unsigned long>(frames));
    if (err == paNoError || err == paOutputUnderflowed) return true;  // underflow is a glitch, not fatal
    int expected = paNoError;
    error_code_.compare_exchange_strong(expected, err);  // keep the first error only
    return false;
  }

  bool recover() override {
    // Close and reopen the stream (a device that went away, a suspended sink).
    if (stream_ != nullptr) {
      Pa_AbortStream(stream_);
      Pa_CloseStream(stream_);
      stream_ = nullptr;
    }
    PaError err = paNoError;
    {
      SuppressStderr quiet;
      // The device list is cached by PortAudio; refresh it so a new default shows up.
      Pa_Terminate();
      err = Pa_Initialize();
      if (err == paNoError) {
        err = Pa_OpenDefaultStream(&stream_, 0, 2, paFloat32, sample_rate_,
                                   static_cast<unsigned long>(buffer_frames_), nullptr, nullptr);
      }
      if (err == paNoError) err = Pa_StartStream(stream_);
    }
    if (err != paNoError) {
      if (stream_ != nullptr) {
        Pa_CloseStream(stream_);
        stream_ = nullptr;
      }
      return false;
    }
    if (const PaStreamInfo* info = Pa_GetStreamInfo(stream_)) latency_s_ = info->outputLatency;
    error_code_.store(paNoError);
    return true;
  }

  bool error() const override { return error_code_.load() != paNoError; }
  std::string error_message() const override {
    const int code = error_code_.load();
    return code == paNoError ? std::string() : std::string(Pa_GetErrorText(code));
  }

 private:
  int sample_rate_;
  int buffer_frames_;
  double latency_s_ = 0.0;
  PaStream* stream_ = nullptr;
  std::atomic<int> error_code_{paNoError};
};

}  // namespace

std::unique_ptr<AudioOutput> open_portaudio_output(int sample_rate, int buffer_frames) {
  return std::make_unique<PortAudioOutput>(sample_rate, buffer_frames);
}

// --- NullAudioOutput -------------------------------------------------------

NullAudioOutput::NullAudioOutput(int sample_rate, int buffer_frames)
    : sample_rate_(sample_rate), buffer_frames_(buffer_frames) {}

bool NullAudioOutput::write(const float* /*interleaved*/, int frames) {
  if (interrupted_.load()) return true;
  using clock = std::chrono::steady_clock;
  const auto now = clock::now();
  if (deadline_ < now - std::chrono::milliseconds(100)) deadline_ = now;  // first write or long stall
  deadline_ += std::chrono::duration_cast<clock::duration>(
      std::chrono::duration<double>(static_cast<double>(frames) / sample_rate_));
  std::this_thread::sleep_until(deadline_);
  return true;
}

// --- ManualAudioOutput -----------------------------------------------------

ManualAudioOutput::ManualAudioOutput(double latency_s, int sample_rate, int buffer_frames)
    : latency_s_(latency_s),
      sample_rate_(sample_rate),
      buffer_frames_(buffer_frames),
      last_(static_cast<std::size_t>(buffer_frames) * 2, 0.0f) {}

bool ManualAudioOutput::write(const float* interleaved, int frames) {
  std::unique_lock<std::mutex> lk(m_);
  writer_ = std::this_thread::get_id();
  ++entered_;
  cv_.notify_all();
  cv_.wait(lk, [&] { return interrupted_ || allowed_ > written_; });
  if (allowed_ <= written_) return true;  // interrupted: discard
  if (fail_writes_) {
    error_ = true;
    ++written_;
    cv_.notify_all();
    return false;
  }
  const std::size_t n = std::min(last_.size(), static_cast<std::size_t>(std::max(frames, 0)) * 2);
  std::copy(interleaved, interleaved + n, last_.begin());
  ++written_;
  cv_.notify_all();
  return true;
}

void ManualAudioOutput::interrupt() {
  std::lock_guard<std::mutex> lk(m_);
  interrupted_ = true;
  cv_.notify_all();
}

bool ManualAudioOutput::error() const {
  std::lock_guard<std::mutex> lk(m_);
  return error_;
}

std::string ManualAudioOutput::error_message() const {
  std::lock_guard<std::mutex> lk(m_);
  return error_ ? std::string("test device failure") : std::string();
}

bool ManualAudioOutput::recover() {
  std::lock_guard<std::mutex> lk(m_);
  ++recover_calls_;
  if (!recover_ok_) return false;
  fail_writes_ = false;
  error_ = false;
  return true;
}

void ManualAudioOutput::set_fail_writes(bool on) {
  std::lock_guard<std::mutex> lk(m_);
  fail_writes_ = on;
}

void ManualAudioOutput::set_recover_ok(bool on) {
  std::lock_guard<std::mutex> lk(m_);
  recover_ok_ = on;
}

std::uint64_t ManualAudioOutput::recover_calls() const {
  std::lock_guard<std::mutex> lk(m_);
  return recover_calls_;
}

void ManualAudioOutput::step(int n) {
  std::unique_lock<std::mutex> lk(m_);
  const std::uint64_t target = written_ + static_cast<std::uint64_t>(std::max(n, 0));
  allowed_ = std::max(allowed_, target);
  cv_.notify_all();
  cv_.wait(lk, [&] { return interrupted_ || (written_ >= target && entered_ > written_); });
}

std::vector<float> ManualAudioOutput::last_buffer() const {
  std::lock_guard<std::mutex> lk(m_);
  return last_;
}

std::uint64_t ManualAudioOutput::buffers_written() const {
  std::lock_guard<std::mutex> lk(m_);
  return written_;
}

std::thread::id ManualAudioOutput::writer_thread() const {
  std::lock_guard<std::mutex> lk(m_);
  return writer_;
}

}  // namespace modconductor
