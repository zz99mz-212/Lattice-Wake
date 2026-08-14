#include "arena/simulation.h"
#include "arena/d5_projection_v1.h"
#include "arena/d5_consequence_v1.h"
#include "arena/d6_v1.h"
#include "arena/d6_intents_v1.h"
#include "arena/mixed_seven_semantic_v1.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <span>
#include <vector>

#include "ai/runtime/live_d4_tick_v6.hpp"
#include "persistence/artifact.hpp"
#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "interop/d5_projection_v1_internal.hpp"
#include "interop/d6_v1.hpp"
#include "interop/d6_intents_v1.hpp"
#include "interop/mixed_seven_semantic_v1.hpp"
#include "projection/d5_campaign_projection.hpp"
#include "render/adapters/d4_slice_adapter.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::CommandRejection;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
using latticewake::render::adapters::D4SliceAdapterStatus;
using latticewake::render::adapters::D4SliceRenderAdapter;
using latticewake::persistence::ArtifactError;
using latticewake::persistence::Replay;
using latticewake::persistence::ReplayD5Intent;
using latticewake::persistence::ReplayTick;
using latticewake::persistence::ResumableClimateSetup;
using latticewake::persistence::ResumableSave;
using latticewake::ai::runtime::LiveD4GhostAiTickReceiptV6;
using latticewake::ai::runtime::LiveD4GhostAiTickStatusV6;
namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::sim::progression;
namespace worldgen = latticewake::universe::worldgen;
namespace universe_progression = latticewake::universe::progression;

static_assert(sizeof(arena_command_v1::payload) == latticewake::sim::kMaximumCommandPayloadBytes);
static_assert(ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1 == latticewake::sim::kMaximumCommandsPerTick);
static_assert(ARENA_SIMULATION_MAX_PAYLOAD_BYTES_V1 == latticewake::sim::kMaximumCommandPayloadBytes);
static_assert(ARENA_SIMULATION_PHASE_COUNT_V1 == latticewake::sim::kCanonicalPhaseOrder.size());
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::None) == ARENA_D4_REJECTION_NONE_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::SetupUnavailable) == ARENA_D4_REJECTION_SETUP_UNAVAILABLE_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::MalformedIntent) == ARENA_D4_REJECTION_MALFORMED_INTENT_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::IllegalMovement) == ARENA_D4_REJECTION_ILLEGAL_MOVEMENT_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::MovementStateOverflow) == ARENA_D4_REJECTION_MOVEMENT_STATE_OVERFLOW_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::DuplicateTransition) == ARENA_D4_REJECTION_DUPLICATE_TRANSITION_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::WrongSeamPreview) == ARENA_D4_REJECTION_WRONG_SEAM_PREVIEW_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::StaleActorPreview) == ARENA_D4_REJECTION_STALE_ACTOR_PREVIEW_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::TransitionRejected) == ARENA_D4_REJECTION_TRANSITION_REJECTED_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::IllegalCombat) == ARENA_D4_REJECTION_ILLEGAL_COMBAT_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::CombatRejected) == ARENA_D4_REJECTION_COMBAT_REJECTED_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::CausalityRejected) == ARENA_D4_REJECTION_CAUSALITY_REJECTED_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::TimeRejected) == ARENA_D4_REJECTION_TIME_REJECTED_V2);
static_assert(static_cast<std::uint32_t>(latticewake::sim::integration::D4Rejection::CanonicalEncodingRejected) == ARENA_D4_REJECTION_CANONICAL_ENCODING_REJECTED_V2);

struct HandleRecord final {
  explicit HandleRecord(SimulationConfig config) noexcept
      : session_id(config.session_id), simulation(config) {}
  HandleRecord(std::uint64_t published_session_id, Simulation&& source) noexcept
      : session_id(published_session_id), simulation(std::move(source)) {}

  std::uint64_t session_id = 0;
  Simulation simulation;
  std::array<Command, latticewake::sim::kMaximumCommandsPerTick> pending{};
  std::size_t pending_count = 0;
  // Opt-in copied consumer configuration. It never becomes canonical state;
  // each live tick re-derives a legal command from a fresh base-state copy.
  latticewake::content::catalog::Catalog live_d4_ai_catalog{};
  latticewake::ai::runtime::LiveD4GhostAiConfigV6 live_d4_ai_config{};
  std::uint64_t live_d4_ai_catalog_digest = 0;
  bool live_d4_ai_enabled = false;
  // Presentation cache/working memory. The adapter receives the simulation as
  // a const source and owns no canonical pointer after render() returns.
  D4SliceRenderAdapter d4_renderer{};
};

struct HandleSlot final {
  std::unique_ptr<HandleRecord> record;
  std::uint32_t generation = 1;
  bool retired = false;
};

struct Registry final {
  std::mutex mutex;
  std::array<HandleSlot, ARENA_SIMULATION_MAX_LIVE_HANDLES_V1> slots{};
};

Registry& registry() {
  static Registry value;
  return value;
}

[[nodiscard]] arena_result validate_version_and_size(std::uint32_t version,
                                                      std::uint32_t struct_size,
                                                      std::uint32_t expected_version,
                                                      std::size_t expected_size) noexcept {
  if (version != expected_version) return ARENA_RESULT_UNSUPPORTED_ABI_VERSION;
  if (struct_size != expected_size) return ARENA_RESULT_INVALID_STRUCT_SIZE;
  return ARENA_RESULT_OK;
}

[[nodiscard]] arena_result validate_output(void* buffer, std::uint32_t buffer_bytes,
                                           std::uint32_t* out_required,
                                           std::size_t required_size) noexcept {
  if (out_required == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  if (required_size > std::numeric_limits<std::uint32_t>::max()) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
  if (buffer != nullptr && buffer_bytes != 0) {
    const auto buffer_begin = reinterpret_cast<std::uintptr_t>(buffer);
    const auto required_begin = reinterpret_cast<std::uintptr_t>(out_required);
    constexpr std::size_t kRequiredBytes = sizeof(*out_required);
    if (buffer_bytes > std::numeric_limits<std::uintptr_t>::max() - buffer_begin ||
        kRequiredBytes > std::numeric_limits<std::uintptr_t>::max() - required_begin) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    const auto buffer_end = buffer_begin + buffer_bytes;
    const auto required_end = required_begin + kRequiredBytes;
    if (buffer_begin < required_end && required_begin < buffer_end) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
  }
  if (buffer_bytes < required_size) {
    *out_required = static_cast<std::uint32_t>(required_size);
    return ARENA_RESULT_BUFFER_TOO_SMALL;
  }
  if (buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  *out_required = static_cast<std::uint32_t>(required_size);
  return ARENA_RESULT_OK;
}

[[nodiscard]] bool ranges_overlap(const void* left, std::size_t left_bytes,
                                  const void* right, std::size_t right_bytes) noexcept {
  if (left == nullptr || right == nullptr || left_bytes == 0 || right_bytes == 0) {
    return false;
  }
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left);
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right);
  if (left_bytes > std::numeric_limits<std::uintptr_t>::max() - left_begin ||
      right_bytes > std::numeric_limits<std::uintptr_t>::max() - right_begin) {
    return true;
  }
  const auto left_end = left_begin + left_bytes;
  const auto right_end = right_begin + right_bytes;
  return left_begin < right_end && right_begin < left_end;
}

