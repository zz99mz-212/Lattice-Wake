#include "training/capture/d4_training_capture.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace latticewake::training::capture {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct D4IdentitySpec final {
  ai::runtime::D4RuntimeIdentity identity =
      ai::runtime::D4RuntimeIdentity::PlayerChampion;
  content::catalog::EntryCategory category =
      content::catalog::EntryCategory::Unknown;
  ai::policy::PolicyIdentity policy =
      ai::policy::PolicyIdentity::PathfinderRouteWarden;
  std::string_view content_id{};
};

constexpr std::array<D4IdentitySpec, 4> kD4IdentitySpecs{{
    {ai::runtime::D4RuntimeIdentity::PlayerChampion,
     content::catalog::EntryCategory::Champion,
     ai::policy::PolicyIdentity::PathfinderRouteWarden,
     "champion.pathfinder"},
    {ai::runtime::D4RuntimeIdentity::ResidentGhost,
     content::catalog::EntryCategory::Ghost,
     ai::policy::PolicyIdentity::TrailseekerEchoHunter,
     "ghost.counterfold"},
    {ai::runtime::D4RuntimeIdentity::EnemyChampion,
     content::catalog::EntryCategory::Champion,
     ai::policy::PolicyIdentity::VesperAnchorRival,
     "champion.enemy.prism-herald"},
    {ai::runtime::D4RuntimeIdentity::AnchorBoss,
     content::catalog::EntryCategory::Boss,
     ai::policy::PolicyIdentity::AnchorColossusGardenSentinel,
     "boss.counterfold.judge"},
}};

[[nodiscard]] constexpr const D4IdentitySpec *d4_identity_spec(
    ai::runtime::D4RuntimeIdentity identity) noexcept {
  for (const auto &spec : kD4IdentitySpecs) {
    if (spec.identity == identity) return &spec;
  }
  return nullptr;
}

[[nodiscard]] constexpr std::uint64_t canonical_content_identity(
    const sim::checkpoint::CanonicalBaseState &state,
    ai::runtime::D4RuntimeIdentity identity) noexcept {
  switch (identity) {
  case ai::runtime::D4RuntimeIdentity::PlayerChampion:
    return state.d4.encounter.player_champion_id;
  case ai::runtime::D4RuntimeIdentity::ResidentGhost:
    return state.d4.encounter.ghost_id;
  case ai::runtime::D4RuntimeIdentity::EnemyChampion:
    return state.d4.encounter.enemy_champion_id;
  case ai::runtime::D4RuntimeIdentity::AnchorBoss:
    return state.d4.encounter.boss_id;
  }
  return 0;
}

[[nodiscard]] std::uint64_t content_id_digest(
    std::string_view content_id) noexcept {
  std::uint64_t digest = kFnvOffset;
  for (const char value : content_id) {
    digest ^= static_cast<std::uint8_t>(value);
    digest *= kFnvPrime;
  }
  return digest;
}

// This is deliberately stricter than checking that the runtime receipt is
// self-consistent.  A receipt can be internally coherent while a policy enum,
// stale display/content name, and actor class have been relabeled together.
// Promotion binds the recomputed runtime descriptor to the admitted catalog,
// the canonical encounter identity, and the exact current training pin.
[[nodiscard]] bool admitted_runtime_identity(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog,
    const ai::runtime::D4RuntimeIdentityDescriptor &descriptor) noexcept {
  const auto *spec = d4_identity_spec(descriptor.identity);
  if (spec == nullptr || descriptor.policy != spec->policy ||
      descriptor.category != spec->category ||
      descriptor.content_id != spec->content_id ||
      descriptor.canonical_content_identity == 0U ||
      descriptor.canonical_content_identity !=
          canonical_content_identity(state, descriptor.identity) ||
      !descriptor.content_admitted || !descriptor.resident) {
    return false;
  }
  const auto *entry = content::catalog::find(catalog, spec->category,
                                             spec->content_id);
  constexpr auto required =
      content::catalog::Semantic::BoundedAiAndFallback |
      content::catalog::Semantic::LegalIntentBoundary;
  if (entry == nullptr || !content::catalog::has_all(entry->semantic, required)) {
    return false;
  }
  const auto pin = selfplay::current_identity(spec->policy);
  return pin.content_id_digest == content_id_digest(spec->content_id) &&
         pin.content_generation == catalog.header.content_generation &&
         pin.policy_contract_digest != 0U;
}

