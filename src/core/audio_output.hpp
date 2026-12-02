#pragma once

// Where the Player's audio thread sends its buffers.
//
//   open_portaudio_output()  the real device (one PortAudio stream per process)
//   NullAudioOutput          discards audio, paced in real time (no device)
//   ManualAudioOutput        tests step it buffer by buffer
//
// write() is called only from the Player's audio thread. It may block the way a
// sound device does (Pa_WriteStream blocks until the device has room). Every
// other method is safe to call from any thread.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace modconductor {

class AudioOutput {
 public:
  virtual ~AudioOutput() = default;

  virtual int sample_rate() const = 0;
  virtual int buffer_frames() const = 0;
  // Time from write() returning until its last sample is heard, in seconds.
  virtual double latency_s() const = 0;

  // Writes `frames` stereo float frames (interleaved L R). Blocks like a
  // device. Returns false on a fatal error (the caller then backs off).
  virtual bool write(const float* interleaved, int frames) = 0;

  // Makes a blocked or future write() return promptly (used on shutdown).
  virtual void interrupt() {}

  // Set once a fatal device error occurred; cleared only by a successful recover().
  virtual bool error() const { return false; }
  virtual std::string error_message() const { return {}; }

  // Tries to bring a failed output back (the PortAudio backend closes and
  // reopens its stream). On success error() is false again and write() works.
  // Called only from the audio thread, and only while error() is true or a
  // write() returned false. May block. Default: no recovery.
  virtual bool recover() { return false; }
};

inline constexpr int kDefaultSampleRate = 48000;
inline constexpr int kDefaultBufferFrames = 1024;

// Initialises PortAudio (stderr silenced, ALSA is noisy) and opens the default
// output: 0 in, 2 out, paFloat32. Throws std::runtime_error on failure.
// Pa_Initialize runs once per live output; the app creates exactly one.
std::unique_ptr<AudioOutput> open_portaudio_output(int sample_rate = kDefaultSampleRate,
                                                   int buffer_frames = kDefaultBufferFrames);

// Discards audio; write() sleeps until the buffer's real-time deadline.
class NullAudioOutput final : public AudioOutput {
 public:
  explicit NullAudioOutput(int sample_rate = kDefaultSampleRate, int buffer_frames = kDefaultBufferFrames);
  int sample_rate() const override { return sample_rate_; }
  int buffer_frames() const override { return buffer_frames_; }
  double latency_s() const override { return 0.0; }
  bool write(const float* interleaved, int frames) override;
  void interrupt() override { interrupted_.store(true); }

 private:
  int sample_rate_;
  int buffer_frames_;
  std::atomic<bool> interrupted_{false};
  std::chrono::steady_clock::time_point deadline_{};
};

// Test output. write() blocks until the test permits it with step(); the last
// written buffer is kept for inspection. Stands in for a blocking device.
class ManualAudioOutput final : public AudioOutput {
 public:
  explicit ManualAudioOutput(double latency_s = 0.1, int sample_rate = kDefaultSampleRate,
                             int buffer_frames = kDefaultBufferFrames);

  int sample_rate() const override { return sample_rate_; }
  int buffer_frames() const override { return buffer_frames_; }
  double latency_s() const override { return latency_s_; }
  bool write(const float* interleaved, int frames) override;
  void interrupt() override;
  bool error() const override;
  std::string error_message() const override;
  bool recover() override;

  // Test side: while failing, every write() (once permitted by step()) returns
  // false and sets error(). recover() succeeds only while recovery is allowed,
  // and then ends the failure.
  void set_fail_writes(bool on);
  void set_recover_ok(bool on);
  std::uint64_t recover_calls() const;

  // Test side: lets n more writes complete, then waits until the writer has
  // finished processing them and is blocked in its next write() (or was
  // interrupted). After step() returns, everything the Player does after a
  // write (frame and row pushes) has happened.
  void step(int n = 1);

  std::vector<float> last_buffer() const;     // interleaved, buffer_frames * 2
  std::uint64_t buffers_written() const;
  std::thread::id writer_thread() const;      // id of the thread calling write()

 private:
  const double latency_s_;
  const int sample_rate_;
  const int buffer_frames_;

  mutable std::mutex m_;
  std::condition_variable cv_;
  std::uint64_t allowed_ = 0;   // writes permitted so far
  std::uint64_t written_ = 0;   // writes completed so far
  std::uint64_t entered_ = 0;   // write() calls started so far
  bool interrupted_ = false;
  bool fail_writes_ = false;
  bool recover_ok_ = false;
  bool error_ = false;
  std::uint64_t recover_calls_ = 0;
  std::vector<float> last_;     // preallocated
  std::thread::id writer_{};
};

}  // namespace modconductor