// D6 operations preserve every caller output on invalid-handle, stale-source,
// admission, decode, and internal failures.  Unlike the legacy helper above,
// this preflight writes the required size only for BUFFER_TOO_SMALL; a
// successful capacity check is side-effect free until the operation commits.
[[nodiscard]] arena_result preflight_d6_fixed_output(
    void* buffer, std::uint32_t buffer_bytes, std::uint32_t* out_required,
    std::size_t required_size) noexcept {
  if (out_required == nullptr ||
      required_size > std::numeric_limits<std::uint32_t>::max()) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  if (ranges_overlap(buffer, buffer_bytes, out_required,
                     sizeof(*out_required))) {
    return ARENA_RESULT_OUTPUT_OVERLAP;
  }
  if (buffer_bytes < required_size) {
    *out_required = static_cast<std::uint32_t>(required_size);
    return ARENA_RESULT_BUFFER_TOO_SMALL;
  }
  if (buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  return ARENA_RESULT_OK;
}

[[nodiscard]] arena_result map_d6_product_status(
    latticewake::sim::progression::d6::v1::product_trust::
        D6ProductTrustCutoverStatusV1 status) noexcept {
  using Status = latticewake::sim::progression::d6::v1::product_trust::
      D6ProductTrustCutoverStatusV1;
  switch (status) {
    case Status::CutOver: return ARENA_RESULT_OK;
    case Status::AlreadyInD6: return ARENA_RESULT_D6_ALREADY_ACTIVE;
    case Status::Cancelled: return ARENA_RESULT_D6_CANCELLED;
    case Status::D5NotActive: return ARENA_RESULT_D6_D5_REQUIRED;
    case Status::D5ObjectiveIncomplete:
    case Status::CompletionProvenanceUnavailable:
      return ARENA_RESULT_D6_D5_OBJECTIVE_REQUIRED;
    case Status::AllocationFailure: return ARENA_RESULT_ALLOCATION_FAILURE;
    default: return ARENA_RESULT_D6_ADMISSION_REJECTED;
  }
}

[[nodiscard]] arena_result map_d6_persistence_status(
    latticewake::persistence::d6::v1::D6PersistenceStatusV1 status,
    bool exporting) noexcept {
  using Status = latticewake::persistence::d6::v1::D6PersistenceStatusV1;
  if ((exporting && status == Status::Encoded) ||
      (!exporting && status == Status::Decoded)) {
    return ARENA_RESULT_OK;
  }
  if (status == Status::AllocationFailure) return ARENA_RESULT_ALLOCATION_FAILURE;
  return exporting ? ARENA_RESULT_D6_PERSISTENCE_UNAVAILABLE
                   : ARENA_RESULT_D6_PERSISTENCE_REJECTED;
}

[[nodiscard]] arena_result map_d6_intent_result(
    latticewake::sim::progression::high_dimensions::HighDimensionIntentStatus status) noexcept {
  using Status = latticewake::sim::progression::high_dimensions::HighDimensionIntentStatus;
  return status == Status::Committed ? ARENA_RESULT_OK : ARENA_RESULT_D6_INTENT_REJECTED;
}

[[nodiscard]] arena_d6_admission_receipt_v1 make_d6_admission_receipt(
    std::uint32_t admission_kind,
    const latticewake::sim::progression::d6::v1::product_trust::
        D6ProductTrustCutoverReceiptV1& source,
    const latticewake::sim::progression::d6::v1::D6CampaignSnapshot& snapshot)
    noexcept {
  return {.struct_size = sizeof(arena_d6_admission_receipt_v1),
          .abi_version = ARENA_D6_ABI_VERSION_V1,
          .admission_kind = admission_kind,
          .committed = UINT32_C(1),
          .predecessor_campaign_hash = source.predecessor_campaign_hash,
          .predecessor_d5_image_digest = source.predecessor_d5_image_digest,
          .d6_canonical_hash = snapshot.canonical_hash,
          .proposal_digest = source.proposal_digest,
          .authority_head = source.authority_head,
          .sampled_tick = source.sampled_simulation_tick};
}

[[nodiscard]] arena_result validate_byte_output(
    std::uint8_t* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) noexcept {
  if (out_required_bytes == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  if (ranges_overlap(buffer, buffer_bytes, out_required_bytes,
                     sizeof(*out_required_bytes))) {
    return ARENA_RESULT_OUTPUT_OVERLAP;
  }
  if (buffer == nullptr && buffer_bytes != 0U) return ARENA_RESULT_INVALID_ARGUMENT;
  return ARENA_RESULT_OK;
}

[[nodiscard]] arena_result map_persistence_error(ArtifactError error,
                                                  bool replay) noexcept {
  switch (error) {
    case ArtifactError::None:
      return ARENA_RESULT_OK;
    case ArtifactError::AllocationFailure:
      return ARENA_RESULT_ALLOCATION_FAILURE;
    case ArtifactError::Oversize:
    case ArtifactError::LimitExceeded:
      return replay ? ARENA_RESULT_REPLAY_UNAVAILABLE
                    : ARENA_RESULT_PERSISTENCE_UNAVAILABLE;
    default:
      return ARENA_RESULT_PERSISTENCE_REJECTED;
  }
}

[[nodiscard]] arena_live_ghost_ai_tick_status_v6 map_live_ai_status(
    LiveD4GhostAiTickStatusV6 status) noexcept {
  switch (status) {
    case LiveD4GhostAiTickStatusV6::PolicyCommandCommitted:
      return ARENA_LIVE_GHOST_AI_POLICY_COMMAND_COMMITTED_V6;
    case LiveD4GhostAiTickStatusV6::FallbackCommandCommitted:
      return ARENA_LIVE_GHOST_AI_FALLBACK_COMMAND_COMMITTED_V6;
    case LiveD4GhostAiTickStatusV6::InvalidHandle:
      return ARENA_LIVE_GHOST_AI_INVALID_HANDLE_V6;
    case LiveD4GhostAiTickStatusV6::NotEnabled:
      return ARENA_LIVE_GHOST_AI_NOT_ENABLED_V6;
    case LiveD4GhostAiTickStatusV6::InvalidConfiguration:
      return ARENA_LIVE_GHOST_AI_INVALID_CONFIGURATION_V6;
    case LiveD4GhostAiTickStatusV6::CanonicalCopyUnavailable:
      return ARENA_LIVE_GHOST_AI_CANONICAL_COPY_UNAVAILABLE_V6;
    case LiveD4GhostAiTickStatusV6::StaleExpectedCanonicalHash:
      return ARENA_LIVE_GHOST_AI_STALE_EXPECTED_CANONICAL_HASH_V6;
    case LiveD4GhostAiTickStatusV6::CommandBatchFull:
      return ARENA_LIVE_GHOST_AI_COMMAND_BATCH_FULL_V6;
    case LiveD4GhostAiTickStatusV6::GhostIssuerConflict:
      return ARENA_LIVE_GHOST_AI_GHOST_ISSUER_CONFLICT_V6;
    case LiveD4GhostAiTickStatusV6::FallbackUnavailable:
      return ARENA_LIVE_GHOST_AI_FALLBACK_UNAVAILABLE_V6;
    case LiveD4GhostAiTickStatusV6::TickRejected:
      return ARENA_LIVE_GHOST_AI_TICK_REJECTED_V6;
  }
  return ARENA_LIVE_GHOST_AI_INVALID_CONFIGURATION_V6;
}

void write_live_ai_receipt(const LiveD4GhostAiTickReceiptV6& source,
                           arena_live_ghost_ai_tick_receipt_v6& destination) noexcept {
  arena_live_ghost_ai_tick_receipt_v6 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V6;
  result.status = map_live_ai_status(source.status);
  result.contract_version = source.contract_version;
  result.policy_identity = source.policy_identity;
  result.catalog_digest = source.catalog_digest;
  result.source_canonical_hash = source.source_canonical_hash;
  result.source_state_digest = source.source_state_digest;
  result.source_tick = source.source_tick;
  result.work_budget_units = source.work_budget_units;
  result.operations_examined = source.operations_examined;
  result.caller_command_count = source.caller_command_count;
  result.submitted_command_count = source.submitted_command_count;
  result.used_policy_command = source.used_policy_command ? 1U : 0U;
  result.used_wait_fallback = source.used_wait_fallback ? 1U : 0U;
  result.tick_committed = source.tick.committed ? 1U : 0U;
  result.tick_command_rejection = static_cast<arena_command_rejection_v1>(source.tick.rejection);
  result.tick_committed_tick = source.tick.committed_tick;
  result.tick_canonical_hash = source.tick.canonical_hash;
  result.tick_phase_count = static_cast<std::uint32_t>(source.tick.phase_count);
  for (std::size_t index = 0; index < source.tick.phase_count; ++index) {
    result.tick_phases[index] = static_cast<std::uint32_t>(source.tick.phases[index]);
  }
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] arena_result export_resumable_bytes(
    const Simulation& simulation, std::vector<std::byte>& encoded) noexcept {
  latticewake::sim::checkpoint::CanonicalBaseState base_state{};
  if (!simulation.export_base_state(base_state)) {
    return ARENA_RESULT_PERSISTENCE_UNAVAILABLE;
  }
  try {
    ResumableSave save{};
    if (base_state.d4.climate.enabled) {
      latticewake::sim::D4ResumableClimateSetupImage climate{};
      // The simulation owns this immutable setup image.  Do not reconstruct
      // it from a projection or from the current climate state alone.
      if (!simulation.export_d4_resumable_climate_setup(climate)) {
        return ARENA_RESULT_PERSISTENCE_UNAVAILABLE;
      }
      auto setup = std::make_shared<ResumableClimateSetup>();
      setup->manifest = climate.manifest;
      setup->evolution_contract_version = climate.evolution_contract_version;
      setup->manifest_digest = climate.manifest_digest;
      setup->input_digest = climate.input_digest;
      setup->output_digest = climate.output_digest;
      setup->universe_tick = climate.universe_tick;
      setup->deterministic_seed = climate.deterministic_seed;
      setup->scalar_cpu_fallback_complete =
          climate.scalar_cpu_fallback_complete;
      setup->emitted_event_count = climate.emitted_event_count;
      setup->emitted_events = climate.emitted_events;
      save.climate_setup = std::move(setup);
    }
    if (simulation.campaign_phase() ==
        latticewake::sim::progression::CampaignPhase::D5) {
      latticewake::sim::progression::CampaignStateImage campaign{};
      if (!simulation.export_campaign_state(campaign) ||
          campaign.phase != latticewake::sim::progression::CampaignPhase::D5 ||
          campaign.campaign_hash != simulation.canonical_hash()) {
        return ARENA_RESULT_PERSISTENCE_UNAVAILABLE;
      }
      save.source_schema =
          latticewake::persistence::ResumableSaveSourceSchema::CampaignStateV11;
      save.phase = latticewake::sim::progression::CampaignPhase::D5;
      save.base_state = campaign.d4_anchor;
      save.campaign_state = std::make_shared<
          latticewake::sim::progression::CampaignStateImage>(campaign);
    } else {
      save.base_state = base_state;
    }
    return map_persistence_error(
        latticewake::persistence::encode_resumable_save(save, encoded), false);
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  }
}

[[nodiscard]] arena_result export_replay_bytes(
    const Simulation& simulation, std::vector<std::byte>& encoded) noexcept {
  // An imported D5 campaign has no locally replayable D4 command prefix.
  // Export its self-contained continuation root directly instead of asking the
  // D4 checkpoint surface to manufacture one.
  if (simulation.campaign_phase() ==
      latticewake::sim::progression::CampaignPhase::D5) {
    try {
      latticewake::sim::D5ReplayTranscript transcript{};
      if (!simulation.export_d5_replay_transcript(transcript) ||
          !transcript.segment_anchor.has_value() ||
          transcript.intents.size() >
              latticewake::persistence::kMaximumReplayTicks ||
          transcript.final_canonical_hash != simulation.canonical_hash() ||
          transcript.segment_anchor->d4_anchor.d4.climate.enabled !=
              transcript.segment_climate_setup.has_value()) {
        // A locally cut-over campaign continues through the frozen D4
        // checkpoint path below, preserving its pre-segment replay bytes.
      } else {
        const auto& anchor = *transcript.segment_anchor;
        Replay replay{};
        replay.configuration = {
            .session_id = anchor.d4_anchor.configuration.session_id,
            .master_seed = anchor.d4_anchor.configuration.master_seed,
            .ruleset_generation = anchor.d4_anchor.configuration.ruleset_generation,
            .content_compatibility_generation =
                anchor.d4_anchor.configuration.content_compatibility_generation,
            .tick_pipeline_version = anchor.d4_anchor.configuration.tick_pipeline_version,
            .resident_profile = anchor.d4_anchor.configuration.resident_profile,
            .content_setup = anchor.d4_anchor.configuration.content_setup};
        std::shared_ptr<const latticewake::persistence::ResumableClimateSetup>
            climate_setup;
        if (transcript.segment_climate_setup.has_value()) {
          auto setup = std::make_shared<
              latticewake::persistence::ResumableClimateSetup>();
          const auto& source = *transcript.segment_climate_setup;
          setup->manifest = source.manifest;
          setup->evolution_contract_version = source.evolution_contract_version;
          setup->manifest_digest = source.manifest_digest;
          setup->input_digest = source.input_digest;
          setup->output_digest = source.output_digest;
          setup->universe_tick = source.universe_tick;
          setup->deterministic_seed = source.deterministic_seed;
          setup->scalar_cpu_fallback_complete =
              source.scalar_cpu_fallback_complete;
          setup->emitted_event_count = source.emitted_event_count;
          setup->emitted_events = source.emitted_events;
          climate_setup = std::move(setup);
        }
        replay.d5_segment_anchor = {
            .campaign = anchor,
            .climate_setup = std::move(climate_setup),
            .root_campaign_hash = anchor.campaign_hash};
        replay.d5_intents.reserve(transcript.intents.size());
        for (std::size_t index = 0; index < transcript.intents.size(); ++index) {
          const auto& source = transcript.intents[index];
          if (source.canonical_hash == 0U) return ARENA_RESULT_REPLAY_UNAVAILABLE;
          replay.d5_intents.push_back(
              {.sequence = static_cast<std::uint64_t>(index) + 1U,
               .intent = source.intent,
               .canonical_hash = source.canonical_hash});
        }
        replay.d5_final_checkpoint = {
            .intent_count = static_cast<std::uint64_t>(replay.d5_intents.size()),
            .canonical_hash = transcript.final_canonical_hash};
        return map_persistence_error(
            latticewake::persistence::encode_replay(replay, encoded), true);
      }
    } catch (const std::bad_alloc&) {
      return ARENA_RESULT_ALLOCATION_FAILURE;
    } catch (...) {
      return ARENA_RESULT_INTERNAL_FAILURE;
    }
  }
  latticewake::sim::SimulationCheckpoint checkpoint{};
  if (!simulation.export_checkpoint(checkpoint)) return ARENA_RESULT_REPLAY_UNAVAILABLE;
  try {
    Replay replay{};
    replay.configuration = checkpoint.configuration;
    replay.ticks.reserve(checkpoint.admitted_ticks.size());
    replay.checkpoints.reserve(checkpoint.admitted_ticks.size());
    Simulation verifier(checkpoint.configuration);
    for (const latticewake::sim::CheckpointTick& source : checkpoint.admitted_ticks) {
      ReplayTick tick{};
      tick.tick = source.tick;
      tick.commands.assign(source.commands.begin(),
                           source.commands.begin() + source.command_count);
      replay.ticks.push_back(std::move(tick));
      const auto receipt = verifier.advance_one_tick(replay.ticks.back().commands);
      if (!receipt.committed || receipt.committed_tick != source.tick) {
        return ARENA_RESULT_PERSISTENCE_REJECTED;
      }
      replay.checkpoints.push_back({.tick = source.tick,
                                    .canonical_hash = receipt.canonical_hash});
    }
    if (verifier.snapshot().canonical_hash != checkpoint.canonical_hash) {
      return ARENA_RESULT_PERSISTENCE_REJECTED;
    }
    if (simulation.campaign_phase() ==
        latticewake::sim::progression::CampaignPhase::D5) {
      latticewake::sim::D5ReplayTranscript transcript{};
      if (!simulation.export_d5_replay_transcript(transcript) ||
          transcript.intents.size() >
              latticewake::persistence::kMaximumReplayTicks - replay.ticks.size() ||
          transcript.final_canonical_hash != simulation.canonical_hash()) {
        return ARENA_RESULT_REPLAY_UNAVAILABLE;
      }
      if (transcript.segment_anchor.has_value()) {
        if (transcript.segment_anchor->d4_anchor.d4.climate.enabled !=
            transcript.segment_climate_setup.has_value()) {
          return ARENA_RESULT_REPLAY_UNAVAILABLE;
        }
        std::shared_ptr<const latticewake::persistence::ResumableClimateSetup>
            climate_setup;
        if (transcript.segment_climate_setup.has_value()) {
          auto setup = std::make_shared<
              latticewake::persistence::ResumableClimateSetup>();
          const auto& source = *transcript.segment_climate_setup;
          setup->manifest = source.manifest;
          setup->evolution_contract_version = source.evolution_contract_version;
          setup->manifest_digest = source.manifest_digest;
          setup->input_digest = source.input_digest;
          setup->output_digest = source.output_digest;
          setup->universe_tick = source.universe_tick;
          setup->deterministic_seed = source.deterministic_seed;
          setup->scalar_cpu_fallback_complete =
              source.scalar_cpu_fallback_complete;
          setup->emitted_event_count = source.emitted_event_count;
          setup->emitted_events = source.emitted_events;
          climate_setup = std::move(setup);
        }
        replay.d5_segment_anchor = {
            .campaign = *transcript.segment_anchor,
            .climate_setup = std::move(climate_setup),
            .root_campaign_hash = transcript.segment_anchor->campaign_hash};
      } else {
        replay.d5_cutover = transcript.cutover;
      }
      replay.d5_intents.reserve(transcript.intents.size());
      for (std::size_t index = 0; index < transcript.intents.size(); ++index) {
        const auto& source = transcript.intents[index];
        if (source.canonical_hash == 0U) return ARENA_RESULT_REPLAY_UNAVAILABLE;
        replay.d5_intents.push_back(
            {.sequence = static_cast<std::uint64_t>(index) + 1U,
             .intent = source.intent,
             .canonical_hash = source.canonical_hash});
      }
      replay.d5_final_checkpoint = {
          .intent_count = static_cast<std::uint64_t>(replay.d5_intents.size()),
          .canonical_hash = transcript.final_canonical_hash};
    }
    return map_persistence_error(latticewake::persistence::encode_replay(replay, encoded),
                                 true);
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

/* v3 has two output buffers and two required-size outputs. Check the complete
 * caller-declared ranges before writing either required size; unlike ordinary
 * capacity negotiation, an overlap is an all-output atomic rejection. */
[[nodiscard]] arena_result validate_render_outputs(
    std::uint8_t* rgba_buffer, std::uint32_t rgba_buffer_bytes,
    arena_d4_render_receipt_v3* receipt_buffer,
    std::uint32_t receipt_buffer_bytes,
    std::uint32_t* out_required_rgba_bytes,
    std::uint32_t* out_required_receipt_bytes) noexcept {
  if (out_required_rgba_bytes == nullptr || out_required_receipt_bytes == nullptr) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  constexpr std::size_t kRequiredBytes = sizeof(std::uint32_t);
  if (ranges_overlap(rgba_buffer, rgba_buffer_bytes, receipt_buffer,
                     receipt_buffer_bytes) ||
      ranges_overlap(rgba_buffer, rgba_buffer_bytes, out_required_rgba_bytes,
                     kRequiredBytes) ||
      ranges_overlap(rgba_buffer, rgba_buffer_bytes, out_required_receipt_bytes,
                     kRequiredBytes) ||
      ranges_overlap(receipt_buffer, receipt_buffer_bytes, out_required_rgba_bytes,
                     kRequiredBytes) ||
      ranges_overlap(receipt_buffer, receipt_buffer_bytes,
                     out_required_receipt_bytes, kRequiredBytes) ||
      ranges_overlap(out_required_rgba_bytes, kRequiredBytes,
                     out_required_receipt_bytes, kRequiredBytes)) {
    return ARENA_RESULT_OUTPUT_OVERLAP;
  }
  if ((rgba_buffer == nullptr && rgba_buffer_bytes != 0) ||
      (receipt_buffer == nullptr && receipt_buffer_bytes != 0)) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  if (rgba_buffer_bytes < ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3 ||
      receipt_buffer_bytes < sizeof(arena_d4_render_receipt_v3)) {
    *out_required_rgba_bytes = ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3;
    *out_required_receipt_bytes = sizeof(arena_d4_render_receipt_v3);
    return ARENA_RESULT_BUFFER_TOO_SMALL;
  }
  if (rgba_buffer == nullptr || receipt_buffer == nullptr) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  *out_required_rgba_bytes = ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3;
  *out_required_receipt_bytes = sizeof(arena_d4_render_receipt_v3);
  return ARENA_RESULT_OK;
}

[[nodiscard]] arena_result validate_render_request(
    const arena_d4_render_request_v3& request) noexcept {
  const arena_result layout = validate_version_and_size(
      request.abi_version, request.struct_size, ARENA_SIMULATION_ABI_VERSION_V3,
      sizeof(arena_d4_render_request_v3));
  if (layout != ARENA_RESULT_OK) return layout;
  if (request.width != ARENA_D4_RENDER_SAFE_WIDTH_V3 ||
      request.height != ARENA_D4_RENDER_SAFE_HEIGHT_V3 ||
      request.row_stride_bytes != ARENA_D4_RENDER_SAFE_ROW_BYTES_V3 ||
      request.camera_id == 0 || request.cancellation_requested > 1U ||
      request.reserved_must_be_zero[0] != 0 ||
      request.reserved_must_be_zero[1] != 0) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  std::uint16_t used_axes = 0;
  for (std::size_t index = 0; index < 3; ++index) {
    const std::uint8_t axis = request.camera_axes[index];
    if (axis >= 4 || (request.camera_signs[index] != -1 &&
                      request.camera_signs[index] != 1)) {
      return ARENA_RESULT_INVALID_ENUM;
    }
    const auto axis_bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
    if ((used_axes & axis_bit) != 0) return ARENA_RESULT_INVALID_ENUM;
    used_axes = static_cast<std::uint16_t>(used_axes | axis_bit);
  }
  return ARENA_RESULT_OK;
}

[[nodiscard]] latticewake::projection::OrderedFrame3V1 render_frame_from(
    const arena_d4_render_request_v3& request) noexcept {
  auto frame = latticewake::render::adapters::default_d4_slice_frame(
      request.camera_id, request.camera_revision);
  for (std::size_t index = 0; index < frame.axes.size(); ++index) {
    frame.axes[index].schema_axis = request.camera_axes[index];
    frame.axes[index].sign = request.camera_signs[index];
    // The D4 Safe environment owns the stable axis identities 1001..1004.
    // This value is a projection identity, never topology authority.
    frame.axes[index].axis_id = UINT64_C(1001) + request.camera_axes[index];
  }
  return frame;
}

[[nodiscard]] arena_result map_render_status(
    const latticewake::render::adapters::D4SliceRenderReceipt& receipt) noexcept {
  if (receipt.status == D4SliceAdapterStatus::Rendered) return ARENA_RESULT_OK;
  if (receipt.status == D4SliceAdapterStatus::SourceChanged) {
    return ARENA_RESULT_RENDER_SOURCE_CHANGED;
  }
  if (receipt.render_error == latticewake::render::core::CoreError::Cancelled) {
    return ARENA_RESULT_RENDER_CANCELLED;
  }
  return ARENA_RESULT_RENDER_REJECTED;
}

void write_render_receipt_v3(
    const latticewake::render::adapters::D4SliceRenderReceipt& source,
    arena_d4_render_receipt_v3& destination) noexcept {
  arena_d4_render_receipt_v3 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
  result.source_generation = source.source_generation;
  result.simulation_tick = source.simulation_tick;
  result.canonical_hash = source.canonical_hash;
  result.projection_hash = source.projection_hash;
  result.rgba_hash = source.rgba_hash;
  result.width = ARENA_D4_RENDER_SAFE_WIDTH_V3;
  result.height = ARENA_D4_RENDER_SAFE_HEIGHT_V3;
  result.row_stride_bytes = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3;
  result.segment_count = static_cast<std::uint32_t>(source.segment_count);
  result.actor_count = static_cast<std::uint32_t>(source.actor_count);
  result.portal_preview_count = static_cast<std::uint32_t>(source.portal_preview_count);
  result.draw_record_count = static_cast<std::uint32_t>(source.draw_record_count);
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] arena_result to_action(std::uint16_t value, ActionKind& output) noexcept {
  switch (value) {
    case ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1:
      output = ActionKind::MovePositiveAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V1:
      output = ActionKind::MoveNegativeAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_COMBAT_PROBE_V1:
      output = ActionKind::CombatProbe;
      return ARENA_RESULT_OK;
    default:
      return ARENA_RESULT_INVALID_ENUM;
  }
}

[[nodiscard]] arena_result to_action_v2(std::uint32_t value,
                                         ActionKind& output) noexcept {
  switch (value) {
    case ARENA_ACTION_MOVE_POSITIVE_AXIS0_V2:
      output = ActionKind::MovePositiveAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V2:
      output = ActionKind::MoveNegativeAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_Q_SPECTRAL_STRIKE_V2:
      output = ActionKind::CombatProbe;
      return ARENA_RESULT_OK;
    default:
      return ARENA_RESULT_INVALID_ENUM;
  }
}

[[nodiscard]] arena_result convert_command(const arena_command_v1& input,
                                           Command& output) noexcept {
  const arena_result layout = validate_version_and_size(input.abi_version, input.struct_size,
                                                        ARENA_SIMULATION_ABI_VERSION_V1,
                                                        sizeof(arena_command_v1));
  if (layout != ARENA_RESULT_OK) return layout;
  if (input.payload_size > ARENA_SIMULATION_MAX_PAYLOAD_BYTES_V1) {
    return ARENA_RESULT_INVALID_PAYLOAD;
  }
  if (input.tick_pipeline_version != latticewake::sim::kTickPipelineVersion) {
    return ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION;
  }
  ActionKind action{};
  const arena_result action_result = to_action(input.action_kind, action);
  if (action_result != ARENA_RESULT_OK) return action_result;

  output = Command{};
  output.session_id = input.session_id;
  output.target_tick = input.target_tick;
  output.issuer_id = input.issuer_id;
  output.issuer_sequence = input.issuer_sequence;
  output.kind = action;
  output.actor_id = input.actor_id;
  output.ruleset_generation = input.ruleset_generation;
  output.content_compatibility_generation = input.content_compatibility_generation;
  output.tick_pipeline_version = input.tick_pipeline_version;
  output.payload_size = static_cast<std::uint8_t>(input.payload_size);
  for (std::size_t index = 0; index < input.payload_size; ++index) {
    output.payload[index] = static_cast<std::byte>(input.payload[index]);
  }
  return ARENA_RESULT_OK;
}

[[nodiscard]] arena_result convert_command_v2(const arena_command_v2& input,
                                              Command& output) noexcept {
  const arena_result layout = validate_version_and_size(
      input.abi_version, input.struct_size, ARENA_SIMULATION_ABI_VERSION_V2,
      sizeof(arena_command_v2));
  if (layout != ARENA_RESULT_OK) return layout;
  if (input.tick_pipeline_version != latticewake::sim::kTickPipelineVersion) {
    return ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION;
  }
  ActionKind action{};
  const arena_result action_result = to_action_v2(input.action_kind, action);
  if (action_result != ARENA_RESULT_OK) return action_result;
  output = Command{};
  output.session_id = input.session_id;
  output.target_tick = input.target_tick;
  output.issuer_id = input.issuer_id;
  output.issuer_sequence = input.issuer_sequence;
  output.kind = action;
  output.actor_id = input.actor_id;
  output.ruleset_generation = input.ruleset_generation;
  output.content_compatibility_generation = input.content_compatibility_generation;
  output.tick_pipeline_version = input.tick_pipeline_version;
  return ARENA_RESULT_OK;
}

[[nodiscard]] std::uint32_t rejection_code(CommandRejection rejection) noexcept {
  return static_cast<std::uint32_t>(rejection);
}

[[nodiscard]] std::uint32_t phase_code(latticewake::sim::TickPhase phase) noexcept {
  return static_cast<std::uint32_t>(phase);
}

void write_receipt(const latticewake::sim::TickReceipt& source,
                   arena_tick_receipt_v1& destination) noexcept {
  arena_tick_receipt_v1 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
  result.committed = source.committed ? 1U : 0U;
  result.command_rejection = rejection_code(source.rejection);
  result.committed_tick = source.committed_tick;
  result.canonical_hash = source.canonical_hash;
  result.phase_count = static_cast<std::uint32_t>(source.phase_count);
  for (std::size_t index = 0; index < source.phase_count; ++index) {
    result.phases[index] = phase_code(source.phases[index]);
  }
  std::memcpy(&destination, &result, sizeof(result));
}

void write_snapshot(const latticewake::sim::ImmutableSnapshot& source,
                    arena_snapshot_v1& destination) noexcept {
  arena_snapshot_v1 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
  result.tick = source.tick;
  result.actor0_axis0 = source.actor0_axis0;
  result.canonical_hash = source.canonical_hash;
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] std::uint32_t d4_rejection_code(
    latticewake::sim::integration::D4Rejection rejection) noexcept {
  return static_cast<std::uint32_t>(rejection);
}

void write_receipt_v2(const latticewake::sim::TickReceipt& source,
                      arena_tick_receipt_v2& destination) noexcept {
  arena_tick_receipt_v2 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  result.committed = source.committed ? 1U : 0U;
  result.command_rejection = rejection_code(source.rejection);
  result.committed_tick = source.committed_tick;
  result.canonical_hash = source.canonical_hash;
  result.phase_count = static_cast<std::uint32_t>(source.phase_count);
  for (std::size_t index = 0; index < source.phase_count; ++index) {
    result.phases[index] = phase_code(source.phases[index]);
  }
  result.d4_rejection = d4_rejection_code(source.d4_rejection);
  std::memcpy(&destination, &result, sizeof(result));
}

void write_snapshot_v2(const latticewake::sim::ImmutableSnapshot& source,
                       arena_snapshot_v2& destination) noexcept {
  arena_snapshot_v2 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  result.tick = source.tick;
  result.canonical_hash = source.canonical_hash;
  result.dimension = source.dimension;
  result.player_phase = static_cast<std::uint32_t>(source.player_phase);
  for (std::size_t axis = 0; axis < source.player_axes.size(); ++axis) {
    result.player_axes[axis] = source.player_axes[axis];
    result.ghost_axes[axis] = source.ghost_axes[axis];
  }
  result.ghost_vitality_milliunits = source.ghost_vitality_milliunits;
  result.ghost_status_count = static_cast<std::uint32_t>(source.ghost_status_count);
  result.combat_event_count = static_cast<std::uint32_t>(source.combat_event_count);
  result.causal_event_count = static_cast<std::uint32_t>(source.causal_event_count);
  result.disclosure_flags = ARENA_D4_DISCLOSURE_ALL_CURRENT_V2;
  result.universe_ticks = source.universe_ticks;
  result.proper_subticks = source.proper_subticks;
  result.last_causal_observation_tick = source.last_causal_observation_tick;
  std::memcpy(&destination, &result, sizeof(result));
}

void write_projection_v2(const latticewake::sim::ImmutableSnapshot& source,
                         arena_d4_projection_v2& destination) noexcept {
  arena_d4_projection_v2 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  result.observation_tick = source.tick;
  result.canonical_hash = source.canonical_hash;
  result.dimension = source.dimension;
  result.visible_actor_count = 2;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    result.player_spatial_axes[axis] = source.player_axes[axis];
    result.ghost_spatial_axes[axis] = source.ghost_axes[axis];
  }
  result.player_hidden_axis = source.player_axes[3];
  result.ghost_hidden_axis = source.ghost_axes[3];
  result.disclosure_flags = ARENA_D4_DISCLOSURE_PLAYER_COORDINATES_V2 |
                            ARENA_D4_DISCLOSURE_GHOST_COORDINATES_V2;
  std::memcpy(&destination, &result, sizeof(result));
}

void write_preview_v2(const HandleRecord& record,
                      arena_d4_transition_preview_v2& destination) noexcept {
  const auto preview = record.simulation.preview_d4_transition();
  const auto snapshot = record.simulation.snapshot();
  arena_d4_transition_preview_v2 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
  result.session_id = record.session_id;
  result.observation_tick = preview.observation_tick;
  result.canonical_hash = snapshot.canonical_hash;
  result.seam_id = preview.seam_id;
  result.actor_state_head = preview.actor_state_head;
  result.expires_at_tick = preview.expires_at_tick;
  result.arrival_tick = preview.arrival_tick;
  for (std::size_t axis = 0; axis < preview.destination_axes.size(); ++axis) {
    result.destination_axes[axis] = preview.destination_axes[axis];
  }
  result.dimension = snapshot.dimension;
  result.player_phase = static_cast<std::uint32_t>(snapshot.player_phase);
  result.ready = preview.ready ? 1U : 0U;
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] bool same_preview(const arena_d4_transition_preview_v2& left,
                                const arena_d4_transition_preview_v2& right) noexcept {
  return left.struct_size == right.struct_size &&
         left.abi_version == right.abi_version &&
         left.session_id == right.session_id &&
         left.observation_tick == right.observation_tick &&
         left.canonical_hash == right.canonical_hash && left.seam_id == right.seam_id &&
         left.actor_state_head == right.actor_state_head &&
         left.expires_at_tick == right.expires_at_tick &&
         left.arrival_tick == right.arrival_tick &&
         left.dimension == right.dimension && left.player_phase == right.player_phase &&
         left.ready == right.ready && left.reserved_must_be_zero == 0 &&
         std::memcmp(left.destination_axes, right.destination_axes,
                     sizeof(left.destination_axes)) == 0;
}

constexpr std::uint64_t kD4ObservedOriginEdgeId = 10;
constexpr std::uint64_t kD4TopologyHead = 9001;
constexpr std::uint64_t kD4GhostUniverseGeneration = 1;
constexpr std::uint64_t kD4GhostSpawnSerial = 2;

[[nodiscard]] bool is_supported_v4_action(arena_action_kind_v4 action) noexcept {
  switch (action) {
    case ARENA_ACTION_MOVE_POSITIVE_AXIS0_V4:
    case ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V4:
    case ARENA_ACTION_WAIT_V4:
    case ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4:
    case ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4:
    case ARENA_ACTION_TARGETED_Q_STRIKE_V4:
    case ARENA_ACTION_ROUTE_PULSE_V4:
    case ARENA_ACTION_CAUSAL_BANDAGE_V4:
    case ARENA_ACTION_GUARD_OBJECTIVE_V4:
      return true;
    default:
      return false;
  }
}

[[nodiscard]] bool v4_action_needs_preview(arena_action_kind_v4 action) noexcept {
  return action == ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4 ||
         action == ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4 ||
         action == ARENA_ACTION_TARGETED_Q_STRIKE_V4 ||
         action == ARENA_ACTION_CAUSAL_BANDAGE_V4 ||
         action == ARENA_ACTION_GUARD_OBJECTIVE_V4;
}

/* This is the C-ABI's deliberately small observation adapter.  It runs only
 * while the registry mutex is held.  Values come from the resident D4
 * authority (or its immutable preview), are copied, and are re-derived at
 * submit.  No consumer-provided byte sequence is ever used as a Command
 * payload. */
void write_semantic_preview_v4(const HandleRecord& record,
                               arena_action_kind_v4 action,
                               arena_semantic_action_preview_v4& destination) noexcept {
  const auto snapshot = record.simulation.snapshot();
  arena_semantic_action_preview_v4 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V4;
  result.session_id = record.session_id;
  result.observation_tick = snapshot.tick;
  result.canonical_hash = snapshot.canonical_hash;
  result.action_kind = action;
  switch (action) {
    case ARENA_ACTION_MOVE_POSITIVE_AXIS0_V4:
    case ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V4:
    case ARENA_ACTION_WAIT_V4:
    case ARENA_ACTION_ROUTE_PULSE_V4:
      result.ready = 1;
      break;
    case ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4:
      /* The D4 slice exposes the sole origin-local ordinary edge. Its named
       * topology revision is checked again by the simulation at execution. */
      if (snapshot.player_phase ==
              latticewake::universe::ActorTransitState::Phase::AtNode &&
          snapshot.player_axes[0] == 0) {
        result.ready = 1;
        result.primary_id = kD4ObservedOriginEdgeId;
        result.secondary_id = kD4TopologyHead;
      }
      break;
    case ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4: {
      const auto seam = record.simulation.preview_d4_transition();
      result.observation_tick = seam.observation_tick;
      if (seam.ready) {
        result.ready = 1;
        result.primary_id = seam.receipt_id;
        result.secondary_id = kD4TopologyHead;
      }
      break;
    }
    case ARENA_ACTION_TARGETED_Q_STRIKE_V4:
    case ARENA_ACTION_CAUSAL_BANDAGE_V4:
      /* The current resident hostile's stable identity is a canonical fact;
       * we expose no roster handle, pointer, or mutable actor state. */
      if (snapshot.dimension == 4) {
        result.ready = 1;
        result.primary_id = kD4GhostUniverseGeneration;
        result.secondary_id = kD4GhostSpawnSerial;
      }
      break;
    case ARENA_ACTION_GUARD_OBJECTIVE_V4: {
      latticewake::sim::checkpoint::CanonicalBaseState copied{};
      if (record.simulation.export_base_state(copied) &&
          copied.d4.encounter.boss_phase ==
              static_cast<std::uint8_t>(latticewake::sim::integration::D4BossPhase::TelegraphVisible) &&
          copied.d4.encounter.telegraph_tick != 0 &&
          copied.d4.encounter.guard_tick == 0 &&
          copied.d4.encounter.objective_id != 0 &&
          copied.d4.encounter.objective_head != 0) {
        result.ready = 1;
        result.primary_id = copied.d4.encounter.objective_id;
        result.secondary_id = copied.d4.encounter.objective_head;
      }
      break;
    }
    default:
      break;
  }
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] bool same_semantic_preview_v4(
    const arena_semantic_action_preview_v4& left,
    const arena_semantic_action_preview_v4& right) noexcept {
  return left.struct_size == right.struct_size &&
         left.abi_version == right.abi_version &&
         left.session_id == right.session_id &&
         left.observation_tick == right.observation_tick &&
         left.canonical_hash == right.canonical_hash &&
         left.action_kind == right.action_kind && left.ready == right.ready &&
         left.primary_id == right.primary_id && left.secondary_id == right.secondary_id &&
         left.reserved_must_be_zero == 0 &&
         left.reserved_padding_must_be_zero == 0;
}

[[nodiscard]] arena_result encode_semantic_command_v4(
    const arena_semantic_command_v4& input,
    const arena_semantic_action_preview_v4* preview,
    Command& output) noexcept {
  const arena_result layout = validate_version_and_size(
      input.abi_version, input.struct_size, ARENA_SIMULATION_ABI_VERSION_V4,
      sizeof(input));
  if (layout != ARENA_RESULT_OK) return layout;
  if (!is_supported_v4_action(input.action_kind)) {
    return ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED;
  }
  if (input.tick_pipeline_version != latticewake::sim::kTickPipelineVersion) {
    return ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION;
  }
  if (v4_action_needs_preview(input.action_kind) != (preview != nullptr)) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  output = Command{};
  output.session_id = input.session_id;
  output.target_tick = input.target_tick;
  output.issuer_id = input.issuer_id;
  output.actor_id = input.actor_id;
  output.issuer_sequence = input.issuer_sequence;
  output.ruleset_generation = input.ruleset_generation;
  output.content_compatibility_generation = input.content_compatibility_generation;
  output.tick_pipeline_version = input.tick_pipeline_version;
  switch (input.action_kind) {
    case ARENA_ACTION_MOVE_POSITIVE_AXIS0_V4:
      output.kind = ActionKind::MovePositiveAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_MOVE_NEGATIVE_AXIS0_V4:
      output.kind = ActionKind::MoveNegativeAxis0;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_WAIT_V4:
      output.kind = ActionKind::Wait;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_ROUTE_PULSE_V4:
      output.kind = ActionKind::RoutePulse;
      return ARENA_RESULT_OK;
    case ARENA_ACTION_TRAVERSE_OBSERVED_EDGE_V4:
      output.kind = ActionKind::TraverseObservedEdge;
      latticewake::sim::encode_action_payload(
          output, {.edge_id = preview->primary_id,
                   .topology_head = preview->secondary_id});
      return ARENA_RESULT_OK;
    case ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4:
      output.kind = ActionKind::TransitionObservedSeam;
      latticewake::sim::encode_action_payload(
          output, {.seam_transition_receipt_id = preview->primary_id,
                   .topology_head = preview->secondary_id});
      return ARENA_RESULT_OK;
    case ARENA_ACTION_TARGETED_Q_STRIKE_V4:
      output.kind = ActionKind::TargetedQStrike;
      latticewake::sim::encode_action_payload(
          output, {.target_universe_generation = preview->primary_id,
                   .target_spawn_serial = preview->secondary_id});
      return ARENA_RESULT_OK;
    case ARENA_ACTION_CAUSAL_BANDAGE_V4:
      output.kind = ActionKind::CausalBandage;
      latticewake::sim::encode_action_payload(
          output, {.target_universe_generation = preview->primary_id,
                   .target_spawn_serial = preview->secondary_id});
      return ARENA_RESULT_OK;
    case ARENA_ACTION_GUARD_OBJECTIVE_V4:
      output.kind = ActionKind::GuardObjective;
      latticewake::sim::encode_action_payload(
          output, latticewake::sim::ObjectivePayload{
                      .objective_id = preview->primary_id,
                      .objective_head = preview->secondary_id});
      return ARENA_RESULT_OK;
    default:
      return ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED;
  }
}

[[nodiscard]] arena_simulation_handle make_handle(std::size_t slot_index,
                                                   std::uint32_t generation) noexcept {
  return (static_cast<arena_simulation_handle>(generation) <<
          ARENA_SIMULATION_HANDLE_GENERATION_SHIFT_V1) |
         static_cast<arena_simulation_handle>(slot_index + 1U);
}

[[nodiscard]] HandleSlot* lookup_slot(Registry& state,
                                      arena_simulation_handle handle) noexcept {
  const auto slot_identity = static_cast<std::uint32_t>(handle);
  const auto generation = static_cast<std::uint32_t>(
      handle >> ARENA_SIMULATION_HANDLE_GENERATION_SHIFT_V1);
  if (slot_identity == 0 || generation == 0 ||
      slot_identity > state.slots.size()) return nullptr;
  HandleSlot& slot = state.slots[slot_identity - 1U];
  if (slot.record == nullptr || slot.generation != generation) return nullptr;
  return &slot;
}

struct LiveD5CutoverEvidence final {
  universe_progression::MandatoryAxisPolicy policy{};
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};

/* PRODUCT-D5-ABI-001: this is the sole C-ABI composition point for the
 * product D5 worldgen witness. Its candidate/admission bytes never leave the
 * handle lock or cross a language boundary. */
[[nodiscard]] bool compose_live_d5_cutover_evidence(
    const HandleRecord& record, LiveD5CutoverEvidence& output) noexcept {
  /* Only the retained catalog which passed production bootstrap admission is
   * eligible. The bridge has no fixture fallback: normal v1-created handles
   * and manually published simulations fail closed until a product catalog is
   * installed through the existing native-owned bootstrap/AI admission path. */
  if (!record.live_d4_ai_enabled) return false;
  catalog::CanonicalBytes canonical{};
  latticewake::sim::checkpoint::CanonicalBaseState base{};
  if (catalog::encode_canonical(record.live_d4_ai_catalog, canonical) !=
          catalog::AdmissionStatus::Valid ||
      !record.simulation.export_base_state(base) ||
      base.configuration.content_setup.catalog_digest !=
          catalog::canonical_digest(canonical) ||
      base.configuration.content_setup.content_generation !=
          record.live_d4_ai_catalog.header.content_generation ||
      base.configuration.content_setup.canonical_bytes != canonical.size) {
    return false;
  }
  LiveD5CutoverEvidence candidate{};
  candidate.policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = candidate.policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  const worldgen::ProgressionProof proof{.d5_policy = &candidate.policy};
  if (worldgen::generate_world_candidate(request, record.live_d4_ai_catalog, proof,
                                         candidate.candidate) !=
          worldgen::WorldgenStatus::Valid ||
      worldgen::admit_world_candidate(candidate.candidate, record.live_d4_ai_catalog, proof,
                                      candidate.admission) !=
          worldgen::WorldgenStatus::Valid) {
    return false;
  }
  output = candidate;
  return true;
}

[[nodiscard]] arena_d5_cutover_status_v7 map_d5_cutover_status(
    progression::D4ToD5CutoverStatus status) noexcept {
  switch (status) {
    case progression::D4ToD5CutoverStatus::CutOver:
      return ARENA_D5_CUTOVER_CUT_OVER_V7;
    case progression::D4ToD5CutoverStatus::AlreadyInD5:
      return ARENA_D5_CUTOVER_ALREADY_IN_D5_V7;
    case progression::D4ToD5CutoverStatus::Cancelled:
      return ARENA_D5_CUTOVER_CANCELLED_V7;
    case progression::D4ToD5CutoverStatus::StaleCanonicalHash:
      return ARENA_D5_CUTOVER_STALE_CANONICAL_HASH_V7;
    case progression::D4ToD5CutoverStatus::InvalidCompletion:
      return ARENA_D5_CUTOVER_COMPLETION_REQUIRED_V7;
    default:
      return ARENA_D5_CUTOVER_REJECTED_V7;
  }
}

[[nodiscard]] arena_result map_d5_cutover_result(
    progression::D4ToD5CutoverStatus status) noexcept {
  switch (status) {
    case progression::D4ToD5CutoverStatus::CutOver:
    case progression::D4ToD5CutoverStatus::AlreadyInD5:
      return ARENA_RESULT_OK;
    case progression::D4ToD5CutoverStatus::Cancelled:
      return ARENA_RESULT_D5_CUTOVER_CANCELLED;
    case progression::D4ToD5CutoverStatus::StaleCanonicalHash:
      return ARENA_RESULT_D5_CUTOVER_STALE;
    case progression::D4ToD5CutoverStatus::InvalidCompletion:
      return ARENA_RESULT_D5_CUTOVER_COMPLETION_REQUIRED;
    default:
      return ARENA_RESULT_D5_CUTOVER_REJECTED;
  }
}

[[nodiscard]] arena_d5_intent_status_v7 map_d5_intent_status(
    progression::D5IntentStatus status) noexcept {
  switch (status) {
    case progression::D5IntentStatus::Committed: return ARENA_D5_INTENT_COMMITTED_V7;
    case progression::D5IntentStatus::NotInD5: return ARENA_D5_INTENT_NOT_IN_D5_V7;
    case progression::D5IntentStatus::ObjectiveComplete: return ARENA_D5_INTENT_OBJECTIVE_COMPLETE_V7;
    case progression::D5IntentStatus::StalePreview: return ARENA_D5_INTENT_STALE_PREVIEW_V7;
    case progression::D5IntentStatus::IllegalRoute: return ARENA_D5_INTENT_ILLEGAL_ROUTE_V7;
    case progression::D5IntentStatus::IllegalStep: return ARENA_D5_INTENT_ILLEGAL_STEP_V7;
    case progression::D5IntentStatus::IllegalTransit: return ARENA_D5_INTENT_ILLEGAL_TRANSIT_V7;
    case progression::D5IntentStatus::TransitNotDue: return ARENA_D5_INTENT_TRANSIT_NOT_DUE_V7;
    case progression::D5IntentStatus::ArithmeticOverflow: return ARENA_D5_INTENT_ARITHMETIC_OVERFLOW_V7;
  }
  return ARENA_D5_INTENT_ILLEGAL_TRANSIT_V7;
}

[[nodiscard]] arena_result map_d5_intent_result(
    progression::D5IntentStatus status) noexcept {
  switch (status) {
    case progression::D5IntentStatus::Committed: return ARENA_RESULT_OK;
    case progression::D5IntentStatus::NotInD5: return ARENA_RESULT_D5_NOT_ACTIVE;
    case progression::D5IntentStatus::StalePreview: return ARENA_RESULT_D5_PREVIEW_STALE;
    default: return ARENA_RESULT_D5_INTENT_REJECTED;
  }
}

[[nodiscard]] arena_d5_consequence_status_v1 map_d5_consequence_status(
    progression::D5ConsequenceStatus status) noexcept {
  switch (status) {
    case progression::D5ConsequenceStatus::Selected:
      return ARENA_D5_CONSEQUENCE_SELECTED_V1;
    case progression::D5ConsequenceStatus::StaleHead:
      return ARENA_D5_CONSEQUENCE_STALE_V1;
    case progression::D5ConsequenceStatus::MissingChoice:
      return ARENA_D5_CONSEQUENCE_MISSING_CHOICE_V1;
    case progression::D5ConsequenceStatus::UnknownChoice:
      return ARENA_D5_CONSEQUENCE_UNKNOWN_CHOICE_V1;
    case progression::D5ConsequenceStatus::DuplicateChoice:
      return ARENA_D5_CONSEQUENCE_DUPLICATE_CHOICE_V1;
    case progression::D5ConsequenceStatus::ConfrontationRequired:
      return ARENA_D5_CONSEQUENCE_CONFRONTATION_REQUIRED_V1;
    case progression::D5ConsequenceStatus::AllocationFailure:
      return ARENA_D5_CONSEQUENCE_ALLOCATION_FAILURE_V1;
    case progression::D5ConsequenceStatus::Derived:
    case progression::D5ConsequenceStatus::Imported:
    case progression::D5ConsequenceStatus::InvalidAnchor:
    case progression::D5ConsequenceStatus::InvalidContinuity:
    case progression::D5ConsequenceStatus::InvalidAdmission:
    case progression::D5ConsequenceStatus::InvalidState:
      return ARENA_D5_CONSEQUENCE_INVALID_V1;
  }
  return ARENA_D5_CONSEQUENCE_INVALID_V1;
}

[[nodiscard]] arena_d5_confrontation_status_v1 map_d5_deception_status(
    progression::D5DeceptionStatus status) noexcept {
  switch (status) {
    case progression::D5DeceptionStatus::Confronted:
      return ARENA_D5_CONFRONTATION_COMMITTED_V1;
    case progression::D5DeceptionStatus::StaleHead:
      return ARENA_D5_CONFRONTATION_STALE_V1;
    case progression::D5DeceptionStatus::DuplicateConfrontation:
      return ARENA_D5_CONFRONTATION_DUPLICATE_V1;
    case progression::D5DeceptionStatus::Derived:
    case progression::D5DeceptionStatus::Imported:
    case progression::D5DeceptionStatus::InvalidConsequence:
    case progression::D5DeceptionStatus::InvalidState:
      return ARENA_D5_CONFRONTATION_INVALID_V1;
  }
  return ARENA_D5_CONFRONTATION_INVALID_V1;
}

[[nodiscard]] bool write_d5_deception_v2(
    const progression::D5CampaignSnapshot& campaign,
    const progression::D5DeceptionState& source,
    const progression::D5ConsequenceState& consequence,
    arena_d5_deception_v2& output) noexcept {
  if (campaign.phase != progression::CampaignPhase::D5 ||
      campaign.d5.tick == std::numeric_limits<std::uint64_t>::max() ||
      source.available_evidence_count > source.evidence.size())
    return false;
  arena_d5_deception_v2 candidate{};
  auto& base = candidate.base;
  base.struct_size = sizeof(candidate);
  base.abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V2;
  base.source_generation = campaign.d5.tick + 1U;
  base.campaign_hash = campaign.campaign_hash;
  base.deception_digest = source.state_digest;
  base.evidence_chain_head = source.evidence_chain_head;
  base.continuity_digest = source.continuity_digest;
  base.truth_event_id = source.truth_event_id;
  base.confrontation_event_id = source.confrontation_event_id;
  base.deceiver_faction_content_id = source.deceiver_faction_content_id;
  base.harmed_faction_content_id = source.harmed_faction_content_id;
  base.harmed_actor_universe_generation =
      source.harmed_actor.universe_generation;
  base.harmed_actor_spawn_serial = source.harmed_actor.spawn_serial;
  base.phase = static_cast<std::uint32_t>(source.phase);
  base.mode = static_cast<std::uint32_t>(source.mode);
  base.available_evidence_count = source.available_evidence_count;
  base.player_belief_confidence_basis_points =
      source.player_belief_confidence_basis_points;
  base.deceiver_belief_confidence_basis_points =
      source.deceiver_belief_confidence_basis_points;
  base.harmed_belief_confidence_basis_points =
      source.harmed_belief_confidence_basis_points;
  base.presented_disclosed_fields = source.evidence[0].disclosed_fields;
  base.presented_concealed_fields = source.evidence[0].concealed_fields;
  base.presented_claim_evidence_id = source.evidence[0].evidence_id;
  base.revelation_evidence_id = source.evidence[1].evidence_id;
  base.causal_chain_head = source.evidence[1].causal_chain_head;

  const auto perspective = [](
      arena_d5_accountability_observer_v1 observer_kind,
      std::uint32_t known_fields, std::uint64_t primary_id,
      std::uint64_t secondary_id, std::int16_t trust, std::int16_t fear,
      std::int16_t obligation, std::int16_t grief, std::int16_t legitimacy,
      std::int16_t complicity, std::int16_t repair,
      std::uint16_t confidence_basis_points) noexcept {
    return arena_d5_accountability_perspective_v1{
        .observer_kind = observer_kind,
        .known_fields = known_fields,
        .observer_primary_id = primary_id,
        .observer_secondary_id = secondary_id,
        .trust = trust,
        .fear = fear,
        .obligation = obligation,
        .grief = grief,
        .legitimacy = legitimacy,
        .complicity = complicity,
        .repair = repair,
        .confidence_basis_points = confidence_basis_points};
  };

  // This is a disclosure derived from the canonical evidence and aftermath,
  // not a second social authority. Before confrontation, harmed observers are
  // absent rather than represented by zero-filled omniscient placeholders.
  candidate.perspectives[0] = perspective(
      ARENA_D5_ACCOUNTABILITY_PLAYER_V1,
      source.evidence[0].disclosed_fields, 0U, 0U, 0, 5, 10, 0, 0, 0, 0,
      source.player_belief_confidence_basis_points);
  candidate.perspectives[1] = perspective(
      ARENA_D5_ACCOUNTABILITY_DECEIVER_FACTION_V1,
      source.evidence[0].disclosed_fields | source.evidence[0].concealed_fields,
      source.deceiver_faction_content_id, 0U, 15, 0, -10, 0, 30, 0, 0,
      source.deceiver_belief_confidence_basis_points);
  candidate.perspective_count = 2U;

  if (source.phase == progression::D5RevelationPhase::Confronted) {
    candidate.perspectives[0] = perspective(
        ARENA_D5_ACCOUNTABILITY_PLAYER_V1,
        source.evidence[1].disclosed_fields, 0U, 0U, -20, 15, 45, 35, -10,
        35, 0, source.player_belief_confidence_basis_points);
    candidate.perspectives[2] = perspective(
        ARENA_D5_ACCOUNTABILITY_HARMED_FACTION_V1,
        source.evidence[1].disclosed_fields, source.harmed_faction_content_id,
        0U, -45, 25, 60, 70, -55, 70, 0,
        source.harmed_belief_confidence_basis_points);
    candidate.perspectives[3] = perspective(
        ARENA_D5_ACCOUNTABILITY_HARMED_ACTOR_V1,
        source.evidence[1].disclosed_fields,
        source.harmed_actor.universe_generation, source.harmed_actor.spawn_serial,
        -55, 35, 75, 85, -60, 80, 0,
        source.harmed_belief_confidence_basis_points);
    candidate.perspective_count = 4U;

    if (consequence.choice == progression::D5AftermathChoice::BindWitness) {
      candidate.perspectives[0] = perspective(
          ARENA_D5_ACCOUNTABILITY_PLAYER_V1,
          source.evidence[1].disclosed_fields, 0U, 0U, 5, 10, 50, 35, 20,
          25, 70, source.player_belief_confidence_basis_points);
      candidate.perspectives[1] = perspective(
          ARENA_D5_ACCOUNTABILITY_DECEIVER_FACTION_V1,
          source.evidence[0].disclosed_fields | source.evidence[0].concealed_fields,
          source.deceiver_faction_content_id, 0U, -25, 10, 20, 0, -40, 10,
          0, source.deceiver_belief_confidence_basis_points);
      candidate.perspectives[2] = perspective(
          ARENA_D5_ACCOUNTABILITY_HARMED_FACTION_V1,
          source.evidence[1].disclosed_fields, source.harmed_faction_content_id,
          0U, 30, 10, 25, 65, 35, 20, 65,
          source.harmed_belief_confidence_basis_points);
      candidate.perspectives[3] = perspective(
          ARENA_D5_ACCOUNTABILITY_HARMED_ACTOR_V1,
          source.evidence[1].disclosed_fields,
          source.harmed_actor.universe_generation,
          source.harmed_actor.spawn_serial, 20, 15, 30, 80, 25, 25, 70,
          source.harmed_belief_confidence_basis_points);
    } else if (consequence.choice == progression::D5AftermathChoice::SealWake) {
      candidate.perspectives[0] = perspective(
          ARENA_D5_ACCOUNTABILITY_PLAYER_V1,
          source.evidence[1].disclosed_fields, 0U, 0U, -30, 30, 80, 65, -35,
          85, 0, source.player_belief_confidence_basis_points);
      candidate.perspectives[1] = perspective(
          ARENA_D5_ACCOUNTABILITY_DECEIVER_FACTION_V1,
          source.evidence[0].disclosed_fields | source.evidence[0].concealed_fields,
          source.deceiver_faction_content_id, 0U, 40, 0, -20, 0, 45, 60,
          0, source.deceiver_belief_confidence_basis_points);
      candidate.perspectives[2] = perspective(
          ARENA_D5_ACCOUNTABILITY_HARMED_FACTION_V1,
          source.evidence[1].disclosed_fields, source.harmed_faction_content_id,
          0U, -80, 60, 90, 90, -85, 95, -20,
          source.harmed_belief_confidence_basis_points);
      candidate.perspectives[3] = perspective(
          ARENA_D5_ACCOUNTABILITY_HARMED_ACTOR_V1,
          source.evidence[1].disclosed_fields,
          source.harmed_actor.universe_generation,
          source.harmed_actor.spawn_serial, -90, 70, 100, 100, -90, 100,
          -25, source.harmed_belief_confidence_basis_points);
    }
  }
  output = candidate;
  return true;
}

[[nodiscard]] bool write_d5_deception_v1(
    const progression::D5CampaignSnapshot& campaign,
    const progression::D5DeceptionState& source,
    const progression::D5ConsequenceState& consequence,
    arena_d5_deception_v1& output) noexcept {
  arena_d5_deception_v2 extended{};
  if (!write_d5_deception_v2(campaign, source, consequence, extended))
    return false;
  arena_d5_deception_v1 candidate = extended.base;
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1;
  output = candidate;
  return true;
}

[[nodiscard]] bool write_d5_consequence_v1(
    const progression::D5CampaignSnapshot& campaign,
    const progression::D5ConsequenceState& source,
    arena_d5_consequence_v1& output) noexcept {
  if (campaign.phase != progression::CampaignPhase::D5 ||
      campaign.d5.tick == std::numeric_limits<std::uint64_t>::max() ||
      source.roster_count > UINT8_MAX || source.faction_count > UINT8_MAX ||
      source.scar_count > UINT8_MAX)
    return false;
  arena_d5_consequence_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1;
  candidate.source_generation = campaign.d5.tick + 1U;
  candidate.campaign_hash = campaign.campaign_hash;
  candidate.consequence_digest = source.state_digest;
  candidate.consequence_head = source.canonical_head;
  candidate.continuity_digest = source.continuity_digest;
  candidate.admitted_overlay_digest = source.admitted_overlay_digest;
  candidate.parent_d4_anchor_digest = source.parent_d4_anchor_digest;
  candidate.choice = static_cast<std::uint32_t>(source.choice);
  candidate.route_condition = static_cast<std::uint32_t>(source.route_condition);
  candidate.recovery_route_available = source.recovery_route_available ? 1U : 0U;
  candidate.roster_count = static_cast<std::uint8_t>(source.roster_count);
  candidate.faction_count = static_cast<std::uint8_t>(source.faction_count);
  candidate.scar_count = static_cast<std::uint8_t>(source.scar_count);
  if (source.choice != progression::D5AftermathChoice::Unresolved) {
    const std::size_t index =
        source.choice == progression::D5AftermathChoice::BindWitness
            ? 0U
            : source.roster_count - 1U;
    const auto& actor = source.roster[index];
    candidate.affected_actor_universe_generation =
        actor.identity.universe_generation;
    candidate.affected_actor_spawn_serial = actor.identity.spawn_serial;
    candidate.affected_actor_aftermath =
        static_cast<std::uint32_t>(actor.aftermath);
    const std::size_t faction_index =
        source.choice == progression::D5AftermathChoice::BindWitness
            ? 0U
            : source.faction_count - 1U;
    const auto& faction = source.factions[faction_index];
    candidate.affected_faction_aftermath =
        static_cast<std::uint32_t>(faction.aftermath);
    candidate.affected_faction_content_id = faction.content_id;
    candidate.affected_faction_source_content_head = faction.source_content_head;
    candidate.affected_faction_stewardship_delta = faction.stewardship_delta;
    const auto& scar = source.scars[source.scar_count - 1U];
    candidate.affected_scar_aftermath =
        static_cast<std::uint32_t>(scar.aftermath);
    candidate.affected_scar_event_id = scar.predecessor.id;
    candidate.affected_scar_node_id = scar.predecessor.node_id;
    candidate.affected_scar_observation_tick =
        scar.predecessor.observation_tick;
  }
  output = candidate;
  return true;
}

void write_d5_campaign_snapshot_v7(
    const progression::D5CampaignSnapshot& source,
    arena_d5_campaign_snapshot_v7& destination) noexcept {
  arena_d5_campaign_snapshot_v7 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  result.campaign_phase = static_cast<std::uint32_t>(source.phase);
  result.d5_active = source.d5.active ? 1U : 0U;
  result.objective_complete = source.d5.objective_complete ? 1U : 0U;
  result.transit_phase = static_cast<std::uint32_t>(source.d5.transit_phase);
  result.campaign_hash = source.campaign_hash;
  result.d4_anchor_digest = source.d4_anchor_digest;
  result.d4_completion_digest = source.d4_completion_digest;
  result.policy_digest = source.policy_digest;
  result.world_candidate_digest = source.worldgen_link.world_candidate_digest;
  result.world_admission_evidence_head =
      source.worldgen_link.world_admission_evidence_head;
  result.tick = source.d5.tick;
  result.canonical_head = source.d5.canonical_head;
  result.node_id = source.d5.node_id;
  for (std::size_t index = 0; index < 5U; ++index) result.axes[index] = source.d5.axes[index];
  result.energy = source.d5.energy;
  result.selected_route_id = source.d5.selected_route_id;
  result.next_route_step = source.d5.next_route_step;
  std::memcpy(&destination, &result, sizeof(result));
}

void write_d5_route_preview_v7(const progression::D5RoutePreview& source,
                               arena_d5_route_preview_v7& destination) noexcept {
  arena_d5_route_preview_v7 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  result.ready = source.ready ? 1U : 0U;
  result.required_hidden_axis = source.required_hidden_axis;
  result.route_id = source.route_id;
  result.authority_head = source.authority_head;
  result.start_node_id = source.start_node_id;
  result.objective_node_id = source.objective_node_id;
  result.energy_cost = source.metrics.energy_cost;
  result.transit_ticks = source.metrics.transit_ticks;
  result.cooldown_ticks = source.metrics.cooldown_ticks;
  result.maximum_risk_basis_points = source.metrics.maximum_risk_basis_points;
  result.ordinary_steps = source.metrics.ordinary_steps;
  result.added_axis_steps = source.metrics.added_axis_steps;
  std::memcpy(&destination, &result, sizeof(result));
}

void write_d5_route_previews_v7(
    const std::array<progression::D5RoutePreview,
                     progression::kD5RoutePreviewCount>& source,
    arena_d5_route_previews_v7& destination) noexcept {
  static_assert(progression::kD5RoutePreviewCount == ARENA_D5_ROUTE_PREVIEW_COUNT_V7);
  arena_d5_route_previews_v7 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  result.route_count = ARENA_D5_ROUTE_PREVIEW_COUNT_V7;
  for (std::size_t index = 0; index < source.size(); ++index)
    write_d5_route_preview_v7(source[index], result.routes[index]);
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] bool write_d5_route_step_preview_v7(
    const progression::CampaignStateImage& campaign,
    const progression::D5CampaignSnapshot& snapshot, std::uint64_t route_id,
    std::uint32_t step_index,
    arena_d5_route_step_preview_v7& destination) noexcept {
  arena_d5_route_step_preview_v7 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  result.step_index = step_index;
  result.route_id = route_id;

  if (campaign.phase != progression::CampaignPhase::D5 ||
      !campaign.d5.active || !snapshot.d5.active ||
      campaign.policy.policy_digest == 0U ||
      campaign.policy.policy_digest != snapshot.policy_digest ||
      campaign.d5.canonical_head == 0U ||
      campaign.d5.canonical_head != snapshot.d5.canonical_head ||
      campaign.d5.selected_route_id != route_id ||
      campaign.d5.next_route_step != step_index ||
      campaign.policy.node_count > campaign.policy.nodes.size()) {
    std::memcpy(&destination, &result, sizeof(result));
    return false;
  }

  const universe_progression::RouteWitness* route = nullptr;
  for (const auto& candidate : campaign.policy.routes) {
    if (candidate.route_id == route_id) {
      route = &candidate;
      break;
    }
  }
  if (route == nullptr || step_index >= route->step_count ||
      step_index >= route->steps.size()) {
    std::memcpy(&destination, &result, sizeof(result));
    return false;
  }
  const auto& step = route->steps[step_index];
  if (step.kind != universe_progression::RouteStepKind::OrdinaryEdge ||
      step.transition_id == 0U || step.from_node_id != snapshot.d5.node_id) {
    std::memcpy(&destination, &result, sizeof(result));
    return false;
  }

  const latticewake::universe::TopologyNode* target = nullptr;
  for (std::size_t index = 0; index < campaign.policy.node_count; ++index) {
    const auto& candidate = campaign.policy.nodes[index];
    if (candidate.id == step.to_node_id) {
      target = &candidate;
      break;
    }
  }
  if (target == nullptr) {
    std::memcpy(&destination, &result, sizeof(result));
    return false;
  }

  result.ready = 1U;
  result.step_kind = ARENA_D5_ROUTE_STEP_ORDINARY_EDGE_V7;
  result.required_hidden_axis = campaign.policy.added_axis_index;
  result.authority_head = campaign.d5.canonical_head;
  result.transition_id = step.transition_id;
  result.from_node_id = step.from_node_id;
  result.route_energy_cost = route->expected_metrics.energy_cost;
  result.route_transit_ticks = route->expected_metrics.transit_ticks;
  result.route_cooldown_ticks = route->expected_metrics.cooldown_ticks;
  result.route_maximum_risk_basis_points =
      route->expected_metrics.maximum_risk_basis_points;
  result.projection_disclosure_flags = campaign.policy.projection.disclosure_flags;
  if ((campaign.policy.projection.disclosure_flags &
       universe_progression::ProjectionCoordinateLabels) != 0U) {
    result.target_disclosed = 1U;
    result.target_node_id = target->id;
    for (std::size_t index = 0; index < 5U; ++index) {
      result.target_axes[index] = target->coordinate.axes[index];
    }
  }
  std::memcpy(&destination, &result, sizeof(result));
  return true;
}

void write_d5_seam_preview_v7(const progression::D5SeamPreview& source,
                              arena_d5_seam_preview_v7& destination) noexcept {
  arena_d5_seam_preview_v7 result{};
  result.struct_size = sizeof(result);
  result.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
  result.ready = source.ready ? 1U : 0U;
  result.transit_status = static_cast<std::uint32_t>(source.plan.status);
  result.route_id = source.route_id;
  result.authority_head = source.authority_head;
  result.seam_id = source.plan.seam_id;
  result.observation_tick = source.plan.request.observation_tick;
  result.arrival_tick = source.plan.arrival_tick;
  result.expires_at_tick = source.plan.expires_at_tick;
  result.remaining_energy = source.plan.remaining_energy;
  result.cooldown_until_tick = source.plan.cooldown_until_tick;
  for (std::size_t index = 0; index < 5U; ++index)
    result.destination_axes[index] = source.plan.destination.axes[index];
  result.return_policy = static_cast<std::uint32_t>(source.plan.return_policy);
  result.source_transit_phase =
      static_cast<std::uint32_t>(source.plan.source_state.phase);
  std::memcpy(&destination, &result, sizeof(result));
}

[[nodiscard]] bool same_d5_seam_preview_v7(
    const arena_d5_seam_preview_v7& left,
    const arena_d5_seam_preview_v7& right) noexcept {
  return std::memcmp(&left, &right, sizeof(left)) == 0;
}

[[nodiscard]] bool to_d5_intent_kind(arena_d5_intent_kind_v7 source,
                                      progression::D5IntentKind& destination) noexcept {
  switch (source) {
    case ARENA_D5_INTENT_SELECT_ROUTE_V7: destination = progression::D5IntentKind::SelectRoute; return true;
    case ARENA_D5_INTENT_TRAVERSE_ORDINARY_EDGE_V7: destination = progression::D5IntentKind::TraverseOrdinaryEdge; return true;
    case ARENA_D5_INTENT_COMMIT_SEAM_V7: destination = progression::D5IntentKind::CommitSeam; return true;
    case ARENA_D5_INTENT_SETTLE_TRANSIT_V7: destination = progression::D5IntentKind::SettleTransit; return true;
    default: return false;
  }
}

}  // namespace

namespace latticewake::interop {
arena_result publish_bootstrapped_simulation_v6(
    sim::Simulation&& simulation, arena_simulation_handle* out_handle) noexcept {
  try {
    if (out_handle == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;

    // The factory is responsible for producing a validated Simulation. Read
    // only its immutable protocol identity; climate-enabled live authorities
    // may intentionally be temporarily non-exportable while still valid.
    const std::uint64_t session_id = simulation.session_id();
    if (session_id == 0U) return ARENA_RESULT_INVALID_ARGUMENT;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (std::size_t index = 0; index < state.slots.size(); ++index) {
      HandleSlot& slot = state.slots[index];
      if (slot.record != nullptr || slot.retired) continue;
      // Allocation precedes the move. Thus capacity/allocation failure leaves
      // the factory's candidate untouched and never publishes a partial slot.
      auto candidate =
          std::make_unique<HandleRecord>(session_id, std::move(simulation));
      const arena_simulation_handle published = make_handle(index, slot.generation);
      slot.record = std::move(candidate);
      *out_handle = published;
      return ARENA_RESULT_OK;
    }
    return ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}
}  // namespace latticewake::interop

namespace latticewake::ai::runtime {
namespace {

[[nodiscard]] bool valid_live_ai_config(
    const LiveD4GhostAiConfigV6& config) noexcept {
  if (config.contract_version != kLiveD4GhostAiTickContractVersionV6 ||
      config.policy_identity != kLiveD4GhostAiPolicyIdentityV6 ||
      config.work_budget_units == 0U ||
      config.cancellation_poll_work_units == 0U ||
      (config.logical_worker_count != 1U &&
       config.logical_worker_count != 2U &&
       config.logical_worker_count != 4U) ||
      config.job_id == 0U || config.candidate_count == 0U ||
      config.candidate_count > hpc::kMaximumCandidates ||
      config.scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      config.scalar_fallback.generation == 0U) {
    return false;
  }
  bool scalar_present = false;
  for (std::size_t index = 0; index < config.candidate_count; ++index) {
    const auto candidate = config.candidates[index];
    if (candidate.generation == 0U) return false;
    scalar_present = scalar_present || candidate == config.scalar_fallback;
  }
  return scalar_present;
}

[[nodiscard]] std::uint64_t operation_count(
    const RuntimeOperationCounts& operations) noexcept {
  return operations.canonical_actor_slots_examined +
         operations.observation_records + operations.policy_records_examined +
         operations.command_replay_records_examined;
}

} // namespace

arena_result enable_live_d4_ghost_ai_v6(
    arena_simulation_handle handle, const content::catalog::Catalog& catalog,
    const LiveD4GhostAiConfigV6& config) noexcept {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (!valid_live_ai_config(config)) return ARENA_RESULT_INVALID_ARGUMENT;
    content::catalog::CanonicalBytes canonical{};
    if (content::catalog::encode_canonical(catalog, canonical) !=
        content::catalog::AdmissionStatus::Valid) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    const auto digest = content::catalog::canonical_digest(canonical);
    if (digest == 0U || (config.expected_catalog_digest != 0U &&
                        config.expected_catalog_digest != digest)) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    sim::checkpoint::CanonicalBaseState copied{};
    if (!slot->record->simulation.export_base_state(copied) ||
        catalog.header.content_generation !=
            copied.configuration.content_compatibility_generation ||
        catalog.header.dimension != 4U || catalog.entry_count == 0U) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    slot->record->live_d4_ai_catalog = catalog;
    slot->record->live_d4_ai_config = config;
    slot->record->live_d4_ai_catalog_digest = digest;
    slot->record->live_d4_ai_enabled = true;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

LiveD4GhostAiTickReceiptV6 advance_live_d4_ghost_ai_tick_v6(
    arena_simulation_handle handle,
    const LiveD4GhostAiTickRequestV6& request) noexcept {
  LiveD4GhostAiTickReceiptV6 result{};
  try {
    if (handle == 0U) {
      result.status = LiveD4GhostAiTickStatusV6::InvalidHandle;
      return result;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) {
      result.status = LiveD4GhostAiTickStatusV6::InvalidHandle;
      return result;
    }
    HandleRecord& record = *slot->record;
    if (!record.live_d4_ai_enabled) return result;
    const auto& config = record.live_d4_ai_config;
    result.policy_identity = config.policy_identity;
    result.catalog_digest = record.live_d4_ai_catalog_digest;
    result.work_budget_units = config.work_budget_units;
    result.caller_command_count = static_cast<std::uint32_t>(record.pending_count);
    if (!valid_live_ai_config(config)) {
      result.status = LiveD4GhostAiTickStatusV6::InvalidConfiguration;
      return result;
    }
    if (record.pending_count >= record.pending.size()) {
      result.status = LiveD4GhostAiTickStatusV6::CommandBatchFull;
      return result;
    }
    for (std::size_t index = 0; index < record.pending_count; ++index) {
      if (record.pending[index].issuer_id == 1U ||
          record.pending[index].actor_id == 1U) {
        result.status = LiveD4GhostAiTickStatusV6::GhostIssuerConflict;
        return result;
      }
    }
    sim::checkpoint::CanonicalBaseState copied{};
    if (!record.simulation.export_base_state(copied)) {
      result.status = LiveD4GhostAiTickStatusV6::CanonicalCopyUnavailable;
      return result;
    }
    result.source_canonical_hash = copied.canonical_hash;
    result.source_state_digest = copied.state_digest;
    result.source_tick = copied.canonical.tick;
    if (request.expected_canonical_hash != 0U &&
        request.expected_canonical_hash != copied.canonical_hash) {
      result.status = LiveD4GhostAiTickStatusV6::StaleExpectedCanonicalHash;
      return result;
    }

    RuntimeRequest policy_request{
        .identity = D4RuntimeIdentity::ResidentGhost,
        .deadline_universe_tick = copied.canonical.tick + 1U,
        .work_budget_units = config.work_budget_units,
        .cancel_after_work_units = config.cancel_after_work_units,
        .cancellation_poll_work_units = config.cancellation_poll_work_units,
        .logical_worker_count = config.logical_worker_count,
        .job_id = config.job_id,
        .job_submission_sequence = copied.canonical.tick + 1U,
        .candidates = config.candidates,
        .candidate_count = config.candidate_count,
        .scalar_fallback = config.scalar_fallback,
    };
    const auto identity = describe_d4_identity(
        copied, record.live_d4_ai_catalog, D4RuntimeIdentity::ResidentGhost);
    if (copied.d4.ghost.slot < copied.issuer_sequences.size() &&
        copied.issuer_sequences[copied.d4.ghost.slot] !=
            std::numeric_limits<std::uint64_t>::max()) {
      policy_request.actor_admission = {
          .canonical_hash = copied.canonical_hash,
          .actor = identity.resident_actor,
          .issuer_id = copied.d4.ghost.slot,
          .actor_id = copied.d4.ghost.slot,
          .next_issuer_sequence =
              copied.issuer_sequences[copied.d4.ghost.slot] + 1U,
          .admitted = identity.content_admitted && identity.resident,
      };
    }
    result.policy = decide_d4_command_candidate(
        copied, record.live_d4_ai_catalog, policy_request);
    result.operations_examined = operation_count(result.policy.operations);

    sim::Command ghost{};
    if (result.policy.status == RuntimeStatus::Ready &&
        result.policy.simulation_submission_ready) {
      ghost = result.policy.candidate;
      result.used_policy_command = true;
    } else {
      result.fallback = make_d4_wait_fallback(
          copied, record.live_d4_ai_catalog);
      if (!result.fallback.simulation_submission_ready) {
        result.status = LiveD4GhostAiTickStatusV6::FallbackUnavailable;
        return result;
      }
      ghost = result.fallback.command;
      result.used_wait_fallback = true;
    }

    std::array<sim::Command, sim::kMaximumCommandsPerTick> composed{};
    for (std::size_t index = 0; index < record.pending_count; ++index)
      composed[index] = record.pending[index];
    composed[record.pending_count] = ghost;
    result.submitted_command_count =
        static_cast<std::uint32_t>(record.pending_count + 1U);
    result.tick = record.simulation.advance_one_tick(
        std::span<const sim::Command>(composed.data(),
                                      record.pending_count + 1U));
    // Match the pre-existing advance contract: once canonical admission was
    // attempted, the handle consumes the entire pending caller batch.
    record.pending_count = 0;
    if (!result.tick.committed) {
      result.status = LiveD4GhostAiTickStatusV6::TickRejected;
      return result;
    }
    result.status = result.used_policy_command
                        ? LiveD4GhostAiTickStatusV6::PolicyCommandCommitted
                        : LiveD4GhostAiTickStatusV6::FallbackCommandCommitted;
    return result;
  } catch (...) {
    result.status = LiveD4GhostAiTickStatusV6::InvalidConfiguration;
    return result;
  }
}

} // namespace latticewake::ai::runtime

extern "C" uint32_t arena_simulation_abi_version(void) {
  return ARENA_SIMULATION_ABI_VERSION_V7;
}

extern "C" arena_result arena_simulation_get_capabilities(arena_capabilities_v1* buffer,
                                                            uint32_t buffer_bytes,
                                                            uint32_t* out_required) {
  try {
    const arena_result output = validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    arena_capabilities_v1 result{};
    result.struct_size = sizeof(result);
    result.abi_version = ARENA_SIMULATION_ABI_VERSION_V1;
    result.tick_rate_hz = ARENA_SIMULATION_TICK_RATE_HZ_V1;
    result.maximum_commands_per_tick = ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1;
    result.maximum_payload_bytes = ARENA_SIMULATION_MAX_PAYLOAD_BYTES_V1;
    result.phase_count = ARENA_SIMULATION_PHASE_COUNT_V1;
    result.supports_immutable_snapshots = 1;
    result.supports_caller_owned_buffers = 1;
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_create(const arena_simulation_config_v1* config,
                                                 arena_simulation_handle* out_handle) {
  try {
    if (config == nullptr || out_handle == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(config->abi_version, config->struct_size,
                                                          ARENA_SIMULATION_ABI_VERSION_V1,
                                                          sizeof(*config));
    if (layout != ARENA_RESULT_OK) return layout;
    if (config->reserved_must_be_zero != 0) return ARENA_RESULT_INVALID_ARGUMENT;
    if (config->tick_pipeline_version != latticewake::sim::kTickPipelineVersion) {
      return ARENA_RESULT_UNSUPPORTED_PIPELINE_VERSION;
    }

    const SimulationConfig native_config{
        .session_id = config->session_id,
        .master_seed = config->master_seed,
        .ruleset_generation = config->ruleset_generation,
        .content_compatibility_generation = config->content_compatibility_generation,
        .tick_pipeline_version = config->tick_pipeline_version,
    };
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (std::size_t index = 0; index < state.slots.size(); ++index) {
      HandleSlot& slot = state.slots[index];
      if (slot.record != nullptr || slot.retired) continue;
      slot.record = std::make_unique<HandleRecord>(native_config);
      *out_handle = make_handle(index, slot.generation);
      return ARENA_RESULT_OK;
    }
    return ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_destroy(arena_simulation_handle handle) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    slot->record.reset();
    if (slot->generation == std::numeric_limits<std::uint32_t>::max()) {
      slot->retired = true;
    } else {
      ++slot->generation;
    }
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_commands(arena_simulation_handle handle,
                                                           const arena_command_v1* commands,
                                                           uint32_t command_count) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (command_count > ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    if (command_count != 0 && commands == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;

    std::array<Command, latticewake::sim::kMaximumCommandsPerTick> converted{};
    for (std::size_t index = 0; index < command_count; ++index) {
      const arena_result conversion = convert_command(commands[index], converted[index]);
      if (conversion != ARENA_RESULT_OK) return conversion;
    }

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    if (record.pending_count + command_count > record.pending.size()) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    for (std::size_t index = 0; index < command_count; ++index) {
      record.pending[record.pending_count + index] = converted[index];
    }
    record.pending_count += command_count;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_advance_one_tick(arena_simulation_handle handle,
                                                            arena_tick_receipt_v1* buffer,
                                                            uint32_t buffer_bytes,
                                                            uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output = validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    const auto receipt = record.simulation.advance_one_tick(
        std::span<const Command>(record.pending.data(), record.pending_count));
    record.pending_count = 0;
    write_receipt(receipt, *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_snapshot(arena_simulation_handle handle,
                                                         arena_snapshot_v1* buffer,
                                                         uint32_t buffer_bytes,
                                                         uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output = validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_snapshot(slot->record->simulation.snapshot(), *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v2(
    arena_capabilities_v2* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    arena_capabilities_v2 result{};
    result.struct_size = sizeof(result);
    result.abi_version = ARENA_SIMULATION_ABI_VERSION_V2;
    result.maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
    result.maximum_operational_dimension = 4;
    result.feature_flags = ARENA_CAPABILITY_D4_SEMANTIC_ACTIONS_V2 |
                           ARENA_CAPABILITY_D4_TRANSITION_PREVIEW_V2 |
                           ARENA_CAPABILITY_D4_PROJECTION_V2 |
                           ARENA_CAPABILITY_D4_DISCLOSURE_SNAPSHOT_V2 |
                           ARENA_CAPABILITY_D4_SAFE_RGBA_RENDER_V3 |
                           ARENA_CAPABILITY_D4_RENDER_CAMERA_FRAME_V3 |
                           ARENA_CAPABILITY_D4_RENDER_ATOMIC_OUTPUT_V3;
    result.maximum_commands_per_tick = ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1;
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_commands_v2(
    arena_simulation_handle handle, const arena_command_v2* commands,
    uint32_t command_count) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (command_count > ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    if (command_count != 0 && commands == nullptr) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    std::array<Command, latticewake::sim::kMaximumCommandsPerTick> converted{};
    for (std::size_t index = 0; index < command_count; ++index) {
      const arena_result conversion = convert_command_v2(commands[index], converted[index]);
      if (conversion != ARENA_RESULT_OK) return conversion;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    if (record.pending_count + command_count > record.pending.size()) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    for (std::size_t index = 0; index < command_count; ++index) {
      record.pending[record.pending_count + index] = converted[index];
    }
    record.pending_count += command_count;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_acquire_d4_transition_preview_v2(
    arena_simulation_handle handle, arena_d4_transition_preview_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_preview_v2(*slot->record, *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_d4_transition_v2(
    arena_simulation_handle handle, const arena_command_v2* command,
    const arena_d4_transition_preview_v2* preview) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (command == nullptr || preview == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result command_layout = validate_version_and_size(
        command->abi_version, command->struct_size, ARENA_SIMULATION_ABI_VERSION_V2,
        sizeof(*command));
    if (command_layout != ARENA_RESULT_OK) return command_layout;
    const arena_result preview_layout = validate_version_and_size(
        preview->abi_version, preview->struct_size, ARENA_SIMULATION_ABI_VERSION_V2,
        sizeof(*preview));
    if (preview_layout != ARENA_RESULT_OK) return preview_layout;
    if (command->action_kind != ARENA_ACTION_D4_TRANSITION_V2 ||
        command->tick_pipeline_version != latticewake::sim::kTickPipelineVersion ||
        preview->reserved_must_be_zero != 0) {
      return command->action_kind != ARENA_ACTION_D4_TRANSITION_V2
                 ? ARENA_RESULT_INVALID_ENUM
                 : ARENA_RESULT_INVALID_ARGUMENT;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    if (command->session_id != record.session_id ||
        preview->session_id != record.session_id ||
        command->session_id != preview->session_id) {
      return ARENA_RESULT_D4_PREVIEW_WRONG_SESSION;
    }
    arena_d4_transition_preview_v2 expected{};
    write_preview_v2(record, expected);
    if (preview->canonical_hash != expected.canonical_hash ||
        preview->observation_tick != expected.observation_tick) {
      return ARENA_RESULT_D4_PREVIEW_STALE;
    }
    if (!expected.ready) return ARENA_RESULT_D4_PREVIEW_UNAVAILABLE;
    if (!same_preview(*preview, expected)) return ARENA_RESULT_D4_PREVIEW_TAMPERED;
    if (record.pending_count == record.pending.size()) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    Command native{};
    native.session_id = command->session_id;
    native.target_tick = command->target_tick;
    native.issuer_id = command->issuer_id;
    native.issuer_sequence = command->issuer_sequence;
    native.kind = ActionKind::MovePositiveAxis0;
    native.actor_id = command->actor_id;
    native.ruleset_generation = command->ruleset_generation;
    native.content_compatibility_generation = command->content_compatibility_generation;
    native.tick_pipeline_version = command->tick_pipeline_version;
    const auto native_preview = record.simulation.preview_d4_transition();
    if (!latticewake::sim::integration::write_transition_payload(native_preview, native)) {
      return ARENA_RESULT_D4_PREVIEW_UNAVAILABLE;
    }
    record.pending[record.pending_count++] = native;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_advance_one_tick_v2(
    arena_simulation_handle handle, arena_tick_receipt_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    const auto receipt = record.simulation.advance_one_tick(
        std::span<const Command>(record.pending.data(), record.pending_count));
    record.pending_count = 0;
    write_receipt_v2(receipt, *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_snapshot_v2(
    arena_simulation_handle handle, arena_snapshot_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_snapshot_v2(slot->record->simulation.snapshot(), *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d4_projection_v2(
    arena_simulation_handle handle, arena_d4_projection_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_projection_v2(slot->record->simulation.snapshot(), *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v3(
    arena_capabilities_v3* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    arena_capabilities_v3 result{};
    result.struct_size = sizeof(result);
    result.abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
    result.maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V3;
    result.maximum_operational_dimension = 4;
    result.feature_flags = ARENA_CAPABILITY_D4_SEMANTIC_ACTIONS_V2 |
                           ARENA_CAPABILITY_D4_TRANSITION_PREVIEW_V2 |
                           ARENA_CAPABILITY_D4_PROJECTION_V2 |
                           ARENA_CAPABILITY_D4_DISCLOSURE_SNAPSHOT_V2 |
                           ARENA_CAPABILITY_D4_SAFE_RGBA_RENDER_V3 |
                           ARENA_CAPABILITY_D4_RENDER_CAMERA_FRAME_V3 |
                           ARENA_CAPABILITY_D4_RENDER_ATOMIC_OUTPUT_V3;
    result.safe_width = ARENA_D4_RENDER_SAFE_WIDTH_V3;
    result.safe_height = ARENA_D4_RENDER_SAFE_HEIGHT_V3;
    result.safe_row_bytes = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3;
    result.safe_rgba_bytes = ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3;
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_render_d4_slice_v3(
    arena_simulation_handle handle, const arena_d4_render_request_v3* request,
    std::uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    arena_d4_render_receipt_v3* receipt_buffer, uint32_t receipt_buffer_bytes,
    uint32_t* out_required_rgba_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (request == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result request_result = validate_render_request(*request);
    if (request_result != ARENA_RESULT_OK) return request_result;
    const arena_result output_result = validate_render_outputs(
        rgba_buffer, rgba_buffer_bytes, receipt_buffer, receipt_buffer_bytes,
        out_required_rgba_bytes, out_required_receipt_bytes);
    if (output_result != ARENA_RESULT_OK) return output_result;
    if (request->cancellation_requested != 0) return ARENA_RESULT_RENDER_CANCELLED;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const latticewake::render::core::ImageTarget target{
        .rgba = rgba_buffer,
        .byte_length = ARENA_D4_RENDER_SAFE_RGBA_BYTES_V3,
        .row_stride = ARENA_D4_RENDER_SAFE_ROW_BYTES_V3,
        .width = ARENA_D4_RENDER_SAFE_WIDTH_V3,
        .height = ARENA_D4_RENDER_SAFE_HEIGHT_V3,
    };
    // registry mutex serializes ticks/imports/destroy with this source read.
    // The adapter holds no source/pixel pointer after it returns.
    const auto rendered = slot->record->d4_renderer.render(
        slot->record->simulation, render_frame_from(*request), target);
    const arena_result rendered_result = map_render_status(rendered);
    if (rendered_result != ARENA_RESULT_OK) return rendered_result;
    write_render_receipt_v3(rendered, *receipt_buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v4(
    arena_capabilities_v4* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    arena_capabilities_v4 result{};
    result.struct_size = sizeof(result);
    result.abi_version = ARENA_SIMULATION_ABI_VERSION_V4;
    result.maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V4;
    result.maximum_operational_dimension = 4;
    result.feature_flags = ARENA_CAPABILITY_D4_SEMANTIC_ACTIONS_V2 |
                           ARENA_CAPABILITY_D4_TRANSITION_PREVIEW_V2 |
                           ARENA_CAPABILITY_D4_PROJECTION_V2 |
                           ARENA_CAPABILITY_D4_DISCLOSURE_SNAPSHOT_V2 |
                           ARENA_CAPABILITY_D4_SAFE_RGBA_RENDER_V3 |
                           ARENA_CAPABILITY_D4_RENDER_CAMERA_FRAME_V3 |
                           ARENA_CAPABILITY_D4_RENDER_ATOMIC_OUTPUT_V3 |
                           ARENA_CAPABILITY_SEMANTIC_ACTIONS_V4 |
                           ARENA_CAPABILITY_SEMANTIC_PREVIEWS_V4 |
                           ARENA_CAPABILITY_SEMANTIC_CANCEL_V4;
    result.maximum_commands_per_tick = ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1;
    result.semantic_preview_bytes = sizeof(arena_semantic_action_preview_v4);
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_acquire_semantic_action_preview_v4(
    arena_simulation_handle handle, arena_action_kind_v4 action_kind,
    arena_semantic_action_preview_v4* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (!is_supported_v4_action(action_kind)) {
      return ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED;
    }
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_semantic_preview_v4(*slot->record, action_kind, *buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_semantic_action_v4(
    arena_simulation_handle handle, const arena_semantic_command_v4* command,
    const arena_semantic_action_preview_v4* preview_or_null) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (command == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result command_layout = validate_version_and_size(
        command->abi_version, command->struct_size, ARENA_SIMULATION_ABI_VERSION_V4,
        sizeof(*command));
    if (command_layout != ARENA_RESULT_OK) return command_layout;
    if (!is_supported_v4_action(command->action_kind)) {
      return ARENA_RESULT_SEMANTIC_ACTION_UNSUPPORTED;
    }
    if (v4_action_needs_preview(command->action_kind)) {
      if (preview_or_null == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
      const arena_result preview_layout = validate_version_and_size(
          preview_or_null->abi_version, preview_or_null->struct_size,
          ARENA_SIMULATION_ABI_VERSION_V4, sizeof(*preview_or_null));
      if (preview_layout != ARENA_RESULT_OK) return preview_layout;
      if (preview_or_null->reserved_must_be_zero != 0 ||
          preview_or_null->reserved_padding_must_be_zero != 0) {
        return ARENA_RESULT_INVALID_ARGUMENT;
      }
    } else if (preview_or_null != nullptr) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    if (command->session_id != record.session_id) {
      return ARENA_RESULT_SEMANTIC_PREVIEW_WRONG_SESSION;
    }
    arena_semantic_action_preview_v4 expected{};
    if (preview_or_null != nullptr) {
      if (preview_or_null->session_id != record.session_id) {
        return ARENA_RESULT_SEMANTIC_PREVIEW_WRONG_SESSION;
      }
      write_semantic_preview_v4(record, command->action_kind, expected);
      if (preview_or_null->canonical_hash != expected.canonical_hash ||
          preview_or_null->observation_tick != expected.observation_tick) {
        return ARENA_RESULT_SEMANTIC_PREVIEW_STALE;
      }
      if (expected.ready == 0) return ARENA_RESULT_SEMANTIC_PREVIEW_UNAVAILABLE;
      if (!same_semantic_preview_v4(*preview_or_null, expected)) {
        return ARENA_RESULT_SEMANTIC_PREVIEW_TAMPERED;
      }
    }
    if (record.pending_count == record.pending.size()) {
      return ARENA_RESULT_COMMAND_LIMIT_EXCEEDED;
    }
    Command native{};
    const arena_result encoding =
        encode_semantic_command_v4(*command, preview_or_null == nullptr ? nullptr : &expected,
                                   native);
    if (encoding != ARENA_RESULT_OK) return encoding;
    record.pending[record.pending_count++] = native;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_cancel_semantic_seam_preview_v4(
    arena_simulation_handle handle,
    const arena_semantic_action_preview_v4* preview) {
  try {
    if (handle == 0) return ARENA_RESULT_INVALID_HANDLE;
    if (preview == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(
        preview->abi_version, preview->struct_size, ARENA_SIMULATION_ABI_VERSION_V4,
        sizeof(*preview));
    if (layout != ARENA_RESULT_OK) return layout;
    if (preview->reserved_must_be_zero != 0 ||
        preview->reserved_padding_must_be_zero != 0) return ARENA_RESULT_INVALID_ARGUMENT;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    if (preview->session_id != record.session_id) {
      return ARENA_RESULT_SEMANTIC_PREVIEW_WRONG_SESSION;
    }
    if (preview->action_kind != ARENA_ACTION_TRANSITION_OBSERVED_SEAM_V4) {
      return ARENA_RESULT_INVALID_ENUM;
    }
    arena_semantic_action_preview_v4 expected{};
    write_semantic_preview_v4(record, preview->action_kind, expected);
    if (preview->canonical_hash != expected.canonical_hash ||
        preview->observation_tick != expected.observation_tick) {
      return ARENA_RESULT_SEMANTIC_PREVIEW_STALE;
    }
    if (expected.ready == 0) return ARENA_RESULT_SEMANTIC_PREVIEW_UNAVAILABLE;
    if (!same_semantic_preview_v4(*preview, expected)) {
      return ARENA_RESULT_SEMANTIC_PREVIEW_TAMPERED;
    }
    const auto native_preview = record.simulation.preview_d4_transition();
    return record.simulation.cancel_d4_transition(native_preview)
               ? ARENA_RESULT_OK
               : ARENA_RESULT_SEMANTIC_PREVIEW_UNAVAILABLE;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v5(
    arena_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    const arena_capabilities_v5 result{
        .struct_size = sizeof(result),
        .abi_version = ARENA_SIMULATION_ABI_VERSION_V5,
        .maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V5,
        .maximum_operational_dimension = 4,
        .feature_flags = ARENA_CAPABILITY_RESUMABLE_SAVE_EXPORT_V5 |
                         ARENA_CAPABILITY_RESUMABLE_SAVE_REPLACE_V5 |
                         ARENA_CAPABILITY_REPLAY_EXPORT_V5 |
                         ARENA_CAPABILITY_SCENE3D_RENDER_V5,
        .maximum_artifact_bytes = ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5,
        .maximum_replay_ticks = static_cast<std::uint32_t>(
            latticewake::persistence::kMaximumReplayTicks),
        .reserved_must_be_zero = 0,
        .reserved_padding_must_be_zero = 0,
    };
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_export_resumable_v5(
    arena_simulation_handle handle, std::uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output = validate_byte_output(
        byte_buffer, byte_buffer_bytes, out_required_bytes);
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    std::vector<std::byte> encoded;
    const arena_result encoded_result =
        export_resumable_bytes(slot->record->simulation, encoded);
    if (encoded_result != ARENA_RESULT_OK) return encoded_result;
    if (encoded.empty() || encoded.size() > ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5 ||
        encoded.size() > std::numeric_limits<std::uint32_t>::max()) {
      return ARENA_RESULT_PERSISTENCE_UNAVAILABLE;
    }
    const auto required = static_cast<std::uint32_t>(encoded.size());
    if (byte_buffer == nullptr || byte_buffer_bytes < required) {
      *out_required_bytes = required;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    std::memcpy(byte_buffer, encoded.data(), encoded.size());
    *out_required_bytes = required;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_replace_from_resumable_v5(
    arena_simulation_handle handle, const std::uint8_t* bytes,
    uint32_t byte_count, arena_simulation_restore_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (bytes == nullptr || byte_count == 0U ||
        byte_count > ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    if (ranges_overlap(bytes, byte_count, receipt_buffer, receipt_buffer_bytes) ||
        ranges_overlap(bytes, byte_count, out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    const arena_result output = validate_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (output != ARENA_RESULT_OK) return output;
    latticewake::persistence::ResumableSave save{};
    const auto decoded = latticewake::persistence::decode_resumable_save(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes),
                                   byte_count),
        save);
    const arena_result decoded_result = map_persistence_error(decoded, false);
    if (decoded_result != ARENA_RESULT_OK) return decoded_result;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    HandleRecord& record = *slot->record;
    // import_resumable_save delegates the complete identity, content, climate,
    // encounter, hash, and atomic base-state checks to Simulation. No pointer
    // in `save` or its decoded climate setup is retained after this call.
    const auto imported =
        latticewake::persistence::import_resumable_save(save, record.simulation);
    const arena_result imported_result = map_persistence_error(imported, false);
    if (imported_result != ARENA_RESULT_OK) return imported_result;
    record.pending_count = 0;
    const auto restored = record.simulation.snapshot();
    arena_simulation_restore_receipt_v5 receipt{};
    receipt.struct_size = sizeof(receipt);
    receipt.abi_version = ARENA_SIMULATION_ABI_VERSION_V5;
    receipt.artifact_kind = ARENA_PERSISTENCE_KIND_RESUMABLE_SAVE_V5;
    receipt.restored = 1U;
    receipt.tick = restored.tick;
    receipt.canonical_hash = restored.canonical_hash;
    receipt.artifact_bytes = byte_count;
    const auto last_sequence = save.base_state.issuer_sequences[0];
    receipt.next_issuer0_sequence =
        last_sequence == std::numeric_limits<std::uint64_t>::max()
            ? 0U : last_sequence + 1U;
    std::memcpy(receipt_buffer, &receipt, sizeof(receipt));
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_export_replay_v5(
    arena_simulation_handle handle, std::uint8_t* byte_buffer,
    uint32_t byte_buffer_bytes, uint32_t* out_required_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output = validate_byte_output(
        byte_buffer, byte_buffer_bytes, out_required_bytes);
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    std::vector<std::byte> encoded;
    const arena_result encoded_result =
        export_replay_bytes(slot->record->simulation, encoded);
    if (encoded_result != ARENA_RESULT_OK) return encoded_result;
    if (encoded.empty() || encoded.size() > ARENA_PERSISTENCE_MAX_ARTIFACT_BYTES_V5 ||
        encoded.size() > std::numeric_limits<std::uint32_t>::max()) {
      return ARENA_RESULT_REPLAY_UNAVAILABLE;
    }
    const auto required = static_cast<std::uint32_t>(encoded.size());
    if (byte_buffer == nullptr || byte_buffer_bytes < required) {
      *out_required_bytes = required;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    std::memcpy(byte_buffer, encoded.data(), encoded.size());
    *out_required_bytes = required;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_scene3d_capabilities_v5(
    arena_scene3d_capabilities_v5* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  // The sibling owns its packed layout, CPU resource envelope, and all
  // caller-buffer validation. This live-handle surface merely confirms the
  // projection source comes from the canonical Simulation route below.
  return arena_scene3d_get_capabilities_v5(buffer, buffer_bytes, out_required);
}

extern "C" arena_result arena_simulation_render_scene3d_v5(
    arena_simulation_handle handle, const arena_scene3d_render_request_v5* request,
    std::uint8_t* rgba_buffer, uint32_t rgba_buffer_bytes,
    arena_scene3d_render_receipt_v5* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_rgba_bytes,
    uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;

    arena_scene3d_session_handle_v5 scene_session = 0;
    const arena_result created = arena_scene3d_session_create_v5(&scene_session);
    if (created != ARENA_RESULT_OK) return created;

    // This frame is a fresh one-shot publication.  The adapter consumes the
    // immutable D4 projection snapshot while the canonical handle lock is
    // held, checks its exact tick+1 generation before/after construction, and
    // never derives geometry from a C ABI observation.
    latticewake::projection::ProjectionFrameV1 projection{};
    const auto selected_frame = latticewake::render::adapters::default_d4_slice_frame(
        request->camera_id, request->camera_revision);
    const auto publication = latticewake::render::adapters::build_d4_projection_frame_v1(
        slot->record->simulation, selected_frame, projection);
    arena_result result = ARENA_RESULT_RENDER_REJECTED;
    if (publication.status ==
        latticewake::render::adapters::D4ProjectionPublicationStatus::Cancelled) {
      result = ARENA_RESULT_RENDER_CANCELLED;
    } else if (publication.status ==
               latticewake::render::adapters::D4ProjectionPublicationStatus::SourceChanged ||
               publication.status ==
               latticewake::render::adapters::D4ProjectionPublicationStatus::ProjectionSnapshotUnavailable) {
      result = ARENA_RESULT_RENDER_SOURCE_CHANGED;
    } else if (publication.ok()) {
      result = latticewake::interop::scene3d_session_publish_projection_v5(
          scene_session, projection, publication.source_generation);
      if (result == ARENA_RESULT_OK) {
        result = arena_scene3d_session_render_v5(
            scene_session, request, rgba_buffer, rgba_buffer_bytes, receipt_buffer,
            receipt_buffer_bytes, out_required_rgba_bytes,
            out_required_receipt_bytes);
      }
    }
    const arena_result destroyed = arena_scene3d_session_destroy_v5(scene_session);
    return destroyed == ARENA_RESULT_OK ? result : ARENA_RESULT_INTERNAL_FAILURE;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v6(
    arena_capabilities_v6* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    const arena_capabilities_v6 result{
        .struct_size = sizeof(result),
        .abi_version = ARENA_SIMULATION_ABI_VERSION_V6,
        .maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V6,
        .maximum_operational_dimension = 4,
        .feature_flags = ARENA_CAPABILITY_RESUMABLE_SAVE_EXPORT_V5 |
                         ARENA_CAPABILITY_RESUMABLE_SAVE_REPLACE_V5 |
                         ARENA_CAPABILITY_REPLAY_EXPORT_V5 |
                         ARENA_CAPABILITY_SCENE3D_RENDER_V5 |
                         ARENA_CAPABILITY_LIVE_GHOST_AI_FIXED_TICK_V6,
        .maximum_commands_per_tick = ARENA_SIMULATION_MAX_COMMANDS_PER_TICK_V1,
        .maximum_tick_phase_count = ARENA_SIMULATION_PHASE_COUNT_V1,
        .maximum_work_budget_units = UINT64_MAX,
        .reserved_must_be_zero = 0,
        .reserved_padding_must_be_zero = 0,
    };
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_advance_live_ghost_ai_tick_v6(
    arena_simulation_handle handle,
    const arena_live_ghost_ai_tick_request_v6* request,
    arena_live_ghost_ai_tick_receipt_v6* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (request == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(
        request->abi_version, request->struct_size, ARENA_SIMULATION_ABI_VERSION_V6,
        sizeof(*request));
    if (layout != ARENA_RESULT_OK) return layout;
    const arena_result output = validate_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (output != ARENA_RESULT_OK) return output;

    // advance_live_d4_ghost_ai_tick_v6 owns the existing registry mutex. Do
    // not pre-lock or inspect HandleRecord here: that would deadlock and split
    // caller/ghost command admission from the authoritative fixed tick.
    const auto native = latticewake::ai::runtime::advance_live_d4_ghost_ai_tick_v6(
        handle, {.expected_canonical_hash = request->expected_canonical_hash});
    write_live_ai_receipt(native, *receipt_buffer);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_capabilities_v7(
    arena_capabilities_v7* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    const arena_capabilities_v7 result{
        .struct_size = sizeof(result),
        .abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
        .maximum_abi_version = ARENA_SIMULATION_ABI_VERSION_V7,
        .maximum_operational_dimension = 5U,
        .feature_flags = ARENA_CAPABILITY_D5_SAME_HANDLE_CUTOVER_V7 |
                         ARENA_CAPABILITY_D5_CAMPAIGN_SNAPSHOT_V7 |
                         ARENA_CAPABILITY_D5_BOUNDED_ROUTE_PREVIEWS_V7 |
                         ARENA_CAPABILITY_D5_SEAM_PREVIEW_V7 |
                         ARENA_CAPABILITY_D5_INTENTS_V7 |
                         ARENA_CAPABILITY_D5_ROUTE_STEP_PREVIEW_V7 |
                         ARENA_CAPABILITY_D5_PLURAL_ACCOUNTABILITY_V7,
        .route_preview_count = ARENA_D5_ROUTE_PREVIEW_COUNT_V7,
        .maximum_axes_per_campaign_snapshot = 5U,
        .maximum_seam_preview_bytes = sizeof(arena_d5_seam_preview_v7),
        .reserved_must_be_zero = 0U,
    };
    std::memcpy(buffer, &result, sizeof(result));
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_cut_over_to_d5_v7(
    arena_simulation_handle handle, const arena_d5_cutover_request_v7* request,
    arena_d5_cutover_receipt_v7* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U || request == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(
        request->abi_version, request->struct_size, ARENA_SIMULATION_ABI_VERSION_V7,
        sizeof(*request));
    if (layout != ARENA_RESULT_OK) return layout;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result output = validate_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (output != ARENA_RESULT_OK) return output;
    if (ranges_overlap(receipt_buffer, receipt_buffer_bytes, request,
                       sizeof(*request))) return ARENA_RESULT_OUTPUT_OVERLAP;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    Simulation& simulation = slot->record->simulation;
    const std::uint64_t source_hash = simulation.canonical_hash();
    progression::D4ToD5CutoverStatus status{};
    if (request->cancellation_requested != 0U) {
      status = simulation.cut_over_to_d5({
          .expected_d4_canonical_hash = request->expected_d4_canonical_hash,
          .cancellation_requested = true,
      });
    } else if (simulation.campaign_phase() == progression::CampaignPhase::D5) {
      status = progression::D4ToD5CutoverStatus::AlreadyInD5;
    } else if (request->expected_d4_canonical_hash != 0U &&
               request->expected_d4_canonical_hash != source_hash) {
      status = progression::D4ToD5CutoverStatus::StaleCanonicalHash;
    } else {
      progression::D4CompletionAttestation attestation{};
      const auto completion = simulation.issue_d4_completion_attestation(
          {.expected_canonical_hash = source_hash}, attestation);
      if (completion != progression::TrustedD4CompletionIssueStatus::Issued) {
        status = completion == progression::TrustedD4CompletionIssueStatus::Incomplete
                     ? progression::D4ToD5CutoverStatus::InvalidCompletion
                     : progression::D4ToD5CutoverStatus::SessionRejected;
      } else {
        LiveD5CutoverEvidence evidence{};
        if (!compose_live_d5_cutover_evidence(*slot->record, evidence)) {
          status = progression::D4ToD5CutoverStatus::InvalidWorldgenLink;
        } else {
          const auto projection = evidence.policy.projection;
          status = simulation.cut_over_to_d5({
              .expected_d4_canonical_hash = request->expected_d4_canonical_hash,
              .cancellation_requested = false,
              .world_candidate = &evidence.candidate,
              .world_admission = &evidence.admission,
              .projection = {.schema_id = projection.schema_id,
                             .hidden_axis_mask = projection.hidden_axis_mask,
                             .route_preview_capacity = projection.required_route_previews,
                             .disclosure_flags = projection.disclosure_flags},
          });
        }
      }
    }
    const auto snapshot = simulation.campaign_snapshot();
    arena_d5_cutover_receipt_v7 receipt{};
    receipt.struct_size = sizeof(receipt);
    receipt.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
    receipt.status = map_d5_cutover_status(status);
    receipt.campaign_phase = static_cast<std::uint32_t>(snapshot.phase);
    receipt.source_d4_canonical_hash = source_hash;
    receipt.campaign_hash = snapshot.campaign_hash;
    receipt.d4_anchor_digest = snapshot.d4_anchor_digest;
    receipt.d5_canonical_head = snapshot.d5.canonical_head;
    receipt.cutover_committed =
        status == progression::D4ToD5CutoverStatus::CutOver ? 1U : 0U;
    std::memcpy(receipt_buffer, &receipt, sizeof(receipt));
    return map_d5_cutover_result(status);
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_campaign_snapshot_v7(
    arena_simulation_handle handle, arena_d5_campaign_snapshot_v7* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    write_d5_campaign_snapshot_v7(slot->record->simulation.campaign_snapshot(), *buffer);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_consequence_v1(
    arena_simulation_handle handle, arena_d5_consequence_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (ranges_overlap(buffer, buffer_bytes, out_required,
                       out_required == nullptr ? 0U : sizeof(*out_required)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    const auto* source = slot->record->simulation.d5_consequence_state();
    if (source == nullptr) return ARENA_RESULT_D5_NOT_ACTIVE;
    arena_d5_consequence_v1 candidate{};
    if (!write_d5_consequence_v1(
            slot->record->simulation.campaign_snapshot(), *source, candidate))
      return ARENA_RESULT_INTERNAL_FAILURE;
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_deception_v1(
    arena_simulation_handle handle, arena_d5_deception_v1* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (ranges_overlap(buffer, buffer_bytes, out_required,
                       out_required == nullptr ? 0U : sizeof(*out_required)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    const auto* source = slot->record->simulation.d5_deception_state();
    const auto* consequence =
        slot->record->simulation.d5_consequence_state();
    if (source == nullptr || consequence == nullptr)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    arena_d5_deception_v1 candidate{};
    if (!write_d5_deception_v1(
            slot->record->simulation.campaign_snapshot(), *source,
            *consequence, candidate))
      return ARENA_RESULT_INTERNAL_FAILURE;
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_deception_v2(
    arena_simulation_handle handle, arena_d5_deception_v2* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (ranges_overlap(buffer, buffer_bytes, out_required,
                       out_required == nullptr ? 0U : sizeof(*out_required)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    const auto* source = slot->record->simulation.d5_deception_state();
    const auto* consequence =
        slot->record->simulation.d5_consequence_state();
    if (source == nullptr || consequence == nullptr)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    arena_d5_deception_v2 candidate{};
    if (!write_d5_deception_v2(
            slot->record->simulation.campaign_snapshot(), *source,
            *consequence, candidate))
      return ARENA_RESULT_INTERNAL_FAILURE;
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_confront_d5_deception_v1(
    arena_simulation_handle handle,
    const arena_d5_confrontation_request_v1* request,
    arena_d5_confrontation_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (request == nullptr || request->struct_size != sizeof(*request) ||
        request->abi_version != ARENA_D5_CONSEQUENCE_ABI_VERSION_V1)
      return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(request, sizeof(*request), receipt_buffer,
                       receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       out_required_receipt_bytes == nullptr
                           ? 0U
                           : sizeof(*out_required_receipt_bytes)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    auto& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    const auto status = simulation.confront_d5_deception(
        request->expected_campaign_hash, request->expected_evidence_chain_head);
    const auto* source = simulation.d5_deception_state();
    const auto* consequence = simulation.d5_consequence_state();
    arena_d5_deception_v1 deception{};
    if (source == nullptr || consequence == nullptr ||
        !write_d5_deception_v1(simulation.campaign_snapshot(), *source,
                               *consequence, deception))
      return ARENA_RESULT_INTERNAL_FAILURE;
    arena_d5_confrontation_receipt_v1 candidate{};
    candidate.struct_size = sizeof(candidate);
    candidate.abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1;
    candidate.status = map_d5_deception_status(status);
    candidate.committed =
        status == progression::D5DeceptionStatus::Confronted ? 1U : 0U;
    candidate.phase = static_cast<std::uint8_t>(deception.phase);
    candidate.available_evidence_count = deception.available_evidence_count;
    candidate.campaign_hash = deception.campaign_hash;
    candidate.deception_digest = deception.deception_digest;
    candidate.evidence_chain_head = deception.evidence_chain_head;
    candidate.truth_event_id = deception.truth_event_id;
    candidate.confrontation_event_id = deception.confrontation_event_id;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    *out_required_receipt_bytes = sizeof(candidate);
    return status == progression::D5DeceptionStatus::Confronted
               ? ARENA_RESULT_OK
               : ARENA_RESULT_D5_CONFRONTATION_REJECTED;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_choose_d5_aftermath_v1(
    arena_simulation_handle handle,
    const arena_d5_aftermath_request_v1* request,
    arena_d5_aftermath_receipt_v1* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (request == nullptr ||
        request->struct_size != sizeof(*request) ||
        request->abi_version != ARENA_D5_CONSEQUENCE_ABI_VERSION_V1 ||
        request->reserved_must_be_zero != 0U ||
        (request->choice != ARENA_D5_AFTERMATH_BIND_WITNESS_V1 &&
         request->choice != ARENA_D5_AFTERMATH_SEAL_WAKE_V1))
      return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(request, sizeof(*request), receipt_buffer,
                       receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       out_required_receipt_bytes == nullptr
                           ? 0U
                           : sizeof(*out_required_receipt_bytes)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    auto& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    const auto status = simulation.choose_d5_aftermath(
        static_cast<progression::D5AftermathChoice>(request->choice),
        request->expected_campaign_hash, request->expected_consequence_head);
    if (status == progression::D5ConsequenceStatus::AllocationFailure)
      return ARENA_RESULT_ALLOCATION_FAILURE;
    const auto* source = simulation.d5_consequence_state();
    arena_d5_consequence_v1 consequence{};
    if (source == nullptr ||
        !write_d5_consequence_v1(simulation.campaign_snapshot(), *source,
                                 consequence))
      return ARENA_RESULT_INTERNAL_FAILURE;
    arena_d5_aftermath_receipt_v1 candidate{};
    candidate.struct_size = sizeof(candidate);
    candidate.abi_version = ARENA_D5_CONSEQUENCE_ABI_VERSION_V1;
    candidate.status = map_d5_consequence_status(status);
    candidate.committed =
        status == progression::D5ConsequenceStatus::Selected ? 1U : 0U;
    candidate.choice = static_cast<std::uint8_t>(consequence.choice);
    candidate.route_condition =
        static_cast<std::uint8_t>(consequence.route_condition);
    candidate.recovery_route_available = consequence.recovery_route_available;
    candidate.campaign_hash = consequence.campaign_hash;
    candidate.consequence_digest = consequence.consequence_digest;
    candidate.consequence_head = consequence.consequence_head;
    candidate.affected_faction_content_id =
        consequence.affected_faction_content_id;
    candidate.affected_faction_stewardship_delta =
        consequence.affected_faction_stewardship_delta;
    candidate.affected_scar_event_id = consequence.affected_scar_event_id;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    *out_required_receipt_bytes = sizeof(candidate);
    return status == progression::D5ConsequenceStatus::Selected
               ? ARENA_RESULT_OK
               : ARENA_RESULT_D5_AFTERMATH_REJECTED;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_projection_v1(
    arena_simulation_handle handle, arena_d5_projection_v1* buffer,
    std::uint32_t buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    constexpr std::uint32_t kRequiredBytes = sizeof(arena_d5_projection_v1);
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (out_required_bytes == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(buffer, buffer_bytes, out_required_bytes,
                       sizeof(*out_required_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    if (buffer_bytes < kRequiredBytes) {
      *out_required_bytes = kRequiredBytes;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    if (buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;

    const auto campaign = slot->record->simulation.campaign_snapshot();
    latticewake::projection::D5CampaignProjectionSnapshotV1 semantic{};
    const auto status = latticewake::projection::build_d5_campaign_projection_v1(
        slot->record->simulation,
        {.expected_campaign_hash = campaign.campaign_hash,
         .expected_d5_authority_head = campaign.d5.canonical_head},
        semantic);
    switch (status) {
      case latticewake::projection::D5CampaignProjectionStatusV1::NotInD5:
        return ARENA_RESULT_D5_NOT_ACTIVE;
      case latticewake::projection::D5CampaignProjectionStatusV1::StaleCampaignHead:
      case latticewake::projection::D5CampaignProjectionStatusV1::StaleD5AuthorityHead:
      case latticewake::projection::D5CampaignProjectionStatusV1::SourceChanged:
        return ARENA_RESULT_D5_PREVIEW_STALE;
      case latticewake::projection::D5CampaignProjectionStatusV1::Published:
        break;
      default:
        return ARENA_RESULT_INTERNAL_FAILURE;
    }

    arena_d5_projection_v1 candidate{};
    const auto export_status =
        latticewake::interop::d5_projection::v1::export_projection(semantic, candidate);
    if (export_status != ARENA_RESULT_OK) {
      return ARENA_RESULT_INTERNAL_FAILURE;
    }
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required_bytes = kRequiredBytes;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_mixed_seven_semantic_v1(
    arena_simulation_handle handle, arena_mixed_seven_semantic_v1* buffer,
    std::uint32_t buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    constexpr std::uint32_t kRequiredBytes = sizeof(arena_mixed_seven_semantic_v1);
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (out_required_bytes == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(buffer, buffer_bytes, out_required_bytes,
                       sizeof(*out_required_bytes)))
      return ARENA_RESULT_OUTPUT_OVERLAP;
    if (buffer_bytes < kRequiredBytes) {
      *out_required_bytes = kRequiredBytes;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    if (buffer == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    latticewake::sim::tick::mixed_resident::MixedResidentSemanticSourceV1 source{};
    if (!slot->record->simulation.export_mixed_resident_semantic_v1(source))
      return ARENA_RESULT_MIXED_SEVEN_NOT_ACTIVE;
    arena_mixed_seven_semantic_v1 candidate{};
    const auto status = latticewake::interop::mixed_seven::v1::export_semantic(
        source, candidate);
    if (status != ARENA_RESULT_OK) return status;
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required_bytes = kRequiredBytes;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d5_route_previews_v7(
    arena_simulation_handle handle, arena_d5_route_previews_v7* buffer,
    uint32_t buffer_bytes, uint32_t* out_required) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    if (slot->record->simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    write_d5_route_previews_v7(slot->record->simulation.d5_route_previews(), *buffer);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_acquire_d5_route_step_preview_v7(
    arena_simulation_handle handle, std::uint64_t route_id,
    std::uint32_t step_index, arena_d5_route_step_preview_v7* buffer,
    std::uint32_t buffer_bytes, std::uint32_t* out_required) {
  try {
    if (handle == 0U || route_id == 0U) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    Simulation& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    progression::CampaignStateImage campaign{};
    if (!simulation.export_campaign_state(campaign))
      return ARENA_RESULT_D5_INTENT_REJECTED;
    const bool ready = write_d5_route_step_preview_v7(
        campaign, simulation.campaign_snapshot(), route_id, step_index, *buffer);
    return ready ? ARENA_RESULT_OK : ARENA_RESULT_D5_INTENT_REJECTED;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_acquire_d5_seam_preview_v7(
    arena_simulation_handle handle, uint64_t route_id,
    arena_d5_seam_preview_v7* buffer, uint32_t buffer_bytes,
    uint32_t* out_required) {
  try {
    if (handle == 0U || route_id == 0U) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result output =
        validate_output(buffer, buffer_bytes, out_required, sizeof(*buffer));
    if (output != ARENA_RESULT_OK) return output;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    if (slot->record->simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    const auto preview = slot->record->simulation.preview_d5_seam(route_id);
    write_d5_seam_preview_v7(preview, *buffer);
    return preview.ready ? ARENA_RESULT_OK : ARENA_RESULT_D5_INTENT_REJECTED;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_d5_intent_v7(
    arena_simulation_handle handle, const arena_d5_intent_v7* intent,
    const arena_d5_seam_preview_v7* preview_or_null,
    arena_d5_intent_receipt_v7* receipt_buffer,
    uint32_t receipt_buffer_bytes, uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U || intent == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(
        intent->abi_version, intent->struct_size, ARENA_SIMULATION_ABI_VERSION_V7,
        sizeof(*intent));
    if (layout != ARENA_RESULT_OK) return layout;
    if (intent->reserved_must_be_zero != 0U) return ARENA_RESULT_INVALID_ARGUMENT;
    progression::D5IntentKind native_kind{};
    if (!to_d5_intent_kind(intent->kind, native_kind)) return ARENA_RESULT_INVALID_ENUM;
    const bool requires_preview = native_kind == progression::D5IntentKind::CommitSeam;
    if (requires_preview != (preview_or_null != nullptr)) return ARENA_RESULT_INVALID_ARGUMENT;
    if (preview_or_null != nullptr) {
      const arena_result preview_layout = validate_version_and_size(
          preview_or_null->abi_version, preview_or_null->struct_size,
          ARENA_SIMULATION_ABI_VERSION_V7, sizeof(*preview_or_null));
      if (preview_layout != ARENA_RESULT_OK) return preview_layout;
    }
    const arena_result output = validate_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (output != ARENA_RESULT_OK) return output;
    if (ranges_overlap(receipt_buffer, receipt_buffer_bytes, intent, sizeof(*intent)) ||
        ranges_overlap(receipt_buffer, receipt_buffer_bytes, preview_or_null,
                       preview_or_null == nullptr ? 0U : sizeof(*preview_or_null)))
      return ARENA_RESULT_OUTPUT_OVERLAP;

    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    Simulation& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D5_NOT_ACTIVE;
    if (preview_or_null != nullptr) {
      arena_d5_seam_preview_v7 expected{};
      write_d5_seam_preview_v7(simulation.preview_d5_seam(intent->route_id), expected);
      if (preview_or_null->authority_head != expected.authority_head ||
          preview_or_null->observation_tick != expected.observation_tick) {
        return ARENA_RESULT_D5_PREVIEW_STALE;
      }
      if (expected.ready == 0U) return ARENA_RESULT_D5_INTENT_REJECTED;
      if (!same_d5_seam_preview_v7(*preview_or_null, expected))
        return ARENA_RESULT_D5_PREVIEW_TAMPERED;
    }
    const auto native = simulation.submit_d5_intent({
        .kind = native_kind,
        .route_id = intent->route_id,
        .transition_id = intent->transition_id,
        .authority_head = intent->authority_head,
        .target_tick = intent->target_tick,
    });
    arena_d5_intent_receipt_v7 receipt{};
    receipt.struct_size = sizeof(receipt);
    receipt.abi_version = ARENA_SIMULATION_ABI_VERSION_V7;
    receipt.status = map_d5_intent_status(native.status);
    receipt.committed = native.status == progression::D5IntentStatus::Committed ? 1U : 0U;
    receipt.canonical_head = native.canonical_head;
    receipt.committed_tick = native.committed_tick;
    receipt.campaign_hash = simulation.campaign_hash();
    std::memcpy(receipt_buffer, &receipt, sizeof(receipt));
    return map_d5_intent_result(native.status);
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_get_d6_capabilities_v1(
    arena_d6_capabilities_v1* buffer, std::uint32_t buffer_bytes,
    std::uint32_t* out_required_bytes) {
  try {
    const arena_result preflight = preflight_d6_fixed_output(
        buffer, buffer_bytes, out_required_bytes, sizeof(*buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    const arena_d6_capabilities_v1 candidate{
        .struct_size = sizeof(candidate),
        .abi_version = ARENA_D6_ABI_VERSION_V1,
        .feature_flags = ARENA_D6_PUBLIC_CAPABILITIES_ALL_V1,
        .dimension = ARENA_D6_DIMENSION_V1,
        .axis_count = ARENA_D6_AXIS_COUNT_V1,
        .route_count = ARENA_D6_ROUTE_COUNT_V1,
        .transcript_capacity = ARENA_D6_TRANSCRIPT_CAPACITY_V1,
        .maximum_wire_bytes = ARENA_D6_MAX_WIRE_BYTES_V1};
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required_bytes = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_cut_over_to_d6_v1(
    arena_simulation_handle handle, const arena_d6_cutover_request_v1* request,
    arena_d6_admission_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes,
    std::uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (request == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    const arena_result layout = validate_version_and_size(
        request->abi_version, request->struct_size, ARENA_D6_ABI_VERSION_V1,
        sizeof(*request));
    if (layout != ARENA_RESULT_OK) return layout;
    if (request->expected_d5_campaign_hash == 0U ||
        request->cancellation_requested > 1U ||
        request->reserved_must_be_zero != 0U) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    if (ranges_overlap(request, sizeof(*request), receipt_buffer,
                       receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    if (request->cancellation_requested != 0U) return ARENA_RESULT_D6_CANCELLED;
    Simulation& simulation = slot->record->simulation;
    if (simulation.campaign_phase() == progression::CampaignPhase::D6)
      return ARENA_RESULT_D6_ALREADY_ACTIVE;
    if (simulation.campaign_phase() != progression::CampaignPhase::D5)
      return ARENA_RESULT_D6_D5_REQUIRED;
    const auto predecessor = simulation.campaign_snapshot();
    if (!predecessor.d5.objective_complete)
      return ARENA_RESULT_D6_D5_OBJECTIVE_REQUIRED;
    if (predecessor.campaign_hash != request->expected_d5_campaign_hash)
      return ARENA_RESULT_D6_STALE;

    namespace product =
        latticewake::sim::progression::d6::v1::product_trust;
    product::D6ProductTrustCutoverReceiptV1 native_receipt{};
    const auto status = product::cut_over_to_d6_product_trust_v1(
        simulation,
        {.cancellation_requested = request->cancellation_requested != 0U,
         .cancel_after_work_units = 0U,
         .worker_count_hint = 1U},
        native_receipt);
    const arena_result result = map_d6_product_status(status);
    if (result != ARENA_RESULT_OK) return result;
    const auto snapshot = simulation.d6_campaign_snapshot();
    const auto candidate = make_d6_admission_receipt(
        ARENA_D6_ADMISSION_KIND_LIVE_V1, native_receipt, snapshot);
    slot->record->pending_count = 0U;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    *out_required_receipt_bytes = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_copy_d6_semantic_v1(
    arena_simulation_handle handle, arena_d6_semantic_v1* buffer,
    std::uint32_t buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        buffer, buffer_bytes, out_required_bytes, sizeof(*buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    const Simulation& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D6)
      return ARENA_RESULT_D6_NOT_ACTIVE;
    const auto campaign = simulation.d6_campaign_snapshot();
    const auto routes = simulation.d6_route_previews();
    const auto transition = simulation.d6_transition_preview();
    const auto projection = simulation.d6_projection_contract();
    latticewake::sim::progression::d6::v1::D6Transcript transcript{};
    if (!simulation.export_d6_transcript(transcript))
      return ARENA_RESULT_D6_ADMISSION_REJECTED;
    arena_d6_semantic_v1 candidate{};
    const auto mapped = latticewake::interop::d6::v1::export_semantic(
        {.campaign = &campaign,
         .routes = &routes,
         .transition_preview = &transition,
         .projection = &projection,
         .transcript = &transcript},
        candidate);
    if (mapped != ARENA_RESULT_OK) return ARENA_RESULT_D6_ADMISSION_REJECTED;
    std::memcpy(buffer, &candidate, sizeof(candidate));
    *out_required_bytes = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_submit_d6_intent_v1(
    arena_simulation_handle handle, const arena_d6_intent_v1* intent,
    arena_d6_intent_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes,
    std::uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (intent == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(intent, sizeof(*intent), receipt_buffer, receipt_buffer_bytes) ||
        ranges_overlap(intent, sizeof(*intent), out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    latticewake::sim::progression::high_dimensions::HighDimensionIntent native{};
    const arena_result imported =
        latticewake::interop::d6::intents::v1::import_intent(*intent, native);
    if (imported != ARENA_RESULT_OK) return imported;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    Simulation& simulation = slot->record->simulation;
    if (simulation.campaign_phase() != progression::CampaignPhase::D6)
      return ARENA_RESULT_D6_NOT_ACTIVE;
    const auto native_receipt = simulation.submit_d6_intent(native);
    arena_d6_intent_receipt_v1 candidate{};
    const arena_result exported =
        latticewake::interop::d6::intents::v1::export_receipt(native_receipt, candidate);
    if (exported != ARENA_RESULT_OK) return exported;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    *out_required_receipt_bytes = sizeof(candidate);
    return map_d6_intent_result(native_receipt.status);
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_export_d6_wire_v1(
    arena_simulation_handle handle, std::uint8_t* byte_buffer,
    std::uint32_t byte_buffer_bytes, std::uint32_t* out_required_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (out_required_bytes == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
    if (ranges_overlap(byte_buffer, byte_buffer_bytes, out_required_bytes,
                       sizeof(*out_required_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    if (byte_buffer == nullptr && byte_buffer_bytes != 0U)
      return ARENA_RESULT_INVALID_ARGUMENT;
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    if (slot->record->simulation.campaign_phase() != progression::CampaignPhase::D6)
      return ARENA_RESULT_D6_NOT_ACTIVE;
    latticewake::persistence::d6::v1::D6PersistencePackageV1 package{};
    const auto exported =
        latticewake::persistence::d6::v1::export_d6_persistence_package_v1(
            slot->record->simulation, package);
    const arena_result export_result = map_d6_persistence_status(exported, true);
    if (export_result != ARENA_RESULT_OK) return export_result;
    std::vector<std::byte> encoded{};
    const auto encoded_status =
        latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
            package, encoded);
    const arena_result encode_result = map_d6_persistence_status(encoded_status, true);
    if (encode_result != ARENA_RESULT_OK) return encode_result;
    if (encoded.empty() || encoded.size() > ARENA_D6_MAX_WIRE_BYTES_V1 ||
        encoded.size() > std::numeric_limits<std::uint32_t>::max()) {
      return ARENA_RESULT_D6_PERSISTENCE_UNAVAILABLE;
    }
    const auto required = static_cast<std::uint32_t>(encoded.size());
    if (byte_buffer == nullptr || byte_buffer_bytes < required) {
      *out_required_bytes = required;
      return ARENA_RESULT_BUFFER_TOO_SMALL;
    }
    std::memcpy(byte_buffer, encoded.data(), encoded.size());
    *out_required_bytes = required;
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}

extern "C" arena_result arena_simulation_import_d6_wire_v1(
    arena_simulation_handle handle, const std::uint8_t* bytes,
    std::uint32_t byte_count, const arena_d6_import_request_v1* request,
    arena_d6_admission_receipt_v1* receipt_buffer,
    std::uint32_t receipt_buffer_bytes,
    std::uint32_t* out_required_receipt_bytes) {
  try {
    if (handle == 0U) return ARENA_RESULT_INVALID_HANDLE;
    if (bytes == nullptr || request == nullptr || byte_count == 0U ||
        byte_count > ARENA_D6_MAX_WIRE_BYTES_V1) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    const arena_result layout = validate_version_and_size(
        request->abi_version, request->struct_size, ARENA_D6_ABI_VERSION_V1,
        sizeof(*request));
    if (layout != ARENA_RESULT_OK) return layout;
    if (request->cancellation_requested > 1U ||
        request->reserved_must_be_zero != 0U) {
      return ARENA_RESULT_INVALID_ARGUMENT;
    }
    if (ranges_overlap(bytes, byte_count, request, sizeof(*request)) ||
        ranges_overlap(bytes, byte_count, receipt_buffer, receipt_buffer_bytes) ||
        ranges_overlap(bytes, byte_count, out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes)) ||
        ranges_overlap(request, sizeof(*request), receipt_buffer,
                       receipt_buffer_bytes) ||
        ranges_overlap(request, sizeof(*request), out_required_receipt_bytes,
                       sizeof(*out_required_receipt_bytes))) {
      return ARENA_RESULT_OUTPUT_OVERLAP;
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    HandleSlot* slot = lookup_slot(state, handle);
    if (slot == nullptr) return ARENA_RESULT_INVALID_HANDLE;
    const arena_result preflight = preflight_d6_fixed_output(
        receipt_buffer, receipt_buffer_bytes, out_required_receipt_bytes,
        sizeof(*receipt_buffer));
    if (preflight != ARENA_RESULT_OK) return preflight;
    if (request->cancellation_requested != 0U) return ARENA_RESULT_D6_CANCELLED;
    if (slot->record->simulation.campaign_phase() == progression::CampaignPhase::D6)
      return ARENA_RESULT_D6_ALREADY_ACTIVE;
    latticewake::persistence::d6::v1::D6PersistencePackageV1 package{};
    const auto decoded =
        latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
            std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(bytes), byte_count),
            package);
    const arena_result decoded_result = map_d6_persistence_status(decoded, false);
    if (decoded_result != ARENA_RESULT_OK) return decoded_result;

    namespace product =
        latticewake::sim::progression::d6::v1::product_trust;
    product::D6ProductTrustCutoverReceiptV1 native_receipt{};
    const auto status = product::import_d6_product_trust_v1(
        slot->record->simulation, package,
        {.cancellation_requested = request->cancellation_requested != 0U,
         .cancel_after_work_units = 0U,
         .worker_count_hint = 1U},
        native_receipt);
    const arena_result result = map_d6_product_status(status);
    if (result != ARENA_RESULT_OK) return result;
    const auto snapshot = slot->record->simulation.d6_campaign_snapshot();
    const auto candidate = make_d6_admission_receipt(
        ARENA_D6_ADMISSION_KIND_COLD_V1, native_receipt, snapshot);
    slot->record->pending_count = 0U;
    std::memcpy(receipt_buffer, &candidate, sizeof(candidate));
    *out_required_receipt_bytes = sizeof(candidate);
    return ARENA_RESULT_OK;
  } catch (const std::bad_alloc&) {
    return ARENA_RESULT_ALLOCATION_FAILURE;
  } catch (...) {
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
}