[[nodiscard]] std::uint64_t digest_bytes(
    std::span<const std::byte> bytes) noexcept {
  std::uint64_t digest = kFnvOffset;
  for (const auto value : bytes) {
    digest ^= static_cast<std::uint8_t>(value);
    digest *= kFnvPrime;
  }
  return digest;
}

[[nodiscard]] constexpr bool same_command(const sim::Command &left,
                                          const sim::Command &right) noexcept {
  return left.envelope_version == right.envelope_version &&
         left.session_id == right.session_id &&
         left.target_tick == right.target_tick &&
         left.issuer_id == right.issuer_id &&
         left.issuer_sequence == right.issuer_sequence &&
         left.kind == right.kind && left.actor_id == right.actor_id &&
         left.ruleset_generation == right.ruleset_generation &&
         left.content_compatibility_generation ==
             right.content_compatibility_generation &&
         left.tick_pipeline_version == right.tick_pipeline_version &&
         left.payload_size == right.payload_size &&
         left.payload == right.payload;
}

[[nodiscard]] constexpr bool same_configuration(
    const sim::checkpoint::ConfigurationImage &image,
    const sim::SimulationConfig &config) noexcept {
  return image.session_id == config.session_id &&
         image.master_seed == config.master_seed &&
         image.ruleset_generation == config.ruleset_generation &&
         image.content_compatibility_generation ==
             config.content_compatibility_generation &&
         image.tick_pipeline_version == config.tick_pipeline_version &&
         image.resident_profile == config.resident_profile;
}

[[nodiscard]] const persistence::HashCheckpoint *
find_hash_checkpoint(const persistence::Replay &replay,
                     std::uint64_t tick) noexcept {
  const auto found = std::lower_bound(
      replay.checkpoints.begin(), replay.checkpoints.end(), tick,
      [](const persistence::HashCheckpoint &checkpoint,
         std::uint64_t value) noexcept { return checkpoint.tick < value; });
  return found != replay.checkpoints.end() && found->tick == tick ? &*found
                                                                  : nullptr;
}

[[nodiscard]] const persistence::ReplayTick *
find_replay_tick(const persistence::Replay &replay,
                 std::uint64_t tick) noexcept {
  const auto found = std::lower_bound(
      replay.ticks.begin(), replay.ticks.end(), tick,
      [](const persistence::ReplayTick &entry, std::uint64_t value) noexcept {
        return entry.tick < value;
      });
  return found != replay.ticks.end() && found->tick == tick ? &*found : nullptr;
}

[[nodiscard]] bool valid_provenance(
    const CaptureProvenancePins &pins) noexcept {
  const auto license = static_cast<std::uint8_t>(pins.license_class);
  return pins.source_license_digest != 0U &&
         pins.generator_build_digest != 0U &&
         pins.replay_verifier_digest != 0U &&
         pins.privacy_policy_digest != 0U &&
         pins.consent_receipt_digest != 0U &&
         pins.poison_scan_receipt_digest != 0U &&
         license >= static_cast<std::uint8_t>(
                        selfplay::LicenseClass::ProjectGenerated) &&
         license <= static_cast<std::uint8_t>(
                        selfplay::LicenseClass::ApprovedThirdParty);
}

template <std::size_t Capacity, typename Encoder, typename Value>
[[nodiscard]] bool exact_encoding(const Value &left, const Value &right,
                                  Encoder encoder) noexcept {
  std::array<std::byte, Capacity> left_bytes{};
  std::array<std::byte, Capacity> right_bytes{};
  const auto left_receipt = encoder(left, left_bytes);
  const auto right_receipt = encoder(right, right_bytes);
  return left_receipt.status == decltype(left_receipt.status)::Ready &&
         right_receipt.status == decltype(right_receipt.status)::Ready &&
         left_receipt.bytes_written == right_receipt.bytes_written &&
         left_receipt.digest == right_receipt.digest &&
         std::equal(left_bytes.begin(),
                    left_bytes.begin() + left_receipt.bytes_written,
                    right_bytes.begin());
}

[[nodiscard]] bool checkpoint_matches_replay(
    const sim::SimulationCheckpoint &checkpoint,
    const persistence::Replay &replay) noexcept {
  if (checkpoint.admitted_ticks.size() != replay.ticks.size()) return false;
  for (std::size_t index = 0; index < replay.ticks.size(); ++index) {
    const auto &left = checkpoint.admitted_ticks[index];
    const auto &right = replay.ticks[index];
    if (left.tick != right.tick || left.command_count != right.commands.size() ||
        left.command_count > left.commands.size()) {
      return false;
    }
    for (std::size_t command = 0; command < left.command_count; ++command) {
      if (!same_command(left.commands[command], right.commands[command]))
        return false;
    }
  }
  return true;
}

