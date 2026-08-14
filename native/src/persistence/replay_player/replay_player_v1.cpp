#include "persistence/replay_player/replay_player_v1.hpp"

#include <new>
#include <optional>
#include <stdexcept>
#include <utility>

#include "universe/climate/climate_manifest.hpp"

namespace latticewake::persistence::replay_player {
namespace {

[[nodiscard]] bool replay_shape_is_valid(const Replay& replay) noexcept {
  if (replay.ticks.size() > kMaximumReplayTicks ||
      replay.checkpoints.size() != replay.ticks.size() ||
      replay.d5_intents.size() > kMaximumReplayTicks - replay.ticks.size() ||
      (replay.d5_cutover.has_value() && replay.d5_segment_anchor.has_value()) ||
      ((replay.d5_cutover.has_value() || replay.d5_segment_anchor.has_value()) !=
       replay.d5_final_checkpoint.has_value()) ||
      (replay.d5_segment_anchor.has_value() &&
       (!replay.ticks.empty() || !replay.checkpoints.empty() ||
        replay.mixed_seven_bootstrap.has_value())) ||
      (!replay.d5_cutover.has_value() && !replay.d5_segment_anchor.has_value() &&
       !replay.d5_intents.empty())) {
    return false;
  }
  const bool mixed_profile = replay.configuration.resident_profile ==
                             sim::D4ResidentProfile::MixedSeven;
  if ((mixed_profile && !replay.mixed_seven_bootstrap.has_value() &&
       !replay.d5_segment_anchor.has_value()) ||
      (!mixed_profile && replay.mixed_seven_bootstrap.has_value()) ||
      (replay.d5_segment_anchor.has_value() &&
       replay.mixed_seven_bootstrap.has_value())) return false;
  for (std::size_t index = 0; index < replay.ticks.size(); ++index) {
    const std::uint64_t expected_tick = static_cast<std::uint64_t>(index) + 1U;
    if (replay.ticks[index].tick != expected_tick ||
        replay.checkpoints[index].tick != expected_tick ||
        replay.ticks[index].commands.size() > sim::kMaximumCommandsPerTick) {
      return false;
    }
    for (const sim::Command& command : replay.ticks[index].commands) {
      if (command.target_tick != expected_tick) return false;
    }
  }
  for (std::size_t index = 0; index < replay.d5_intents.size(); ++index) {
    if (replay.d5_intents[index].sequence != index + 1U ||
        replay.d5_intents[index].canonical_hash == 0U) {
      return false;
    }
  }
  return !replay.d5_final_checkpoint.has_value() ||
         (replay.d5_final_checkpoint->intent_count == replay.d5_intents.size() &&
          replay.d5_final_checkpoint->canonical_hash != 0U);
}

[[nodiscard]] ArtifactError make_replay_simulation(
    const Replay& replay, std::unique_ptr<sim::Simulation>& output) noexcept {
  try {
    sim::SimulationConfig configuration = replay.configuration;
    std::optional<universe::climate::ClimateManifest> manifest;
    if (replay.d5_segment_anchor.has_value()) {
      const auto& anchor = *replay.d5_segment_anchor;
      if (anchor.campaign.d4_anchor.d4.climate.enabled !=
          static_cast<bool>(anchor.climate_setup)) {
        return ArtifactError::InvalidPayload;
      }
      configuration = {.session_id = anchor.campaign.d4_anchor.configuration.session_id,
                       .master_seed = anchor.campaign.d4_anchor.configuration.master_seed,
                       .ruleset_generation = anchor.campaign.d4_anchor.configuration.ruleset_generation,
                       .content_compatibility_generation =
                           anchor.campaign.d4_anchor.configuration.content_compatibility_generation,
                       .tick_pipeline_version = anchor.campaign.d4_anchor.configuration.tick_pipeline_version,
                       .resident_profile = anchor.campaign.d4_anchor.configuration.resident_profile,
                       .content_setup = anchor.campaign.d4_anchor.configuration.content_setup};
      if (anchor.climate_setup != nullptr) {
        if (anchor.climate_setup->emitted_event_count >
            anchor.climate_setup->emitted_events.size()) {
          return ArtifactError::LimitExceeded;
        }
        const auto built = universe::climate::make_climate_manifest(
            anchor.climate_setup->manifest);
        if (built.status != universe::climate::ManifestStatus::Valid ||
            !built.manifest.has_value()) return ArtifactError::InvalidPayload;
        manifest.emplace(*built.manifest);
        if (anchor.climate_setup->manifest_digest != manifest->canonical_digest)
          return ArtifactError::InvalidPayload;
        configuration.climate_setup = {
            .manifest = &*manifest,
            .proposal = {
                         .evolution_contract_version =
                             anchor.climate_setup->evolution_contract_version,
                         .manifest_digest = anchor.climate_setup->manifest_digest,
                         .input_digest = anchor.climate_setup->input_digest,
                         .output_digest = anchor.climate_setup->output_digest,
                         .universe_tick = anchor.climate_setup->universe_tick,
                         .deterministic_seed = anchor.climate_setup->deterministic_seed,
                         .scalar_cpu_fallback_complete =
                             anchor.climate_setup->scalar_cpu_fallback_complete,
                         .emitted_events = std::span(
                             anchor.climate_setup->emitted_events.data(),
                             anchor.climate_setup->emitted_event_count)}};
      }
    }
    auto candidate = std::make_unique<sim::Simulation>(configuration);
    if (replay.mixed_seven_bootstrap.has_value() &&
        candidate->import_mixed_seven_bootstrap(
            replay.mixed_seven_bootstrap->proposal,
            replay.mixed_seven_bootstrap->receipt) !=
            sim::MixedSevenBootstrapImportStatusV1::Imported) {
      return ArtifactError::CheckpointRejected;
    }
    output = std::move(candidate);
    return ArtifactError::None;
  } catch (const std::bad_alloc&) {
    return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) {
    return ArtifactError::LimitExceeded;
  }
}

[[nodiscard]] std::uint64_t declared_terminal_hash(const Replay& replay,
                                                    const sim::Simulation& simulation) noexcept {
  if (replay.d5_final_checkpoint.has_value()) {
    return replay.d5_final_checkpoint->canonical_hash;
  }
  if (!replay.checkpoints.empty()) return replay.checkpoints.back().canonical_hash;
  return simulation.canonical_hash();
}

[[nodiscard]] ReplayPlayerLoadReceiptV1 load_receipt(
    ReplayPlayerStatusV1 status, ArtifactError error = ArtifactError::None) noexcept {
  ReplayPlayerLoadReceiptV1 result{};
  result.status = status;
  result.artifact_error = error;
  return result;
}

[[nodiscard]] ReplayPlayerStepReceiptV1 step_receipt(
    ReplayPlayerStatusV1 status, ArtifactError error = ArtifactError::None) noexcept {
  ReplayPlayerStepReceiptV1 result{};
  result.status = status;
  result.artifact_error = error;
  return result;
}

}  // namespace

struct ReplayPlayerV1::Session final {
  explicit Session(Replay&& decoded) : replay(std::move(decoded)) {}

