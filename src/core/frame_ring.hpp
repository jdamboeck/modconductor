#pragma once

// Fixed-capacity containers used between the audio thread and the UI thread.
// Neither container allocates after construction.
//
//   FixedRing<T, N>  circular buffer, not thread-safe (guard it with a mutex).
//                    push() overwrites the oldest entry when full.
//   SpscQueue<T, N>  lock-free single-producer / single-consumer queue.
//                    try_push() fails when full; try_pop() fails when empty.

#include <array>
#include <atomic>
#include <cstddef>

namespace modconductor {

template <typename T, std::size_t N>
class FixedRing {
  static_assert(N > 0, "FixedRing needs a capacity");

 public:
  static constexpr std::size_t capacity() { return N; }
  std::size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }
  bool full() const { return size_ == N; }

  // Appends v. Returns false when the oldest entry had to be dropped.
  bool push(const T& v) {
    bool kept_all = true;
    if (size_ == N) {
      head_ = (head_ + 1) % N;
      --size_;
      kept_all = false;
    }
    buf_[(head_ + size_) % N] = v;
    ++size_;
    return kept_all;
  }

  // Oldest entry first. Precondition: i < size().
  T& operator[](std::size_t i) { return buf_[(head_ + i) % N]; }
  const T& operator[](std::size_t i) const { return buf_[(head_ + i) % N]; }

  T& front() { return buf_[head_]; }
  const T& front() const { return buf_[head_]; }

  void pop_front() {
    if (size_ == 0) return;
    head_ = (head_ + 1) % N;
    --size_;
  }

  void clear() {
    head_ = 0;
    size_ = 0;
  }

 private:
  std::array<T, N> buf_{};
  std::size_t head_ = 0;
  std::size_t size_ = 0;
};

template <typename T, std::size_t N>
class SpscQueue {
  static_assert(N > 1, "SpscQueue needs a capacity of at least 2");

 public:
  // Producer side. Holds at most N - 1 entries.
  bool try_push(const T& v) {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t next = (tail + 1) % N;
    if (next == head_.load(std::memory_order_acquire)) return false;
    buf_[tail] = v;
    tail_.store(next, std::memory_order_release);
    return true;
  }

  // Consumer side.
  bool try_pop(T& out) {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    if (head == tail_.load(std::memory_order_acquire)) return false;
    out = buf_[head];
    head_.store((head + 1) % N, std::memory_order_release);
    return true;
  }

 private:
  std::array<T, N> buf_{};
  std::atomic<std::size_t> head_{0};
  std::atomic<std::size_t> tail_{0};
};

}  // namespace modconductor