[[nodiscard]] std::uint64_t catalog_digest(
    const content::catalog::Catalog &catalog) noexcept {
  content::catalog::CanonicalBytes bytes{};
  if (content::catalog::encode_canonical(catalog, bytes) !=
      content::catalog::AdmissionStatus::Valid) {
    return 0;
  }
  return content::catalog::canonical_digest(bytes);
}

} // namespace

D4TrainingCapture::D4TrainingCapture(CaptureConfig config) noexcept
    : config_(config) {}

bool D4TrainingCapture::valid_config() const noexcept {
  return config_.maximum_records != 0U &&
         config_.maximum_records <= kMaximumCaptureRecords &&
         config_.maximum_retained_bytes <= kMaximumCaptureRetainedBytes &&
         config_.maximum_retained_bytes >= sizeof(staged_) &&
         config_.maximum_work_units != 0U &&
         config_.cancellation_poll_work_units != 0U;
}

bool D4TrainingCapture::account_work(std::uint64_t units,
                                     CaptureStatus &status) noexcept {
  if (units > std::numeric_limits<std::uint64_t>::max() - work_units_ ||
      work_units_ + units > config_.maximum_work_units) {
    status = CaptureStatus::WorkBudgetExceeded;
    return false;
  }
  const auto next = work_units_ + units;
  if (config_.cancel_after_work_units != UINT64_MAX) {
    const auto cadence =
        static_cast<std::uint64_t>(config_.cancellation_poll_work_units);
    const auto threshold = config_.cancel_after_work_units;
    const auto remainder = threshold % cadence;
    const auto increment = remainder == 0U ? 0U : cadence - remainder;
    const auto checkpoint =
        increment > std::numeric_limits<std::uint64_t>::max() - threshold
            ? std::numeric_limits<std::uint64_t>::max()
            : threshold + increment;
    if (checkpoint >= threshold && checkpoint <= next) {
      work_units_ = checkpoint;
      status = CaptureStatus::Cancelled;
      return false;
    }
  }
  work_units_ = next;
  return true;
}

