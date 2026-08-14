#include "platform/lpal/sync_v1.hpp"

#include <limits>

namespace latticewake::platform::lpal {
SubmissionResultV1 FrameContextRingV1::acquire(
    std::uint64_t device_generation, std::uint64_t frame_id) noexcept {
  if (device_generation == 0 || frame_id == 0) {
    return {SyncErrorV1::InvalidGeneration, {}};
  }
  if (lost_device_generation_ != 0 &&
      device_generation <= lost_device_generation_) {
    return {device_generation == lost_device_generation_
                ? SyncErrorV1::DeviceLost
                : SyncErrorV1::InvalidGeneration,
            {}};
  }
  if (current_device_generation_ != 0 &&
      device_generation < current_device_generation_) {
    return {SyncErrorV1::InvalidGeneration, {}};
  }
  if (device_generation > current_device_generation_) {
    if (occupied() != 0) return {SyncErrorV1::Backpressure, {}};
    current_device_generation_ = device_generation;
    last_frame_id_ = 0;
    cursor_ = 0;
  }
  if (device_generation != current_device_generation_ ||
      frame_id <= last_frame_id_) {
    return {SyncErrorV1::StaleFrame, {}};
  }
  for (std::size_t offset = 0; offset < slots_.size(); ++offset) {
    const std::size_t index = (cursor_ + offset) % slots_.size();
    Slot& slot = slots_[index];
    if (slot.state != FrameContextStateV1::Available) continue;
    if (slot.generation == std::numeric_limits<std::uint64_t>::max()) {
      return {SyncErrorV1::InvalidGeneration, {}};
    }
    ++slot.generation;
    slot.device_generation = device_generation;
    slot.frame_id = frame_id;
    slot.state = FrameContextStateV1::Submitted;
    last_frame_id_ = frame_id;
    cursor_ = (index + 1U) % slots_.size();
    return {SyncErrorV1::None,
            {static_cast<std::uint8_t>(index), slot.generation,
             device_generation, frame_id}};
  }
  return {SyncErrorV1::Backpressure, {}};
}

SyncErrorV1 FrameContextRingV1::publish(
    const SubmissionTokenV1& token,
    std::uint64_t device_generation) noexcept {
  if (token.slot >= slots_.size() || device_generation == 0 ||
      device_generation != current_device_generation_ ||
      token.device_generation != device_generation) {
    return SyncErrorV1::StaleToken;
  }
  Slot& slot = slots_[token.slot];
  if (slot.generation != token.slot_generation ||
      slot.device_generation != token.device_generation ||
      slot.frame_id != token.frame_id) {
    return SyncErrorV1::StaleToken;
  }
  if (slot.state == FrameContextStateV1::Cancelled) {
    return SyncErrorV1::Cancelled;
  }
  if (slot.state != FrameContextStateV1::Completed) {
    return SyncErrorV1::StaleToken;
  }
  slot.state = FrameContextStateV1::Published;
  return SyncErrorV1::None;
}

SyncErrorV1 FrameContextRingV1::complete(
    const SubmissionTokenV1& token) noexcept {
  if (token.slot >= slots_.size()) return SyncErrorV1::StaleToken;
  Slot& slot = slots_[token.slot];
  if (slot.generation != token.slot_generation ||
      slot.device_generation != token.device_generation ||
      slot.frame_id != token.frame_id ||
      slot.state != FrameContextStateV1::Submitted) {
    return SyncErrorV1::StaleToken;
  }
  slot.state = FrameContextStateV1::Completed;
  return SyncErrorV1::None;
}

SyncErrorV1 FrameContextRingV1::cancel(
    const SubmissionTokenV1& token) noexcept {
  if (token.slot >= slots_.size()) return SyncErrorV1::StaleToken;
  Slot& slot = slots_[token.slot];
  if (slot.generation != token.slot_generation ||
      slot.device_generation != token.device_generation ||
      slot.frame_id != token.frame_id ||
      slot.state == FrameContextStateV1::Available ||
      slot.state == FrameContextStateV1::Published) {
    return SyncErrorV1::StaleToken;
  }
  slot.state = FrameContextStateV1::Cancelled;
  return SyncErrorV1::None;
}

SyncErrorV1 FrameContextRingV1::release(
    const SubmissionTokenV1& token) noexcept {
  if (token.slot >= slots_.size()) return SyncErrorV1::StaleToken;
  Slot& slot = slots_[token.slot];
  if (slot.generation != token.slot_generation ||
      slot.device_generation != token.device_generation ||
      slot.frame_id != token.frame_id ||
      (slot.state != FrameContextStateV1::Completed &&
       slot.state != FrameContextStateV1::Published &&
       slot.state != FrameContextStateV1::Cancelled)) {
    return SyncErrorV1::StaleToken;
  }
  slot.state = FrameContextStateV1::Available;
  slot.device_generation = 0;
  slot.frame_id = 0;
  return SyncErrorV1::None;
}

SyncErrorV1 FrameContextRingV1::invalidate_device(
    std::uint64_t device_generation) noexcept {
  if (device_generation == 0 || current_device_generation_ == 0 ||
      device_generation != current_device_generation_) {
    return SyncErrorV1::InvalidGeneration;
  }
  if (lost_device_generation_ == device_generation) {
    return SyncErrorV1::DeviceLost;
  }
  lost_device_generation_ = device_generation;
  for (Slot& slot : slots_) {
    if (slot.device_generation == device_generation &&
        slot.state != FrameContextStateV1::Available) {
      slot.state = FrameContextStateV1::Cancelled;
    }
  }
  return SyncErrorV1::None;
}

bool FrameContextRingV1::may_publish(
    const SubmissionTokenV1& token,
    std::uint64_t device_generation) const noexcept {
  if (token.slot >= slots_.size() || device_generation == 0 ||
      device_generation != current_device_generation_ ||
      token.device_generation != device_generation) {
    return false;
  }
  const Slot& slot = slots_[token.slot];
  return slot.generation == token.slot_generation &&
         slot.device_generation == token.device_generation &&
         slot.frame_id == token.frame_id &&
         slot.state == FrameContextStateV1::Published;
}

std::size_t FrameContextRingV1::occupied() const noexcept {
  std::size_t count{};
  for (const Slot& slot : slots_) {
    if (slot.state != FrameContextStateV1::Available) ++count;
  }
  return count;
}

}  // namespace latticewake::platform::lpal
