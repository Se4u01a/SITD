#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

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

  struct MistSphereSnapshot
  {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float radius{0.0f};
    bool  isStrong{false};
  };

  struct DetectionStateView
  {
    bool                              stealthActive{false};
    std::uint64_t                     sessionId{0};
    AnchorPose                        anchor{};
    std::uint32_t                     mistCount{0u};
    float                             mistCloseVisionRadius{155.0f};
    std::array<MistSphereSnapshot, 4> mistClouds{};
  };

  static_assert(std::is_trivially_copyable_v<DetectionStateView>);

  // Single-writer (game main thread), multi-reader (AI worker threads) lock-free snapshot.
  // Uses a UB-free word-wise atomic seqlock plus dedicated fast-path atomic flags.
  class DetectionSnapshot
  {
  public:
    void Publish(const DetectionStateView& next) noexcept
    {
      std::array<std::uint64_t, kWordCount> buf{};
      std::memcpy(buf.data(), &next, sizeof(DetectionStateView));

      const auto seq = sequence_.load(std::memory_order_relaxed);
      sequence_.store(seq + 1u, std::memory_order_relaxed);  // odd = write in progress
      std::atomic_thread_fence(std::memory_order_release);

      for (std::size_t i = 0; i < kWordCount; ++i) {
        words_[i].store(buf[i], std::memory_order_relaxed);
      }

      sequence_.store(seq + 2u, std::memory_order_release);  // even = stable

      stealthActive_.store(next.stealthActive, std::memory_order_release);
      mistActive_.store(next.mistCount > 0u, std::memory_order_release);
    }

    void Clear() noexcept
    {
      Publish(DetectionStateView{});
    }

    [[nodiscard]] bool IsStealthActiveFast() const noexcept
    {
      return stealthActive_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool IsMistActiveFast() const noexcept
    {
      return mistActive_.load(std::memory_order_acquire);
    }

    [[nodiscard]] DetectionStateView Read() const noexcept
    {
      std::array<std::uint64_t, kWordCount> buf{};
      for (;;) {
        const auto seq1 = sequence_.load(std::memory_order_acquire);
        if ((seq1 & 1u) != 0u) {
          continue;  // writer active; spin briefly
        }
        for (std::size_t i = 0; i < kWordCount; ++i) {
          buf[i] = words_[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto seq2 = sequence_.load(std::memory_order_relaxed);
        if (seq1 == seq2) {
          DetectionStateView copy{};
          std::memcpy(&copy, buf.data(), sizeof(DetectionStateView));
          return copy;
        }
      }
    }

  private:
    static constexpr std::size_t kWordCount =
      (sizeof(DetectionStateView) + sizeof(std::uint64_t) - 1u) / sizeof(std::uint64_t);

    std::atomic<std::uint64_t>                       sequence_{0};
    std::atomic<bool>                                stealthActive_{false};
    std::atomic<bool>                                mistActive_{false};
    std::array<std::atomic<std::uint64_t>, kWordCount> words_{};
  };
}  // namespace SITD::Domain