CaptureReceipt D4TrainingCapture::capture(
    const D4CaptureRequest &request,
    std::span<selfplay::TrajectoryRecord> output) {
  CaptureReceipt result{};
  result.peak_retained_bytes = sizeof(*this);
  work_units_ = 0;
  auto fail = [&](CaptureStatus status) {
    result.status = status;
    result.work_units = work_units_;
    return result;
  };
  if (!valid_config()) return fail(CaptureStatus::InvalidConfig);
  if (result.peak_retained_bytes > config_.maximum_retained_bytes)
    return fail(CaptureStatus::RetainedByteLimit);
  if (request.episode_id == 0U || request.episode_seed == 0U ||
      request.replay == nullptr || request.checkpoint == nullptr ||
      request.terminal_base_state == nullptr || request.catalog == nullptr ||
      request.steps.empty()) {
    return fail(CaptureStatus::InvalidRequest);
  }
  if (request.steps.size() > config_.maximum_records ||
      request.steps.size() > staged_.size() ||
      output.size() < request.steps.size()) {
    return fail(CaptureStatus::OutputCapacityExceeded);
  }
  if (request.steps.size() - 1U >
      std::numeric_limits<std::uint32_t>::max() -
          request.first_sequence_in_episode) {
    return fail(CaptureStatus::InvalidRequest);
  }
  if (!valid_provenance(request.provenance))
    return fail(CaptureStatus::ProvenanceRejected);

  try {
    std::vector<std::byte> replay_bytes;
    if (persistence::encode_replay(*request.replay, replay_bytes) !=
            persistence::ArtifactError::None ||
        replay_bytes.empty()) {
      return fail(CaptureStatus::ReplayRejected);
    }
    result.replay_digest = digest_bytes(replay_bytes);
    persistence::Replay decoded_replay{};
    if (result.replay_digest == 0U ||
        persistence::decode_replay(replay_bytes, decoded_replay) !=
            persistence::ArtifactError::None) {
      return fail(CaptureStatus::ReplayRejected);
    }
    sim::ImmutableSnapshot replay_final{};
    if (persistence::replay_cold(decoded_replay, replay_final) !=
            persistence::ArtifactError::None ||
        replay_final.canonical_hash == 0U || replay_final.tick == 0U) {
      return fail(CaptureStatus::ReplayRejected);
    }

    CaptureStatus work_status = CaptureStatus::Ready;
    for (const auto &tick : decoded_replay.ticks) {
      if (!account_work(tick.commands.size(), work_status))
        return fail(work_status);
    }

    {
      sim::Simulation checkpoint_candidate(decoded_replay.configuration);
      if (checkpoint_candidate.import_checkpoint(*request.checkpoint) !=
              sim::CheckpointImportStatus::Imported ||
          checkpoint_candidate.tick() != replay_final.tick ||
          checkpoint_candidate.canonical_hash() !=
              replay_final.canonical_hash ||
          !checkpoint_matches_replay(*request.checkpoint, decoded_replay)) {
        return fail(CaptureStatus::CheckpointRejected);
      }
    }
    {
      sim::Simulation base_candidate(decoded_replay.configuration);
      if (!same_configuration(request.terminal_base_state->configuration,
                              decoded_replay.configuration) ||
          base_candidate.import_base_state(*request.terminal_base_state) !=
              sim::checkpoint::BaseStateImportStatus::Imported ||
          base_candidate.tick() != replay_final.tick ||
          base_candidate.canonical_hash() != replay_final.canonical_hash ||
          request.terminal_base_state->canonical_hash !=
              request.checkpoint->canonical_hash) {
        return fail(CaptureStatus::BaseStateRejected);
      }
    }

    const auto ability_kit_digest = catalog_digest(*request.catalog);
    if (ability_kit_digest == 0U || request.catalog->header.dimension != 4U ||
        request.catalog->header.content_generation !=
            decoded_replay.configuration.content_compatibility_generation) {
      return fail(CaptureStatus::AuthorityIdentityMismatch);
    }

    std::uint64_t previous_tick = 0;
    for (std::size_t index = 0; index < request.steps.size(); ++index) {
      if (!account_work(1U, work_status)) return fail(work_status);
      const auto &step = request.steps[index];
      if (step.source_state == nullptr || step.reward_contract_digest == 0U ||
          step.legal_intents.empty() ||
          step.legal_intents.size() > ai::policy::kMaximumLegalIntents) {
        return fail(CaptureStatus::InvalidRequest);
      }
      const auto &state = *step.source_state;
      if (state.environment.dimension != 4U || state.canonical.tick == 0U ||
          state.canonical.tick <= previous_tick ||
          !same_configuration(state.configuration,
                              decoded_replay.configuration)) {
        return fail(CaptureStatus::AuthorityIdentityMismatch);
      }
      previous_tick = state.canonical.tick;
      const auto *hash_checkpoint =
          find_hash_checkpoint(decoded_replay, state.canonical.tick);
      if (hash_checkpoint == nullptr ||
          hash_checkpoint->canonical_hash != state.canonical_hash) {
        return fail(CaptureStatus::AuthorityIdentityMismatch);
      }
      {
        sim::Simulation state_candidate(decoded_replay.configuration);
        if (state_candidate.import_base_state(state) !=
                sim::checkpoint::BaseStateImportStatus::Imported ||
            state_candidate.tick() != state.canonical.tick ||
            state_candidate.canonical_hash() != state.canonical_hash) {
          return fail(CaptureStatus::BaseStateRejected);
        }
      }

      std::array<std::byte, ai::policy::kMaximumCanonicalObservationBytes>
          observation_bytes{};
      const auto observation_encoding = ai::policy::encode_observation_le(
          step.observation, observation_bytes);
      if (observation_encoding.status != ai::policy::EncodingStatus::Ready) {
        return fail(observation_encoding.status ==
                            ai::policy::EncodingStatus::InvalidValue
                        ? CaptureStatus::HiddenOrFutureObservation
                        : CaptureStatus::ObservationRejected);
      }
      if (step.observation.heads != step.runtime_receipt.heads ||
          step.observation.heads.universe_tick != state.canonical.tick ||
          step.observation.observer !=
              step.runtime_receipt.identity.resident_actor ||
          step.observation.policy != step.runtime_receipt.identity.policy ||
          step.observation.canonical_seed != state.state_digest ||
          observation_encoding.digest !=
              step.runtime_receipt.decision.observation_digest) {
        return fail(CaptureStatus::ObservationRejected);
      }

      const ai::policy::PolicyRequest policy_request{
          .observation = step.observation,
          .expected_heads = step.runtime_receipt.heads,
          .legal_intents = step.legal_intents,
          .deadline_universe_tick =
              step.runtime_request.deadline_universe_tick,
          .work_budget_units = step.runtime_request.work_budget_units,
          .cancel_after_work_units =
              step.runtime_request.cancel_after_work_units,
          .cancellation_poll_work_units =
              step.runtime_request.cancellation_poll_work_units,
          .logical_worker_count = 1,
      };
      const auto decision = ai::policy::decide_scalar(policy_request);
      if (decision.status != ai::policy::DecisionStatus::Ready ||
          !decision.scalar_cpu_reference || !decision.legal_catalog_member) {
        return fail(CaptureStatus::LegalCatalogRejected);
      }
      if (!exact_encoding<ai::policy::kMaximumCanonicalReceiptBytes>(
              decision, step.runtime_receipt.decision,
              ai::policy::encode_decision_receipt_le)) {
        return fail(CaptureStatus::DecisionReceiptMismatch);
      }

      const auto &facts = step.canonical_admission;
      if (facts.current_tick != state.canonical.tick ||
          facts.canonical_hash != state.canonical_hash ||
          facts.heads != step.runtime_receipt.heads ||
          facts.session_id != state.configuration.session_id ||
          facts.ruleset_generation !=
              state.configuration.ruleset_generation ||
          facts.content_compatibility_generation !=
              state.configuration.content_compatibility_generation ||
          facts.tick_pipeline_version !=
              state.configuration.tick_pipeline_version) {
        return fail(CaptureStatus::AuthorityIdentityMismatch);
      }
      const auto admission = ai::command_admission::admit_command({
          .observation = step.observation,
          .legal_intents = step.legal_intents,
          .decision = decision,
          .canonical = facts,
          .issuer_sequence = step.runtime_request.actor_admission
                                 .next_issuer_sequence,
          .cancel_after_work_units =
              step.runtime_request.cancel_after_work_units,
          .cancellation_poll_work_units =
              step.runtime_request.cancellation_poll_work_units,
      });
      if (admission.status !=
              ai::command_admission::CommandAdmissionStatus::Ready ||
          !admission.command_ready ||
          !exact_encoding<
              ai::command_admission::kMaximumCanonicalAdmissionReceiptBytes>(
              admission, step.runtime_receipt.command_admission,
              ai::command_admission::encode_receipt_le)) {
        return fail(CaptureStatus::AdmissionReceiptMismatch);
      }

      const auto scalar = hpc::ExecutorRef{hpc::ExecutorId::ScalarCpu, 1};
      if (step.runtime_request.logical_worker_count != 1U ||
          step.runtime_request.scalar_fallback != scalar ||
          step.runtime_request.candidate_count != 1U ||
          step.runtime_request.candidates[0] != scalar) {
        return fail(CaptureStatus::RuntimeReceiptMismatch);
      }
      const auto runtime = ai::runtime::decide_d4_command_candidate(
          state, *request.catalog, step.runtime_request);
      if (!admitted_runtime_identity(state, *request.catalog,
                                     runtime.identity)) {
        return fail(CaptureStatus::AuthorityIdentityMismatch);
      }
      if (runtime.status != ai::runtime::RuntimeStatus::Ready ||
          !runtime.worker_parity_verified || !runtime.candidate_ready ||
          !runtime.simulation_submission_ready ||
          !exact_encoding<ai::runtime::kMaximumRuntimeReceiptBytes>(
              runtime, step.runtime_receipt,
              ai::runtime::encode_runtime_receipt_le)) {
        return fail(CaptureStatus::RuntimeReceiptMismatch);
      }

      const auto *committed_tick =
          find_replay_tick(decoded_replay, state.canonical.tick + 1U);
      if (committed_tick == nullptr ||
          std::count_if(committed_tick->commands.begin(),
                        committed_tick->commands.end(),
                        [&](const sim::Command &command) noexcept {
                          return same_command(command, runtime.candidate);
                        }) != 1) {
        return fail(CaptureStatus::CommandNotCommitted);
      }

      auto &record = staged_[index];
      record = {};
      record.episode_id = request.episode_id;
      record.episode_seed = request.episode_seed;
      record.tick = state.canonical.tick;
      record.sequence_in_episode = request.first_sequence_in_episode +
                                   static_cast<std::uint32_t>(index);
      record.identity = selfplay::current_identity(runtime.identity.policy);
      record.curriculum = {
          .dimension_count = 4,
          .active_axis_mask = 0x0fU,
          .boundary = selfplay::BoundaryKind::Seam,
          .team_size = 2,
          .adversarial_flags = selfplay::AdversarialNone,
          .world_identity_digest = state.environment.world_id,
          .world_law_digest = state.environment.law_head,
          .climate_manifest_digest =
              state.d4.climate.enabled
                  ? state.d4.climate.output_digest
                  : state.environment.environment_digest,
          .ability_kit_digest = ability_kit_digest,
          .difficulty = {.observation_horizon_units = 1,
                         .decision_cadence_ticks = 1,
                         .planning_depth = 1,
                         .coordination_units = 0,
                         .player_skill_cohort = 0},
      };
      record.provenance = {
          .source_artifact_digest = result.replay_digest,
          .source_license_digest = request.provenance.source_license_digest,
          .generator_build_digest = request.provenance.generator_build_digest,
          .replay_verifier_digest =
              request.provenance.replay_verifier_digest,
          .privacy_policy_digest = request.provenance.privacy_policy_digest,
          .consent_receipt_digest = request.provenance.consent_receipt_digest,
          .license_class = request.provenance.license_class,
          .rights_cleared = true,
          .private_player_data = false,
          .network_source = false,
          .poison_scan_passed = true,
      };
      record.authority = {
          .replay_schema_version = persistence::kArtifactFormatVersion,
          .observation_schema_version = ai::policy::kPolicyContractVersion,
          .intent_schema_version =
              ai::command_admission::kCommandAdmissionContractVersion,
          .replay_digest = result.replay_digest,
          .observation_digest = observation_encoding.digest,
          .canonical_checkpoint_digest = state.state_digest,
          .legal_catalog_digest = decision.legal_catalog_digest,
          .observation_bytes =
              static_cast<std::uint32_t>(observation_encoding.bytes_written),
          .observed_record_count = static_cast<std::uint32_t>(
              step.observation.edges.size() + step.observation.actors.size() +
              step.observation.weather.size() +
              step.observation.objectives.size()),
          .replay_verified = true,
          .checkpoint_verified = true,
          .admitted_local_only = true,
          .future_state_absent = true,
          .hidden_state_absent = true,
          .secret_rng_absent = true,
          .presentation_data_absent = true,
      };
      record.legal_intent_count =
          static_cast<std::uint8_t>(step.legal_intents.size());
      bool selected = false;
      std::uint64_t previous_intent_id = 0;
      for (std::size_t intent_index = 0;
           intent_index < step.legal_intents.size(); ++intent_index) {
        const auto &intent = step.legal_intents[intent_index];
        if (intent.intent_id <= previous_intent_id)
          return fail(CaptureStatus::LegalCatalogRejected);
        previous_intent_id = intent.intent_id;
        std::array<std::byte, ai::policy::kMaximumCanonicalIntentBytes>
            intent_bytes{};
        const auto encoding =
            ai::policy::encode_intent_le(intent, intent_bytes);
        if (encoding.status != ai::policy::EncodingStatus::Ready)
          return fail(CaptureStatus::LegalCatalogRejected);
        record.legal_intents[intent_index] = {
            .intent_id = intent.intent_id,
            .intent_digest = encoding.digest,
        };
        if (intent == decision.intent) {
          if (selected) return fail(CaptureStatus::LegalCatalogRejected);
          record.selected_legal_intent =
              static_cast<std::uint8_t>(intent_index);
          selected = true;
        }
      }
      if (!selected) return fail(CaptureStatus::LegalCatalogRejected);
      record.reward_contract_digest = step.reward_contract_digest;
      record.reward_microunits = step.reward_microunits;
      record.record_digest = selfplay::compute_record_digest(record);
    }
  } catch (const std::bad_alloc &) {
    return fail(CaptureStatus::RetainedByteLimit);
  }

  std::copy_n(staged_.begin(), request.steps.size(), output.begin());
  result.status = CaptureStatus::Ready;
  result.record_count = static_cast<std::uint32_t>(request.steps.size());
  result.work_units = work_units_;
  result.scalar_cpu_reference = true;
  result.output_published = true;
  return result;
}

} // namespace latticewake::training::capture
