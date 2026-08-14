#include "arena/persistence_v5.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <vector>

#include "persistence/artifact.hpp"
#include "universe/climate/climate_manifest.hpp"

namespace {

using latticewake::persistence::ArtifactError;
using latticewake::persistence::Replay;
using latticewake::persistence::ResumableSave;

struct Session final {
  arena_persistence_kind_v5 kind = 0;
  std::vector<std::byte> copied_bytes{};
  arena_persistence_restore_receipt_v5 receipt{};
};

struct Slot final {
  std::unique_ptr<Session> session{};
  std::uint32_t generation = 1;
  bool retired = false;
};

struct Registry final {
  std::mutex mutex{};
  std::array<Slot, ARENA_PERSISTENCE_MAX_LIVE_SESSIONS_V5> slots{};
};

Registry& registry() noexcept {
  static Registry value;
  return value;
}

[[nodiscard]] constexpr bool range_overlaps(const void* left, std::size_t left_bytes,
                                            const void* right,
                                            std::size_t right_bytes) noexcept {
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

[[nodiscard]] constexpr arena_persistence_session_v5 make_handle(
    std::size_t slot_index, std::uint32_t generation) noexcept {
  return (static_cast<arena_persistence_session_v5>(generation)
          << ARENA_PERSISTENCE_HANDLE_GENERATION_SHIFT_V5) |
         static_cast<arena_persistence_session_v5>(slot_index + 1U);
}

[[nodiscard]] Slot* lookup_slot(Registry& state,
                                 arena_persistence_session_v5 handle) noexcept {
  const auto index = static_cast<std::uint32_t>(handle);
  const auto generation = static_cast<std::uint32_t>(
      handle >> ARENA_PERSISTENCE_HANDLE_GENERATION_SHIFT_V5);
  if (index == 0U || generation == 0U || index > state.slots.size()) return nullptr;
  Slot& slot = state.slots[index - 1U];
  return slot.session != nullptr && slot.generation == generation ? &slot : nullptr;
}

[[nodiscard]] arena_persistence_result_v5 map_error(ArtifactError error) noexcept {
  switch (error) {
    case ArtifactError::None:
      return ARENA_PERSISTENCE_RESULT_OK_V5;
    case ArtifactError::UnsupportedVersion:
      return ARENA_PERSISTENCE_RESULT_UNSUPPORTED_ARTIFACT_V5;
    case ArtifactError::AllocationFailure:
      return ARENA_PERSISTENCE_RESULT_ALLOCATION_FAILURE_V5;
    case ArtifactError::Oversize:
    case ArtifactError::LimitExceeded:
      return ARENA_PERSISTENCE_RESULT_INVALID_ARGUMENT_V5;
    default:
      return ARENA_PERSISTENCE_RESULT_INVALID_ARTIFACT_V5;
  }
}

/* Reconstruct the same pointer-free climate setup used by the artifact
 * decoder, then make import_resumable_save perform its stricter identity and
 * atomic Simulation import check. The candidate dies before a v5 session is
 * published, so this does not retain a second mutable game authority. */
[[nodiscard]] arena_persistence_result_v5 cold_validate_resumable(
    const ResumableSave& save,
    latticewake::sim::ImmutableSnapshot& terminal) noexcept {
  try {
    const auto& image = save.base_state.configuration;
    latticewake::sim::SimulationConfig configuration{
        .session_id = image.session_id,
        .master_seed = image.master_seed,
        .ruleset_generation = image.ruleset_generation,
        .content_compatibility_generation = image.content_compatibility_generation,
        .tick_pipeline_version = image.tick_pipeline_version,
    };
    std::optional<latticewake::universe::climate::ClimateManifest> manifest;
    if (save.climate_setup != nullptr) {
      const auto built = latticewake::universe::climate::make_climate_manifest(
          save.climate_setup->manifest);
      if (built.status != latticewake::universe::climate::ManifestStatus::Valid ||
          !built.manifest.has_value() ||
          save.climate_setup->emitted_event_count >
              save.climate_setup->emitted_events.size()) {
        return ARENA_PERSISTENCE_RESULT_INVALID_ARTIFACT_V5;
      }
      manifest.emplace(*built.manifest);
      configuration.climate_setup = {
          .manifest = &*manifest,
          .proposal = {
              .manifest_digest = save.climate_setup->manifest_digest,
              .input_digest = save.climate_setup->input_digest,
              .output_digest = save.climate_setup->output_digest,
              .universe_tick = save.climate_setup->universe_tick,
              .deterministic_seed = save.climate_setup->deterministic_seed,
              .scalar_cpu_fallback_complete =
                  save.climate_setup->scalar_cpu_fallback_complete,
              .emitted_events = std::span(
                  save.climate_setup->emitted_events.data(),
                  save.climate_setup->emitted_event_count),
          },
      };
    }
    latticewake::sim::Simulation candidate(configuration);
    const ArtifactError imported =
        latticewake::persistence::import_resumable_save(save, candidate);
    if (imported != ArtifactError::None) return map_error(imported);
    terminal = candidate.snapshot();
    return ARENA_PERSISTENCE_RESULT_OK_V5;
  } catch (const std::bad_alloc&) {
    return ARENA_PERSISTENCE_RESULT_ALLOCATION_FAILURE_V5;
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

[[nodiscard]] arena_persistence_result_v5 validate_struct_output(
    void* buffer, std::uint32_t buffer_bytes, std::uint32_t* required,
    std::size_t exact_bytes) noexcept {
  if (required == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_ARGUMENT_V5;
  if (range_overlaps(buffer, buffer_bytes, required, sizeof(*required))) {
    return ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5;
  }
  if (buffer == nullptr || buffer_bytes < exact_bytes) {
    *required = static_cast<std::uint32_t>(exact_bytes);
    return ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5;
  }
  *required = static_cast<std::uint32_t>(exact_bytes);
  return ARENA_PERSISTENCE_RESULT_OK_V5;
}

[[nodiscard]] arena_persistence_result_v5 copy_bytes(
    const Session& session, arena_persistence_kind_v5 required_kind,
    std::uint8_t* byte_buffer, std::uint32_t byte_buffer_bytes,
    std::uint32_t* out_required_bytes) noexcept {
  if (out_required_bytes == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_ARGUMENT_V5;
  if (range_overlaps(byte_buffer, byte_buffer_bytes, out_required_bytes,
                     sizeof(*out_required_bytes))) {
    return ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5;
  }
  if (session.kind != required_kind) return ARENA_PERSISTENCE_RESULT_WRONG_ARTIFACT_KIND_V5;
  const auto required = static_cast<std::uint32_t>(session.copied_bytes.size());
  if (byte_buffer == nullptr || byte_buffer_bytes < required) {
    *out_required_bytes = required;
    return ARENA_PERSISTENCE_RESULT_BUFFER_TOO_SMALL_V5;
  }
  *out_required_bytes = required;
  std::memcpy(byte_buffer, session.copied_bytes.data(), required);
  return ARENA_PERSISTENCE_RESULT_OK_V5;
}

[[nodiscard]] arena_persistence_result_v5 create_session(
    const std::uint8_t* bytes, std::uint32_t byte_count,
    arena_persistence_session_v5* out_session,
    arena_persistence_kind_v5 kind) noexcept {
  if (bytes == nullptr || byte_count == 0U || out_session == nullptr ||
      byte_count > ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5) {
    return ARENA_PERSISTENCE_RESULT_INVALID_ARGUMENT_V5;
  }
  if (range_overlaps(bytes, byte_count, out_session, sizeof(*out_session))) {
    return ARENA_PERSISTENCE_RESULT_OUTPUT_OVERLAP_V5;
  }
  try {
    auto candidate = std::make_unique<Session>();
    candidate->kind = kind;
    candidate->copied_bytes.assign(
        reinterpret_cast<const std::byte*>(bytes),
        reinterpret_cast<const std::byte*>(bytes) + byte_count);

    arena_persistence_restore_receipt_v5 receipt{};
    receipt.struct_size = sizeof(receipt);
    receipt.abi_version = ARENA_PERSISTENCE_ABI_VERSION_V5;
    receipt.artifact_kind = kind;
    receipt.artifact_bytes = byte_count;

    if (kind == ARENA_PERSISTENCE_KIND_RESUMABLE_SAVE_V5) {
      ResumableSave save{};
      const ArtifactError decoded = latticewake::persistence::decode_resumable_save(
          candidate->copied_bytes, save);
      if (decoded != ArtifactError::None) return map_error(decoded);
      latticewake::sim::ImmutableSnapshot terminal{};
      const auto validated = cold_validate_resumable(save, terminal);
      if (validated != ARENA_PERSISTENCE_RESULT_OK_V5) return validated;
      // The decoder validates the artifact structure; this second private
      // candidate additionally exercises the admitted import identity path.
      receipt.restored = 1U;
      receipt.tick = terminal.tick;
      receipt.canonical_hash = terminal.canonical_hash;
    } else {
      Replay replay{};
      const ArtifactError decoded = latticewake::persistence::decode_replay(
          candidate->copied_bytes, replay);
      if (decoded != ArtifactError::None) return map_error(decoded);
      latticewake::sim::ImmutableSnapshot terminal{};
      const ArtifactError replayed = latticewake::persistence::replay_cold(replay, terminal);
      if (replayed != ArtifactError::None) return map_error(replayed);
      receipt.restored = 1U;
      receipt.tick = terminal.tick;
      receipt.canonical_hash = terminal.canonical_hash;
    }
    candidate->receipt = receipt;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (std::size_t index = 0; index < state.slots.size(); ++index) {
      Slot& slot = state.slots[index];
      if (slot.session != nullptr || slot.retired) continue;
      slot.session = std::move(candidate);
      *out_session = make_handle(index, slot.generation);
      return ARENA_PERSISTENCE_RESULT_OK_V5;
    }
    return ARENA_PERSISTENCE_RESULT_HANDLE_CAPACITY_EXHAUSTED_V5;
  } catch (const std::bad_alloc&) {
    return ARENA_PERSISTENCE_RESULT_ALLOCATION_FAILURE_V5;
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

}  // namespace

extern "C" arena_persistence_result_v5 arena_persistence_get_capabilities_v5(
    arena_persistence_capabilities_v5* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) {
  try {
    const auto validated = validate_struct_output(
        buffer, buffer_bytes, out_required_bytes, sizeof(*buffer));
    if (validated != ARENA_PERSISTENCE_RESULT_OK_V5) return validated;
    const arena_persistence_capabilities_v5 result{
        .struct_size = sizeof(result),
        .abi_version = ARENA_PERSISTENCE_ABI_VERSION_V5,
        .maximum_artifact_bytes = ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5,
        .maximum_live_sessions = ARENA_PERSISTENCE_MAX_LIVE_SESSIONS_V5,
        .feature_flags = ARENA_PERSISTENCE_FEATURE_CALLER_OWNED_BUFFERS_V5 |
                         ARENA_PERSISTENCE_FEATURE_COLD_RESTORE_VALIDATION_V5 |
                         ARENA_PERSISTENCE_FEATURE_COLD_REPLAY_VALIDATION_V5 |
                         ARENA_PERSISTENCE_FEATURE_NO_FILESYSTEM_V5,
        .reserved_must_be_zero = 0,
    };
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_PERSISTENCE_RESULT_OK_V5;
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

extern "C" arena_persistence_result_v5 arena_persistence_create_from_resumable_v5(
    const std::uint8_t* bytes, std::uint32_t byte_count,
    arena_persistence_session_v5* out_session) {
  return create_session(bytes, byte_count, out_session,
                        ARENA_PERSISTENCE_KIND_RESUMABLE_SAVE_V5);
}

extern "C" arena_persistence_result_v5 arena_persistence_create_from_replay_v5(
    const std::uint8_t* bytes, std::uint32_t byte_count,
    arena_persistence_session_v5* out_session) {
  return create_session(bytes, byte_count, out_session,
                        ARENA_PERSISTENCE_KIND_REPLAY_V5);
}

extern "C" arena_persistence_result_v5 arena_persistence_destroy_v5(
    arena_persistence_session_v5 session) {
  try {
    if (session == 0U) return ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup_slot(state, session);
    if (slot == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5;
    slot->session.reset();
    if (slot->generation == std::numeric_limits<std::uint32_t>::max()) {
      slot->retired = true;
    } else {
      ++slot->generation;
    }
    return ARENA_PERSISTENCE_RESULT_OK_V5;
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

extern "C" arena_persistence_result_v5 arena_persistence_copy_resumable_bytes_v5(
    arena_persistence_session_v5 session, std::uint8_t* byte_buffer,
    std::uint32_t byte_buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup_slot(state, session);
    if (slot == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5;
    return copy_bytes(*slot->session, ARENA_PERSISTENCE_KIND_RESUMABLE_SAVE_V5,
                      byte_buffer, byte_buffer_bytes, out_required_bytes);
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

extern "C" arena_persistence_result_v5 arena_persistence_copy_replay_bytes_v5(
    arena_persistence_session_v5 session, std::uint8_t* byte_buffer,
    std::uint32_t byte_buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup_slot(state, session);
    if (slot == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5;
    return copy_bytes(*slot->session, ARENA_PERSISTENCE_KIND_REPLAY_V5,
                      byte_buffer, byte_buffer_bytes, out_required_bytes);
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}

extern "C" arena_persistence_result_v5 arena_persistence_copy_restore_receipt_v5(
    arena_persistence_session_v5 session,
    arena_persistence_restore_receipt_v5* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) {
  try {
    const auto validated = validate_struct_output(
        buffer, buffer_bytes, out_required_bytes, sizeof(*buffer));
    if (validated != ARENA_PERSISTENCE_RESULT_OK_V5) return validated;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = lookup_slot(state, session);
    if (slot == nullptr) return ARENA_PERSISTENCE_RESULT_INVALID_HANDLE_V5;
    std::memcpy(buffer, &slot->session->receipt, sizeof(*buffer));
    return ARENA_PERSISTENCE_RESULT_OK_V5;
  } catch (...) {
    return ARENA_PERSISTENCE_RESULT_INTERNAL_FAILURE_V5;
  }
}
