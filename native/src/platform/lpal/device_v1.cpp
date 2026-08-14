#include "platform/lpal/device_v1.hpp"

#include <limits>

namespace latticewake::platform::lpal {

DeviceGenerationV1::DeviceGenerationV1(std::uint64_t generation,
                                       DeviceStateV1 state) noexcept
    : generation_(generation), state_(generation == 0 ? DeviceStateV1::Lost
                                                      : state) {}

std::uint64_t DeviceGenerationV1::generation() const noexcept {
  return generation_;
}

DeviceStateV1 DeviceGenerationV1::state() const noexcept { return state_; }

bool DeviceGenerationV1::may_submit(std::uint64_t generation) const noexcept {
  return state_ == DeviceStateV1::Ready && generation != 0 &&
         generation == generation_;
}

bool DeviceGenerationV1::may_publish(std::uint64_t generation) const noexcept {
  return may_submit(generation);
}

DeviceTransitionErrorV1 DeviceGenerationV1::mark_ready(
    std::uint64_t generation) noexcept {
  if (generation == 0) return DeviceTransitionErrorV1::MissingGeneration;
  if (generation != generation_) return DeviceTransitionErrorV1::StaleGeneration;
  if (state_ == DeviceStateV1::Lost) {
    return DeviceTransitionErrorV1::DeviceUnavailable;
  }
  state_ = DeviceStateV1::Ready;
  return DeviceTransitionErrorV1::None;
}

FallbackReceiptV1 DeviceGenerationV1::mark_lost(
    std::uint64_t generation) noexcept {
  if (generation == 0 || generation != generation_) return {};
  state_ = DeviceStateV1::Lost;
  if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
    // Generation exhaustion is terminal for this accelerator instance.  Keep
    // the nonzero identity pinned and fail to CPU Safe; never wrap to the
    // reserved generation zero.
    return {generation_, generation_, true, true, true};
  }
  return {generation_, generation_ + 1U, true, true, false};
}

DeviceTransitionErrorV1 DeviceGenerationV1::recover(
    std::uint64_t next_generation) noexcept {
  if (next_generation == 0) return DeviceTransitionErrorV1::MissingGeneration;
  if (state_ != DeviceStateV1::Lost) {
    return DeviceTransitionErrorV1::DeviceUnavailable;
  }
  if (next_generation <= generation_) {
    return DeviceTransitionErrorV1::StaleGeneration;
  }
  generation_ = next_generation;
  state_ = DeviceStateV1::CpuSafe;
  return DeviceTransitionErrorV1::None;
}

}  // namespace latticewake::platform::lpal
