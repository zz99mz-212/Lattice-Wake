#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::platform::lpal {

inline constexpr std::size_t kPersistentFrameContextCountV1 = 3;

enum class SyncErrorV1 : std::uint8_t {
  None = 0,
  InvalidGeneration,
  Backpressure,
  StaleToken,
  StaleFrame,
  Cancelled,
  DeviceLost,
};

enum class FrameContextStateV1 : std::uint8_t {
  Available = 0,
  Submitted,
  Completed,
  Published,
  Cancelled,
};

struct SubmissionTokenV1 final {
  std::uint8_t slot{};
  std::uint64_t slot_generation{};
  std::uint64_t device_generation{};
  std::uint64_t frame_id{};
};

struct SubmissionResultV1 final {
  SyncErrorV1 error{SyncErrorV1::None};
  SubmissionTokenV1 token{};
  [[nodiscard]] bool ok() const noexcept { return error == SyncErrorV1::None; }
};

class FrameContextRingV1 final {
 public:
  [[nodiscard]] SubmissionResultV1 acquire(std::uint64_t device_generation,
                                           std::uint64_t frame_id) noexcept;
  [[nodiscard]] SyncErrorV1 complete(const SubmissionTokenV1& token) noexcept;
  // Publication and cancellation are mutually exclusive state transitions.
  // A successful publish is the only state visible to may_publish().
  [[nodiscard]] SyncErrorV1 publish(const SubmissionTokenV1& token,
                                    std::uint64_t device_generation) noexcept;
  [[nodiscard]] SyncErrorV1 cancel(const SubmissionTokenV1& token) noexcept;
  [[nodiscard]] SyncErrorV1 release(const SubmissionTokenV1& token) noexcept;
  [[nodiscard]] SyncErrorV1 invalidate_device(
      std::uint64_t device_generation) noexcept;
  [[nodiscard]] bool may_publish(const SubmissionTokenV1& token,
                                 std::uint64_t device_generation) const noexcept;
  [[nodiscard]] std::size_t occupied() const noexcept;

 private:
  struct Slot final {
    std::uint64_t generation{};
    std::uint64_t device_generation{};
    std::uint64_t frame_id{};
    FrameContextStateV1 state{FrameContextStateV1::Available};
  };
  std::array<Slot, kPersistentFrameContextCountV1> slots_{};
  std::size_t cursor_{};
  std::uint64_t current_device_generation_{};
  std::uint64_t last_frame_id_{};
  std::uint64_t lost_device_generation_{};
};

}  // namespace latticewake::platform::lpal
