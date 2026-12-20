#pragma once

#include <atomic>
#include <cstdint>

namespace SITD::Domain
{
  struct AnchorPose
  {
    float         x{0.0f};
    float         y{0.0f};
    float         z{0.0f};
    float         angleZ{0.0f};
    std::uint32_t cellFormId{0};
    std::uint32_t worldspaceFormId{0};
  };

  struct DetectionStateView
  {
    bool          stealthActive{false};
    std::uint64_t sessionId{0};
    AnchorPose    anchor{};
  };

  // Single-writer (game main thread), multi-reader (AI worker threads) lock-free snapshot.
  // Uses a seqlock for consistent multi-field reads plus a dedicated fast-path atomic flag.
  class DetectionSnapshot
  {
  public:
    void Publish(const DetectionStateView& next) noexcept
    {
      const auto seq = sequence_.load(std::memory_order_relaxed);
      sequence_.store(seq + 1, std::memory_order_release);  // odd = write in progress
      std::atomic_thread_fence(std::memory_order_release);

      data_ = next;

      std::atomic_thread_fence(std::memory_order_release);
      sequence_.store(seq + 2, std::memory_order_release);  // even = stable

      stealthActive_.store(next.stealthActive, std::memory_order_release);
    }

    void Clear() noexcept
    {
      Publish(DetectionStateView{});
    }

    [[nodiscard]] bool IsStealthActiveFast() const noexcept
    {
      return stealthActive_.load(std::memory_order_acquire);
    }

    [[nodiscard]] DetectionStateView Read() const noexcept
    {
      DetectionStateView copy{};
      for (;;) {
        const auto seq1 = sequence_.load(std::memory_order_acquire);
        if ((seq1 & 1u) != 0u) {
          continue;  // writer active; spin briefly
        }
        copy = data_;
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto seq2 = sequence_.load(std::memory_order_acquire);
        if (seq1 == seq2) {
          return copy;
        }
      }
    }

  private:
    std::atomic<std::uint64_t> sequence_{0};
    std::atomic<bool>          stealthActive_{false};
    DetectionStateView         data_{};
  };
}  // namespace SITD::Domain
