#include "arena/replay_player_v1.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <span>

#include "persistence/replay_player/replay_player_v1.hpp"

namespace {

namespace replay = latticewake::persistence::replay_player;

struct Slot final {
  std::unique_ptr<replay::ReplayPlayerV1> player{};
  std::uint32_t generation = 1U;
  bool retired = false;
};

struct Registry final {
  std::mutex mutex{};
  std::array<Slot, ARENA_REPLAY_PLAYER_MAX_LIVE_SESSIONS_V1> slots{};
};

Registry& registry() noexcept {
  static Registry value;
  return value;
}

[[nodiscard]] bool ranges_overlap(const void* left, std::size_t left_bytes,
                                  const void* right, std::size_t right_bytes) noexcept {
  if (left == nullptr || right == nullptr || left_bytes == 0U || right_bytes == 0U)
    return false;
  const auto left_start = reinterpret_cast<std::uintptr_t>(left);
  const auto right_start = reinterpret_cast<std::uintptr_t>(right);
  if (left_start > std::numeric_limits<std::uintptr_t>::max() - left_bytes ||
      right_start > std::numeric_limits<std::uintptr_t>::max() - right_bytes)
    return true;
  const auto left_end = left_start + left_bytes;
  const auto right_end = right_start + right_bytes;
  return left_start < right_end && right_start < left_end;
}

[[nodiscard]] constexpr arena_replay_player_handle_v1 make_handle(
    std::size_t index, std::uint32_t generation) noexcept {
  return (static_cast<arena_replay_player_handle_v1>(generation)
          << ARENA_REPLAY_PLAYER_HANDLE_GENERATION_SHIFT_V1) |
      static_cast<arena_replay_player_handle_v1>(index + 1U);
}

[[nodiscard]] Slot* lookup(Registry& state,
                           arena_replay_player_handle_v1 handle) noexcept {
  const auto index = static_cast<std::uint32_t>(handle);
  const auto generation = static_cast<std::uint32_t>(
      handle >> ARENA_REPLAY_PLAYER_HANDLE_GENERATION_SHIFT_V1);
  if (index == 0U || generation == 0U || index > state.slots.size()) return nullptr;
  Slot& slot = state.slots[index - 1U];
  return slot.player != nullptr && slot.generation == generation ? &slot : nullptr;
}

[[nodiscard]] arena_replay_player_result_v1 validate_layout(
    std::uint32_t version, std::uint32_t size, std::size_t expected) noexcept {
  if (version != ARENA_REPLAY_PLAYER_ABI_VERSION_V1)
    return ARENA_REPLAY_PLAYER_RESULT_UNSUPPORTED_ABI_VERSION_V1;
  if (size != expected) return ARENA_REPLAY_PLAYER_RESULT_INVALID_STRUCT_SIZE_V1;
  return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
}

[[nodiscard]] arena_replay_player_result_v1 validate_output(
    void* buffer, std::uint32_t buffer_bytes, std::uint32_t* required,
    std::size_t exact_size) noexcept {
  if (required == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
  if (ranges_overlap(buffer, buffer_bytes, required, sizeof(*required)))
    return ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1;
  if (buffer == nullptr || buffer_bytes < exact_size) {
    *required = static_cast<std::uint32_t>(exact_size);
    return ARENA_REPLAY_PLAYER_RESULT_BUFFER_TOO_SMALL_V1;
  }
  return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
}

[[nodiscard]] arena_replay_player_result_v1 map_status(
    replay::ReplayPlayerStatusV1 status) noexcept {
  switch (status) {
    case replay::ReplayPlayerStatusV1::Ready:
    case replay::ReplayPlayerStatusV1::Advanced:
    case replay::ReplayPlayerStatusV1::Terminal:
      return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
    case replay::ReplayPlayerStatusV1::Cancelled:
      return ARENA_REPLAY_PLAYER_RESULT_CANCELLED_V1;
    case replay::ReplayPlayerStatusV1::ReplayDiverged:
      return ARENA_REPLAY_PLAYER_RESULT_REPLAY_DIVERGED_V1;
    case replay::ReplayPlayerStatusV1::LimitExceeded:
      return ARENA_REPLAY_PLAYER_RESULT_LIMIT_EXCEEDED_V1;
    case replay::ReplayPlayerStatusV1::AllocationFailure:
      return ARENA_REPLAY_PLAYER_RESULT_ALLOCATION_FAILURE_V1;
    case replay::ReplayPlayerStatusV1::NotLoaded:
    case replay::ReplayPlayerStatusV1::DecodeRejected:
    case replay::ReplayPlayerStatusV1::ReplayRejected:
      return ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1;
  }
  return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1;
}

[[nodiscard]] std::uint32_t export_status(replay::ReplayPlayerStatusV1 status) noexcept {
  switch (status) {
    case replay::ReplayPlayerStatusV1::Ready: return ARENA_REPLAY_PLAYER_STATUS_READY_V1;
    case replay::ReplayPlayerStatusV1::Advanced: return ARENA_REPLAY_PLAYER_STATUS_ADVANCED_V1;
    case replay::ReplayPlayerStatusV1::Terminal: return ARENA_REPLAY_PLAYER_STATUS_TERMINAL_V1;
    default: return ARENA_REPLAY_PLAYER_STATUS_READY_V1;
  }
}

[[nodiscard]] std::uint32_t export_operation(replay::ReplayPlayerOperationV1 operation) noexcept {
  switch (operation) {
    case replay::ReplayPlayerOperationV1::None: return ARENA_REPLAY_PLAYER_OPERATION_NONE_V1;
    case replay::ReplayPlayerOperationV1::D4Tick: return ARENA_REPLAY_PLAYER_OPERATION_D4_TICK_V1;
    case replay::ReplayPlayerOperationV1::D5Cutover: return ARENA_REPLAY_PLAYER_OPERATION_D5_CUTOVER_V1;
    case replay::ReplayPlayerOperationV1::D5Intent: return ARENA_REPLAY_PLAYER_OPERATION_D5_INTENT_V1;
  }
  return ARENA_REPLAY_PLAYER_OPERATION_NONE_V1;
}

[[nodiscard]] arena_replay_player_load_receipt_v1 export_load(
    const replay::ReplayPlayerLoadReceiptV1& source) noexcept {
  return {.struct_size = sizeof(arena_replay_player_load_receipt_v1),
          .abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1,
          .status = export_status(source.status),
          .reserved_must_be_zero = 0U,
          .d4_tick_count = source.d4_tick_count,
          .d5_intent_count = source.d5_intent_count,
          .terminal_canonical_hash = source.terminal_canonical_hash,
          .accepted_input_bytes = source.accepted_input_bytes,
          .maximum_retained_replay_bytes = source.maximum_retained_replay_bytes};
}

[[nodiscard]] arena_replay_player_step_receipt_v1 export_step(
    const replay::ReplayPlayerStepReceiptV1& source) noexcept {
  return {.struct_size = sizeof(arena_replay_player_step_receipt_v1),
          .abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1,
          .status = export_status(source.status),
          .operation = export_operation(source.operation),
          .operation_index = source.operation_index,
          .canonical_hash = source.canonical_hash,
          .terminal = source.terminal ? 1U : 0U,
          .reserved_must_be_zero = 0U};
}

[[nodiscard]] arena_replay_player_snapshot_v1 export_snapshot(
    const latticewake::sim::ImmutableSnapshot& source) noexcept {
  arena_replay_player_snapshot_v1 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1;
  result.tick = source.tick;
  result.canonical_hash = source.canonical_hash;
  result.dimension = source.dimension;
  result.player_phase = static_cast<std::uint32_t>(source.player_phase);
  std::memcpy(result.player_axes, source.player_axes.data(), sizeof(result.player_axes));
  std::memcpy(result.ghost_axes, source.ghost_axes.data(), sizeof(result.ghost_axes));
  result.ghost_vitality_milliunits = source.ghost_vitality_milliunits;
  result.ghost_status_count = static_cast<std::uint32_t>(source.ghost_status_count);
  result.combat_event_count = static_cast<std::uint32_t>(source.combat_event_count);
  result.causal_event_count = static_cast<std::uint32_t>(source.causal_event_count);
  result.universe_ticks = source.universe_ticks;
  result.proper_subticks = source.proper_subticks;
  result.last_causal_observation_tick = source.last_causal_observation_tick;
  return result;
}

[[nodiscard]] arena_replay_player_d4_projection_v1 export_projection(
    const latticewake::sim::ImmutableSnapshot& source) noexcept {
  arena_replay_player_d4_projection_v1 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1;
  result.observation_tick = source.tick;
  result.canonical_hash = source.canonical_hash;
  result.dimension = source.dimension;
  result.visible_actor_count = 2U;
  for (std::size_t index = 0; index < 3U; ++index) {
    result.player_spatial_axes[index] = source.player_axes[index];
    result.ghost_spatial_axes[index] = source.ghost_axes[index];
  }
  result.player_hidden_axis = source.player_axes[3];
  result.ghost_hidden_axis = source.ghost_axes[3];
  result.disclosure_flags = UINT64_C(0x007f);
  return result;
}

[[nodiscard]] bool create_outputs_disjoint(
    const arena_replay_player_create_request_v1* request,
    arena_replay_player_handle_v1* handle, void* receipt,
    std::uint32_t receipt_bytes, std::uint32_t* required) noexcept {
  return !ranges_overlap(request, sizeof(*request), handle, sizeof(*handle)) &&
      !ranges_overlap(request, sizeof(*request), receipt, receipt_bytes) &&
      !ranges_overlap(request, sizeof(*request), required, sizeof(*required)) &&
      !ranges_overlap(request->replay_bytes, request->replay_byte_count, handle,
                      sizeof(*handle)) &&
      !ranges_overlap(request->replay_bytes, request->replay_byte_count, receipt,
                      receipt_bytes) &&
      !ranges_overlap(request->replay_bytes, request->replay_byte_count, required,
                      sizeof(*required)) &&
      !ranges_overlap(handle, sizeof(*handle), receipt, receipt_bytes) &&
      !ranges_overlap(handle, sizeof(*handle), required, sizeof(*required));
}

}  // namespace

extern "C" arena_replay_player_result_v1 arena_replay_player_get_capabilities_v1(
    arena_replay_player_capabilities_v1* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) {
  try {
    const auto output = validate_output(buffer, buffer_bytes, out_required_bytes,
                                        sizeof(*buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    const arena_replay_player_capabilities_v1 result{
        .struct_size = sizeof(result),
        .abi_version = ARENA_REPLAY_PLAYER_ABI_VERSION_V1,
        .maximum_artifact_bytes = ARENA_REPLAY_PLAYER_MAX_ARTIFACT_BYTES_V1,
        .maximum_live_sessions = ARENA_REPLAY_PLAYER_MAX_LIVE_SESSIONS_V1,
        .maximum_replay_operations = static_cast<std::uint32_t>(
            replay::kMaximumReplayPlayerOperationsV1),
        .reserved_must_be_zero = 0U,
        .feature_flags = ARENA_REPLAY_PLAYER_FEATURE_CALLER_OWNED_BUFFERS_V1 |
                         ARENA_REPLAY_PLAYER_FEATURE_CANCELLATION_V1 |
                         ARENA_REPLAY_PLAYER_FEATURE_D4_PROJECTION_COPY_V1 |
                         ARENA_REPLAY_PLAYER_FEATURE_D5_REPLAY_ORDERING_V1};
    std::memcpy(buffer, &result, sizeof(result));
    *out_required_bytes = static_cast<std::uint32_t>(sizeof(result));
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_create_v1(
    const arena_replay_player_create_request_v1* request,
    arena_replay_player_handle_v1* out_handle,
    arena_replay_player_load_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes, std::uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr || out_handle == nullptr || request->replay_bytes == nullptr ||
        request->replay_byte_count == 0U ||
        request->replay_byte_count > ARENA_REPLAY_PLAYER_MAX_ARTIFACT_BYTES_V1)
      return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    const auto layout = validate_layout(request->abi_version, request->struct_size,
                                        sizeof(*request));
    if (layout != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return layout;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    if (!create_outputs_disjoint(request, out_handle, receipt_buffer,
                                 receipt_buffer_bytes, out_required_receipt_bytes))
      return ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1;
    auto candidate = std::make_unique<replay::ReplayPlayerV1>();
    const auto loaded = candidate->load(
        std::span(reinterpret_cast<const std::byte*>(request->replay_bytes),
                  request->replay_byte_count),
        request->cancellation_requested != 0U);
    const auto mapped = map_status(loaded.status);
    if (mapped != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return mapped;
    const auto output = validate_output(receipt_buffer, receipt_buffer_bytes,
                                        out_required_receipt_bytes,
                                        sizeof(*receipt_buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    const auto copied = export_load(loaded);
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (std::size_t index = 0; index < state.slots.size(); ++index) {
      Slot& slot = state.slots[index];
      if (slot.player != nullptr || slot.retired) continue;
      slot.player = std::move(candidate);
      const auto handle = make_handle(index, slot.generation);
      std::memcpy(receipt_buffer, &copied, sizeof(copied));
      *out_required_receipt_bytes = static_cast<std::uint32_t>(sizeof(copied));
      *out_handle = handle;
      return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
    }
    return ARENA_REPLAY_PLAYER_RESULT_HANDLE_CAPACITY_EXHAUSTED_V1;
  } catch (const std::bad_alloc&) {
    return ARENA_REPLAY_PLAYER_RESULT_ALLOCATION_FAILURE_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_destroy_v1(
    arena_replay_player_handle_v1 handle) {
  try {
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup(state, handle);
    if (slot == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1;
    slot->player.reset();
    if (slot->generation == std::numeric_limits<std::uint32_t>::max()) slot->retired = true;
    else ++slot->generation;
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_advance_v1(
    arena_replay_player_handle_v1 handle,
    const arena_replay_player_operation_request_v1* request,
    arena_replay_player_step_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes, std::uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    const auto layout = validate_layout(request->abi_version, request->struct_size,
                                        sizeof(*request));
    if (layout != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return layout;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup(state, handle);
    if (slot == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1;
    if (ranges_overlap(request, sizeof(*request), receipt_buffer, receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes)))
      return ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1;
    const auto output = validate_output(receipt_buffer, receipt_buffer_bytes,
                                        out_required_receipt_bytes,
                                        sizeof(*receipt_buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    const auto advanced = slot->player->advance(request->cancellation_requested != 0U);
    const auto mapped = map_status(advanced.status);
    if (mapped != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return mapped;
    const auto copied = export_step(advanced);
    std::memcpy(receipt_buffer, &copied, sizeof(copied));
    *out_required_receipt_bytes = static_cast<std::uint32_t>(sizeof(copied));
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_restart_v1(
    arena_replay_player_handle_v1 handle,
    const arena_replay_player_operation_request_v1* request,
    arena_replay_player_load_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes, std::uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    const auto layout = validate_layout(request->abi_version, request->struct_size,
                                        sizeof(*request));
    if (layout != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return layout;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_REPLAY_PLAYER_RESULT_INVALID_ARGUMENT_V1;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup(state, handle);
    if (slot == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1;
    if (ranges_overlap(request, sizeof(*request), receipt_buffer, receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes)))
      return ARENA_REPLAY_PLAYER_RESULT_OUTPUT_OVERLAP_V1;
    const auto output = validate_output(receipt_buffer, receipt_buffer_bytes,
                                        out_required_receipt_bytes,
                                        sizeof(*receipt_buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    const auto restarted = slot->player->restart(request->cancellation_requested != 0U);
    const auto mapped = map_status(restarted.status);
    if (mapped != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return mapped;
    const auto copied = export_load(restarted);
    std::memcpy(receipt_buffer, &copied, sizeof(copied));
    *out_required_receipt_bytes = static_cast<std::uint32_t>(sizeof(copied));
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_copy_snapshot_v1(
    arena_replay_player_handle_v1 handle, arena_replay_player_snapshot_v1* buffer,
    std::uint32_t buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup(state, handle);
    if (slot == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1;
    const auto output = validate_output(buffer, buffer_bytes, out_required_bytes,
                                        sizeof(*buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    latticewake::sim::ImmutableSnapshot snapshot{};
    if (!slot->player->copy_snapshot(snapshot))
      return ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1;
    const auto copied = export_snapshot(snapshot);
    std::memcpy(buffer, &copied, sizeof(copied));
    *out_required_bytes = static_cast<std::uint32_t>(sizeof(copied));
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_replay_player_result_v1 arena_replay_player_copy_d4_projection_v1(
    arena_replay_player_handle_v1 handle,
    arena_replay_player_d4_projection_v1* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) {
  try {
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup(state, handle);
    if (slot == nullptr) return ARENA_REPLAY_PLAYER_RESULT_INVALID_HANDLE_V1;
    const auto output = validate_output(buffer, buffer_bytes, out_required_bytes,
                                        sizeof(*buffer));
    if (output != ARENA_REPLAY_PLAYER_RESULT_OK_V1) return output;
    latticewake::sim::ImmutableSnapshot snapshot{};
    if (!slot->player->copy_snapshot(snapshot))
      return ARENA_REPLAY_PLAYER_RESULT_REPLAY_REJECTED_V1;
    if (snapshot.dimension != 4U)
      return ARENA_REPLAY_PLAYER_RESULT_D4_PROJECTION_UNAVAILABLE_V1;
    latticewake::sim::D4ProjectionSnapshotV1 projection{};
    if (!slot->player->copy_d4_projection_snapshot_v1(projection))
      return ARENA_REPLAY_PLAYER_RESULT_D4_PROJECTION_UNAVAILABLE_V1;
    const auto copied = export_projection(snapshot);
    std::memcpy(buffer, &copied, sizeof(copied));
    *out_required_bytes = static_cast<std::uint32_t>(sizeof(copied));
    return ARENA_REPLAY_PLAYER_RESULT_OK_V1;
  } catch (...) { return ARENA_REPLAY_PLAYER_RESULT_INTERNAL_FAILURE_V1; }
}