  Replay replay{};
  std::unique_ptr<sim::Simulation> simulation{};
  std::size_t d4_cursor = 0;
  std::size_t d5_cursor = 0;
  bool cutover_applied = false;
  bool failed = false;
  bool is_terminal = false;
  std::uint64_t terminal_hash = 0;
  std::size_t accepted_input_bytes = 0;
};

ReplayPlayerV1::ReplayPlayerV1() noexcept = default;
ReplayPlayerV1::~ReplayPlayerV1() = default;

ReplayPlayerLoadReceiptV1 ReplayPlayerV1::load(
    std::span<const std::byte> encoded, bool cancellation_requested) noexcept {
  if (cancellation_requested) return load_receipt(ReplayPlayerStatusV1::Cancelled);
  if (encoded.size() > kMaximumReplayPlayerInputBytesV1) {
    return load_receipt(ReplayPlayerStatusV1::LimitExceeded, ArtifactError::Oversize);
  }
  try {
    Replay replay{};
    const ArtifactError decoded = decode_replay(encoded, replay);
    if (decoded != ArtifactError::None) {
      ReplayPlayerLoadReceiptV1 result = load_receipt(
          decoded == ArtifactError::Oversize || decoded == ArtifactError::LimitExceeded
              ? ReplayPlayerStatusV1::LimitExceeded
              : decoded == ArtifactError::AllocationFailure
                    ? ReplayPlayerStatusV1::AllocationFailure
                    : ReplayPlayerStatusV1::DecodeRejected,
          decoded);
      return result;
    }
    if (!replay_shape_is_valid(replay)) {
      return load_receipt(ReplayPlayerStatusV1::ReplayRejected,
                          ArtifactError::InvalidPayload);
    }
    auto candidate = std::make_unique<Session>(std::move(replay));
    const ArtifactError initialized = make_replay_simulation(
        candidate->replay, candidate->simulation);
    if (initialized != ArtifactError::None) {
      return load_receipt(initialized == ArtifactError::AllocationFailure
                              ? ReplayPlayerStatusV1::AllocationFailure
                              : initialized == ArtifactError::LimitExceeded
                                    ? ReplayPlayerStatusV1::LimitExceeded
                                    : ReplayPlayerStatusV1::ReplayRejected,
                          initialized);
    }
    candidate->terminal_hash = declared_terminal_hash(candidate->replay,
                                                        *candidate->simulation);
    candidate->accepted_input_bytes = encoded.size();
    candidate->is_terminal = candidate->replay.ticks.empty() &&
        !candidate->replay.d5_cutover.has_value() &&
        !candidate->replay.d5_segment_anchor.has_value();
    if (candidate->is_terminal &&
        candidate->terminal_hash != candidate->simulation->canonical_hash()) {
      return load_receipt(ReplayPlayerStatusV1::ReplayDiverged,
                          ArtifactError::ReplayDiverged);
    }
    ReplayPlayerLoadReceiptV1 result = load_receipt(
        candidate->is_terminal ? ReplayPlayerStatusV1::Terminal
                               : ReplayPlayerStatusV1::Ready);
    result.d4_tick_count = candidate->replay.ticks.size();
    result.d5_intent_count = candidate->replay.d5_intents.size();
    result.terminal_canonical_hash = candidate->terminal_hash;
    result.accepted_input_bytes = candidate->accepted_input_bytes;
    // The session keeps decoded replay values only and deliberately does not
    // retain caller bytes. This is the decoder's declared upper bound, not an
    // allocator-overhead measurement.
    result.maximum_retained_replay_bytes = kMaximumDecodedRetainedBytes;
    session_ = std::move(candidate);
    return result;
  } catch (const std::bad_alloc&) {
    return load_receipt(ReplayPlayerStatusV1::AllocationFailure,
                        ArtifactError::AllocationFailure);
  } catch (const std::length_error&) {
    return load_receipt(ReplayPlayerStatusV1::LimitExceeded,
                        ArtifactError::LimitExceeded);
  } catch (...) {
    return load_receipt(ReplayPlayerStatusV1::ReplayRejected,
                        ArtifactError::InvalidPayload);
  }
}

ReplayPlayerLoadReceiptV1 ReplayPlayerV1::restart(
    bool cancellation_requested) noexcept {
  if (session_ == nullptr) return load_receipt(ReplayPlayerStatusV1::NotLoaded);
  if (cancellation_requested) return load_receipt(ReplayPlayerStatusV1::Cancelled);
  try {
    std::unique_ptr<sim::Simulation> candidate;
    const ArtifactError initialized = make_replay_simulation(
        session_->replay, candidate);
    if (initialized != ArtifactError::None) {
      return load_receipt(initialized == ArtifactError::AllocationFailure
                              ? ReplayPlayerStatusV1::AllocationFailure
                              : initialized == ArtifactError::LimitExceeded
                                    ? ReplayPlayerStatusV1::LimitExceeded
                                    : ReplayPlayerStatusV1::ReplayRejected,
                          initialized);
    }
    const bool terminal = session_->replay.ticks.empty() &&
        !session_->replay.d5_cutover.has_value() &&
        !session_->replay.d5_segment_anchor.has_value();
    if (terminal && candidate->canonical_hash() != session_->terminal_hash) {
      return load_receipt(ReplayPlayerStatusV1::ReplayDiverged,
                          ArtifactError::ReplayDiverged);
    }
    session_->simulation = std::move(candidate);
    session_->d4_cursor = 0;
    session_->d5_cursor = 0;
    session_->cutover_applied = false;
    session_->failed = false;
    session_->is_terminal = terminal;
    ReplayPlayerLoadReceiptV1 result = load_receipt(
        terminal ? ReplayPlayerStatusV1::Terminal : ReplayPlayerStatusV1::Ready);
    result.d4_tick_count = session_->replay.ticks.size();
    result.d5_intent_count = session_->replay.d5_intents.size();
    result.terminal_canonical_hash = session_->terminal_hash;
    result.accepted_input_bytes = session_->accepted_input_bytes;
    result.maximum_retained_replay_bytes = kMaximumDecodedRetainedBytes;
    return result;
  } catch (const std::bad_alloc&) {
    return load_receipt(ReplayPlayerStatusV1::AllocationFailure,
                        ArtifactError::AllocationFailure);
  } catch (...) {
    return load_receipt(ReplayPlayerStatusV1::ReplayRejected,
                        ArtifactError::InvalidPayload);
  }
}

ReplayPlayerStepReceiptV1 ReplayPlayerV1::advance(
    bool cancellation_requested) noexcept {
  if (session_ == nullptr) return step_receipt(ReplayPlayerStatusV1::NotLoaded);
  if (cancellation_requested) return step_receipt(ReplayPlayerStatusV1::Cancelled);
  if (session_->failed) return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                                            ArtifactError::InvalidPayload);
  if (session_->is_terminal) return step_receipt(ReplayPlayerStatusV1::Terminal);

