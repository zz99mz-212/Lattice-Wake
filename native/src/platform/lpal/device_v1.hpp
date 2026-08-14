#pragma once

#include <cstdint>

namespace latticewake::platform::lpal {

enum class DeviceStateV1 : std::uint8_t {
  CpuSafe = 0,
  Ready,
  Lost,
};

enum class DeviceTransitionErrorV1 : std::uint8_t {
  None = 0,
  MissingGeneration,
  StaleGeneration,
  DeviceUnavailable,
};

struct RuntimeCountersV1 final {
  std::uint64_t loader_attempts{};
  std::uint64_t instances_created{};
  std::uint64_t devices_created{};
  std::uint64_t live_allocations{};
};

struct FallbackReceiptV1 final {
  std::uint64_t failed_generation{};
  std::uint64_t next_cpu_generation{};
  bool cpu_safe_next_frame{};
  bool canonical_state_unchanged{true};
  bool generation_exhausted{};
};

class DeviceGenerationV1 final {
 public:
  explicit DeviceGenerationV1(std::uint64_t generation = 1,
                              DeviceStateV1 state = DeviceStateV1::CpuSafe)
      noexcept;

  [[nodiscard]] std::uint64_t generation() const noexcept;
  [[nodiscard]] DeviceStateV1 state() const noexcept;
  [[nodiscard]] bool may_submit(std::uint64_t generation) const noexcept;
  [[nodiscard]] bool may_publish(std::uint64_t generation) const noexcept;
  [[nodiscard]] DeviceTransitionErrorV1 mark_ready(
      std::uint64_t generation) noexcept;
  [[nodiscard]] FallbackReceiptV1 mark_lost(
      std::uint64_t generation) noexcept;
  [[nodiscard]] DeviceTransitionErrorV1 recover(
      std::uint64_t next_generation) noexcept;

 private:
  std::uint64_t generation_{};
  DeviceStateV1 state_{DeviceStateV1::CpuSafe};
};

}  // namespace latticewake::platform::lpal