  ReplayPlayerStepReceiptV1 result{};
  result.status = ReplayPlayerStatusV1::Advanced;
  try {
    if (session_->d4_cursor < session_->replay.ticks.size()) {
      const std::size_t index = session_->d4_cursor;
      const sim::TickReceipt tick = session_->simulation->advance_one_tick(
          session_->replay.ticks[index].commands);
      if (!tick.committed || tick.committed_tick != session_->replay.ticks[index].tick) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                            ArtifactError::InvalidPayload);
      }
      if (tick.canonical_hash != session_->replay.checkpoints[index].canonical_hash) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayDiverged,
                            ArtifactError::ReplayDiverged);
      }
      ++session_->d4_cursor;
      result.operation = ReplayPlayerOperationV1::D4Tick;
      result.operation_index = static_cast<std::uint64_t>(index) + 1U;
      result.canonical_hash = tick.canonical_hash;
    } else if (session_->replay.d5_cutover.has_value() && !session_->cutover_applied) {
      const auto cutover = session_->simulation->apply_d5_replay_cutover(
          *session_->replay.d5_cutover);
      if (cutover == sim::progression::D5ReplayCutoverStatus::AllocationFailure) {
        return step_receipt(ReplayPlayerStatusV1::AllocationFailure,
                            ArtifactError::AllocationFailure);
      }
      if (cutover != sim::progression::D5ReplayCutoverStatus::Applied) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                            ArtifactError::CheckpointRejected);
      }
      session_->cutover_applied = true;
      result.operation = ReplayPlayerOperationV1::D5Cutover;
      result.operation_index = static_cast<std::uint64_t>(session_->d4_cursor) + 1U;
      result.canonical_hash = session_->simulation->canonical_hash();
    } else if (session_->replay.d5_segment_anchor.has_value() &&
               !session_->cutover_applied) {
      const auto& anchor = *session_->replay.d5_segment_anchor;
      const auto imported = session_->simulation->import_campaign_state(
          anchor.campaign);
      if (imported == sim::progression::CampaignStateImportStatus::AllocationFailure) {
        return step_receipt(ReplayPlayerStatusV1::AllocationFailure,
                            ArtifactError::AllocationFailure);
      }
      if (imported != sim::progression::CampaignStateImportStatus::Imported ||
          session_->simulation->canonical_hash() != anchor.root_campaign_hash) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                            ArtifactError::CheckpointRejected);
      }
      session_->cutover_applied = true;
      result.operation = ReplayPlayerOperationV1::D5Cutover;
      result.operation_index = 1U;
      result.canonical_hash = session_->simulation->canonical_hash();
    } else if (session_->d5_cursor < session_->replay.d5_intents.size()) {
      const std::size_t index = session_->d5_cursor;
      const auto receipt = session_->simulation->submit_d5_intent(
          session_->replay.d5_intents[index].intent);
      if (receipt.status != sim::progression::D5IntentStatus::Committed) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                            ArtifactError::InvalidPayload);
      }
      const std::uint64_t canonical_hash = session_->simulation->canonical_hash();
      if (canonical_hash != session_->replay.d5_intents[index].canonical_hash) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayDiverged,
                            ArtifactError::ReplayDiverged);
      }
      ++session_->d5_cursor;
      result.operation = ReplayPlayerOperationV1::D5Intent;
      result.operation_index = static_cast<std::uint64_t>(index) + 1U;
      result.canonical_hash = canonical_hash;
    } else {
      session_->failed = true;
      return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                          ArtifactError::InvalidPayload);
    }

    const bool complete = session_->d4_cursor == session_->replay.ticks.size() &&
        ((!session_->replay.d5_cutover.has_value() &&
          !session_->replay.d5_segment_anchor.has_value()) ||
         (session_->cutover_applied &&
          session_->d5_cursor == session_->replay.d5_intents.size()));
    if (complete) {
      if (result.canonical_hash != session_->terminal_hash) {
        session_->failed = true;
        return step_receipt(ReplayPlayerStatusV1::ReplayDiverged,
                            ArtifactError::ReplayDiverged);
      }
      session_->is_terminal = true;
      result.status = ReplayPlayerStatusV1::Terminal;
      result.terminal = true;
    }
    result.snapshot = session_->simulation->snapshot();
    return result;
  } catch (const std::bad_alloc&) {
    return step_receipt(ReplayPlayerStatusV1::AllocationFailure,
                        ArtifactError::AllocationFailure);
  } catch (...) {
    session_->failed = true;
    return step_receipt(ReplayPlayerStatusV1::ReplayRejected,
                        ArtifactError::InvalidPayload);
  }
}

bool ReplayPlayerV1::copy_snapshot(sim::ImmutableSnapshot& output) const noexcept {
  if (session_ == nullptr || session_->simulation == nullptr) return false;
  const sim::ImmutableSnapshot candidate = session_->simulation->snapshot();
  output = candidate;
  return true;
}

bool ReplayPlayerV1::copy_d4_projection_snapshot_v1(
    sim::D4ProjectionSnapshotV1& output) const noexcept {
  return session_ != nullptr && session_->simulation != nullptr &&
      session_->simulation->export_d4_projection_snapshot_v1(output);
}

bool ReplayPlayerV1::loaded() const noexcept { return session_ != nullptr; }

bool ReplayPlayerV1::terminal() const noexcept {
  return session_ != nullptr && session_->is_terminal;
}

}  // namespace latticewake::persistence::replay_player
