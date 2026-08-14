#include "sim/progression/d4_completion_attestation.hpp"

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kAttestationDomain = UINT64_C(0x4434434f4d504c32);
constexpr std::uint64_t kCompletionFactsDomain =
    UINT64_C(0x4434434f4d504631);
constexpr std::uint64_t kCompletionHashDomain =
    UINT64_C(0x4434434f4d484153);

void hash_u64(std::uint64_t &value, std::uint64_t input) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    value ^= (input >> shift) & UINT64_C(0xff);
    value *= kFnvPrime;
  }
}

void hash_u32(std::uint64_t &value, std::uint32_t input) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U) {
    value ^= (input >> shift) & UINT32_C(0xff);
    value *= kFnvPrime;
  }
}

void hash_u8(std::uint64_t &value, std::uint8_t input) noexcept {
  value ^= input;
  value *= kFnvPrime;
}

void hash_u16(std::uint64_t &value, std::uint16_t input) noexcept {
  hash_u8(value, static_cast<std::uint8_t>(input));
  hash_u8(value, static_cast<std::uint8_t>(input >> 8U));
}

template <std::size_t Count>
[[nodiscard]] bool all_zero(
    const std::array<std::uint8_t, Count> &values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

[[nodiscard]] bool empty_mixed_resident_lane(
    const state::mixed_resident::MixedResidentLaneV1 &value) noexcept {
  return value.stable_identity == 0U && value.faction_binding_identity == 0U &&
         value.content_binding_head == 0U && value.faction_binding_head == 0U &&
         value.doctrine_binding_head == 0U &&
         value.embodiment_binding_head == 0U && value.issuer_sequence == 0U &&
         value.issuer_sequence_head == 0U &&
         value.coordinate.coordinate_head == 0U &&
         value.coordinate.reference_frame_id == 0U &&
         value.coordinate.axes == std::array<std::int64_t,
                                              state::mixed_resident::kMixedResidentDimensionV1>{} &&
         value.health_status.current_health == 0U &&
         value.health_status.maximum_health == 0U && value.health_status.status_mask == 0U &&
         value.health_status.reserved0 == 0U && value.health_status.status_head == 0U &&
         value.boss.parent_identity == 0U && value.boss.phase_head == 0U &&
         value.boss.phase_generation == 0U && value.boss.component_ordinal == 0U &&
         value.boss.active == 0U && value.boss.retired == 0U &&
         value.boss.reserved0 == 0U &&
         value.role == static_cast<state::mixed_resident::ResidentRoleV1>(0U) &&
         value.team == static_cast<state::mixed_resident::ResidentTeamV1>(0U) &&
         value.lane == 0U && value.reserved0 == 0U && all_zero(value.reserved1);
}

[[nodiscard]] bool empty_v9_mixed_authority(
    const checkpoint::D4StateImage &d4) noexcept {
  const auto &value = d4.mixed_resident;
  const auto &receipt = d4.mixed_receipt;
  if (d4.mixed_resident_admitted ||
      value.contract_version !=
          state::mixed_resident::kMixedResidentStateContractVersionV1 ||
      value.canonical_size != 0U || value.canonical_digest != 0U ||
      value.heads.configuration_head != 0U ||
      value.heads.content_catalog_head != 0U ||
      value.heads.faction_catalog_head != 0U ||
      value.heads.doctrine_catalog_head != 0U ||
      value.heads.embodiment_catalog_head != 0U ||
      value.heads.status_catalog_head != 0U || value.universe_id != 0U ||
      value.world_id != 0U || value.axis_schema_digest != 0U ||
      value.state_tick != 0U || value.dimension != 0U ||
      value.active_lane_count != 0U || !all_zero(value.reserved) ||
      receipt.contract_version !=
          state::mixed_resident::kMixedResidentStateContractVersionV1 ||
      receipt.canonical_size != 0U || receipt.canonical_digest != 0U ||
      receipt.status != state::mixed_resident::MixedResidentStateStatusV1::InvalidReceipt ||
      !all_zero(receipt.reserved) || receipt.state_digest != 0U ||
      receipt.context_digest != 0U || receipt.work_units != 0U ||
      !all_zero(receipt.reserved1)) {
    return false;
  }
  for (const auto &lane : value.lanes)
    if (!empty_mixed_resident_lane(lane)) return false;
  return true;
}

[[nodiscard]] state::mixed_resident::D4ResidentBindingSetV2
binding_from_v10_image(
    const checkpoint::D4ResidentBindingImageV10 &image) noexcept {
  state::mixed_resident::D4ResidentBindingSetV2 result{};
  result.version = image.version;
  result.canonical_size = image.canonical_size;
  result.canonical_digest = image.canonical_digest;
  result.heads = image.heads;
  result.universe_id = image.universe_id;
  result.world_id = image.world_id;
  result.axis_schema_digest = image.axis_schema_digest;
  result.actor_content_generation = image.actor_content_generation;
  result.active_lane_count = image.active_lane_count;
  result.reserved = image.reserved;
  for (std::size_t lane = 0U; lane < image.lanes.size(); ++lane)
    result.lanes[lane] = image.lanes[lane];
  // The compact v10 carrier has exactly the active seven lanes.  The live
  // binding capacity is larger, so its unrepresented tail remains canonical
  // zero rather than becoming an unvalidated second authority.
  return result;
}

[[nodiscard]] constexpr actors::Team roster_team(
    const state::mixed_resident::ResidentTeamV1 team) noexcept {
  return team == state::mixed_resident::ResidentTeamV1::Wayfarer
             ? actors::Team::Player
             : team == state::mixed_resident::ResidentTeamV1::Allied
                   ? actors::Team::Allied
                   : actors::Team::Hostile;
}

[[nodiscard]] constexpr actors::ArchetypeClass roster_class(
    const std::size_t lane) noexcept {
  return lane == 0U ? actors::ArchetypeClass::Player
       : (lane == 1U || lane == 3U) ? actors::ArchetypeClass::Champion
       : (lane == 2U || lane == 4U) ? actors::ArchetypeClass::Ghost
                                    : actors::ArchetypeClass::Boss;
}

[[nodiscard]] std::uint64_t roster_digest_v10(
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const checkpoint::ActorRosterImage &roster) noexcept {
  if (roster.content_generation != binding.actor_content_generation ||
      roster.active_count != binding.active_lane_count) {
    return 0U;
  }
  std::uint64_t digest = kFnvOffset;
  hash_u64(digest, roster.content_generation);
  hash_u64(digest, static_cast<std::uint64_t>(roster.active_count));
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    const auto actor_id = binding.lanes[lane].actor;
    if (actor_id.slot >= roster.slots.size()) return 0U;
    const auto &slot = roster.slots[actor_id.slot];
    if (!slot.occupied || slot.generation != actor_id.generation ||
        slot.actor.id != actor_id) {
      return 0U;
    }
    const auto &actor = slot.actor;
    hash_u32(digest, actor.id.slot);
    hash_u32(digest, actor.id.generation);
    hash_u64(digest, actor.identity.universe_generation);
    hash_u64(digest, actor.identity.spawn_serial);
    hash_u64(digest, actor.content_generation);
    hash_u8(digest,
            static_cast<std::uint8_t>(actor.archetype.classification));
    hash_u32(digest, actor.archetype.stable_id);
    hash_u64(digest, actor.archetype.generation);
    hash_u8(digest, static_cast<std::uint8_t>(actor.team));
  }
  return digest;
}

[[nodiscard]] bool receipt_matches_v10_binding(
    const state::mixed_resident::D4ResidentBindingSetV2 &binding,
    const state::mixed_resident::D4ResidentBindingReceiptV2 &receipt,
    const checkpoint::ActorRosterImage &roster) noexcept {
  using namespace state::mixed_resident;
  if (receipt.version != kD4ResidentBindingVersionV2 ||
      receipt.status != D4ResidentBindingStatusV2::Ready ||
      receipt.canonical_size == 0U || receipt.canonical_digest == 0U ||
      !all_zero(receipt.reserved) || !all_zero(receipt.reserved1) ||
      receipt.binding_digest != binding.canonical_digest ||
      receipt.roster_digest == 0U ||
      receipt.roster_digest != roster_digest_v10(binding, roster) ||
      receipt.work_units != kD4ResidentBindingValidationWorkV2) {
    return false;
  }
  std::uint64_t digest = kFnvOffset;
  std::uint32_t size = 0U;
  const auto append_u8 = [&](const std::uint8_t value) noexcept {
    hash_u8(digest, value); ++size;
  };
  const auto append_u32 = [&](const std::uint32_t value) noexcept {
    hash_u32(digest, value); size += 4U;
  };
  const auto append_u16 = [&](const std::uint16_t value) noexcept {
    hash_u16(digest, value); size += 2U;
  };
  const auto append_u64 = [&](const std::uint64_t value) noexcept {
    hash_u64(digest, value); size += 8U;
  };
  append_u32(receipt.version);
  append_u32(0U);
  append_u8(static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved) append_u8(value);
  append_u64(receipt.binding_digest);
  append_u64(receipt.roster_digest);
  append_u16(receipt.work_units);
  for (const auto value : receipt.reserved1) append_u8(value);
  return receipt.canonical_size == size && receipt.canonical_digest == digest;
}

[[nodiscard]] bool valid_v10_single_authority(
    const checkpoint::CanonicalBaseState &state) noexcept {
  using namespace state::mixed_resident;
  const auto &d4 = state.d4;
  if (state.version != checkpoint::kCanonicalBaseStateSingleAuthorityVersion ||
      state.configuration.resident_profile != D4ResidentProfile::MixedSeven ||
      !d4.mixed_single_authority_admitted ||
      d4.active_transit_count != integration::kD4ResidentTransitCapacityV10 ||
      d4.mixed_bootstrap_identity == 0U ||
      d4.mixed_bootstrap_receipt_digest == 0U ||
      !empty_v9_mixed_authority(d4)) {
    return false;
  }
  const auto binding = binding_from_v10_image(d4.mixed_binding);
  if (validate_d4_resident_binding_v2(binding) !=
          D4ResidentBindingStatusV2::Ready ||
      binding.universe_id != state.environment.universe_id ||
      binding.world_id != state.environment.world_id ||
      binding.axis_schema_digest != state.environment.schema_digest ||
      binding.actor_content_generation !=
          state.configuration.content_compatibility_generation ||
      binding.actor_content_generation != d4.roster.content_generation ||
      !receipt_matches_v10_binding(binding, d4.mixed_binding_receipt,
                                   d4.roster) ||
      d4.roster.active_count != integration::kD4ResidentTransitCapacityV10 ||
      binding.lanes[0U].actor != d4.player ||
      binding.lanes[2U].actor != d4.ghost) {
    return false;
  }
  std::array<bool, integration::kD4ResidentTransitCapacityV10> transit_seen{};
  for (std::size_t lane = 0U; lane < binding.active_lane_count; ++lane) {
    const auto &entry = binding.lanes[lane];
    if (entry.content_binding_head != binding.heads.content_catalog_head ||
        entry.faction_binding_head != binding.heads.faction_catalog_head ||
        entry.doctrine_binding_head != binding.heads.doctrine_catalog_head ||
        entry.embodiment_binding_head != binding.heads.embodiment_catalog_head ||
        entry.actor.slot != lane || entry.actor.generation != 1U ||
        entry.actor.slot >= d4.roster.slots.size() ||
        entry.transit_slot >= d4.active_transit_count ||
        transit_seen[entry.transit_slot]) {
      return false;
    }
    transit_seen[entry.transit_slot] = true;
    const auto &slot = d4.roster.slots[entry.actor.slot];
    // A defeated resident remains a canonical roster occupant and can be
    // carried across the cutover. A retired resident has no occupied slot,
    // which is rejected before it can be rebound through this ledger.
    if (!slot.occupied || slot.generation != entry.actor.generation ||
        slot.actor.id != entry.actor || slot.actor.identity != entry.stable_identity ||
        slot.actor.content_generation != binding.actor_content_generation ||
        slot.actor.team != roster_team(entry.team) ||
        slot.actor.archetype.classification != roster_class(lane) ||
        slot.actor.archetype.stable_id !=
            static_cast<std::uint32_t>(lane + 1U) ||
        slot.actor.archetype.generation != binding.actor_content_generation) {
      return false;
    }
    const auto &transit = d4.transit[entry.transit_slot];
    if (transit.actor_id != entry.stable_identity.spawn_serial ||
        transit.actor_class != lane || transit.state_head == 0U) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool
valid_public_d4_state(const checkpoint::CanonicalBaseState &state) noexcept {
  const bool legacy = state.version == checkpoint::kCanonicalBaseStateVersion &&
      state.configuration.resident_profile == D4ResidentProfile::LegacyPair &&
      !state.d4.mixed_resident_admitted;
  const auto mixed_receipt = ::latticewake::sim::state::mixed_resident::validate_mixed_resident_state_v1(
      state.d4.mixed_resident,
      {.expected_heads = state.d4.mixed_resident.heads,
       .universe_id = state.d4.mixed_resident.universe_id,
       .world_id = state.d4.mixed_resident.world_id,
       .axis_schema_digest = state.d4.mixed_resident.axis_schema_digest},
      ::latticewake::sim::state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
  const bool mixed = state.version == checkpoint::kCanonicalBaseStateMixedSevenVersion &&
      state.configuration.resident_profile == D4ResidentProfile::MixedSeven &&
      state.d4.mixed_resident_admitted && state.d4.mixed_bootstrap_identity != 0U &&
      state.d4.mixed_bootstrap_receipt_digest != 0U &&
      mixed_receipt.status == ::latticewake::sim::state::mixed_resident::MixedResidentStateStatusV1::Ready &&
      mixed_receipt.status == state.d4.mixed_receipt.status &&
      mixed_receipt.contract_version == state.d4.mixed_receipt.contract_version &&
      mixed_receipt.canonical_size == state.d4.mixed_receipt.canonical_size &&
      mixed_receipt.canonical_digest == state.d4.mixed_receipt.canonical_digest &&
      mixed_receipt.state_digest == state.d4.mixed_receipt.state_digest &&
      mixed_receipt.context_digest == state.d4.mixed_receipt.context_digest &&
      mixed_receipt.work_units == state.d4.mixed_receipt.work_units &&
      mixed_receipt.reserved == state.d4.mixed_receipt.reserved &&
      mixed_receipt.reserved1 == state.d4.mixed_receipt.reserved1;
  const bool single_authority = valid_v10_single_authority(state);
  return (legacy || mixed || single_authority) &&
         state.environment.dimension == 4U &&
         state.environment.universe_id != 0U &&
         state.environment.world_id != 0U &&
         state.environment.topology_epoch != 0U &&
         state.environment.schema_digest != 0U &&
         state.configuration.session_id != 0U &&
         state.configuration.session_id == state.canonical.session_id &&
         state.configuration.ruleset_generation ==
             state.canonical.ruleset_generation &&
         state.configuration.content_compatibility_generation ==
             state.canonical.content_compatibility_generation &&
         state.configuration.tick_pipeline_version ==
             state.canonical.tick_pipeline_version &&
         valid_d4_completion_image(state.d4.completion,
                                   state.canonical.tick) &&
         state.canonical_hash != 0U && state.state_digest != 0U &&
         state.state_digest == checkpoint::compute_base_state_digest(state);
}

} // namespace

std::uint64_t compute_d4_completion_attestation_digest(
    const D4CompletionAttestation &attestation) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kAttestationDomain);
  hash_u64(value, attestation.version);
  hash_u64(value, attestation.session_id);
  hash_u64(value, attestation.committed_tick);
  hash_u64(value, attestation.d4_state_digest);
  hash_u64(value, attestation.d4_canonical_hash);
  hash_u64(value, attestation.d4_schema_digest);
  hash_u64(value, attestation.source_document_digest);
  hash_u64(value, attestation.completion_event_identity);
  hash_u64(value, attestation.completion_event_version);
  hash_u64(value, attestation.completion_facts_digest);
  hash_u64(value, attestation.objective_id);
  hash_u64(value, attestation.objective_head);
  hash_u64(value, attestation.objective_guard_count);
  hash_u64(value, attestation.boss_strike_count);
  return value;
}

std::uint64_t compute_d4_completion_facts_digest(
    const checkpoint::D4CompletionImage &completion) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kCompletionFactsDomain);
  hash_u64(value, completion.version);
  hash_u64(value, completion.event_count);
  hash_u64(value, completion.event_identity);
  hash_u64(value, completion.event_version);
  hash_u64(value, completion.committed_tick);
  hash_u64(value, completion.objective_id);
  hash_u64(value, completion.objective_head);
  hash_u64(value, completion.objective_guard_count);
  hash_u64(value, completion.boss_strike_count);
  return value;
}

bool valid_d4_completion_image(
    const checkpoint::D4CompletionImage &completion,
    std::uint64_t maximum_tick) noexcept {
  if (completion.version != 1U || completion.event_count > 1U)
    return false;
  if (completion.event_count == 0U) {
    return completion.event_identity == 0U &&
           completion.event_version == 0U && completion.committed_tick == 0U &&
           completion.objective_id == 0U && completion.objective_head == 0U &&
           completion.objective_guard_count == 0U &&
           completion.boss_strike_count == 0U &&
           completion.facts_digest == 0U;
  }
  return completion.event_identity == kD4CompletionEventIdentity &&
         completion.event_version == kD4CompletionEventVersion &&
         completion.committed_tick != 0U &&
         completion.committed_tick <= maximum_tick &&
         completion.objective_id != 0U && completion.objective_head != 0U &&
         completion.objective_guard_count != 0U &&
         completion.boss_strike_count != 0U &&
         completion.facts_digest != 0U &&
         completion.facts_digest ==
             compute_d4_completion_facts_digest(completion);
}

D4CompletionEventStatus derive_d4_completion_event(
    const checkpoint::D4CompletionImage &current,
    const D4CompletionTrigger &trigger,
    checkpoint::D4CompletionImage &output) noexcept {
  if (!valid_d4_completion_image(current, trigger.committed_tick))
    return D4CompletionEventStatus::InvalidExistingEvent;
  if (current.event_count == 1U)
    return D4CompletionEventStatus::AlreadyEmitted;
  if (trigger.committed_tick == 0U || trigger.objective_id == 0U ||
      trigger.objective_head == 0U || trigger.objective_guard_count == 0U ||
      trigger.boss_strike_count == 0U || trigger.combat_event_count == 0U ||
      !trigger.guarded_strike_resolved || !trigger.player_active) {
    return D4CompletionEventStatus::Incomplete;
  }
  checkpoint::D4CompletionImage candidate{
      .event_count = 1U,
      .event_identity = kD4CompletionEventIdentity,
      .event_version = kD4CompletionEventVersion,
      .committed_tick = trigger.committed_tick,
      .objective_id = trigger.objective_id,
      .objective_head = trigger.objective_head,
      .objective_guard_count = trigger.objective_guard_count,
      .boss_strike_count = trigger.boss_strike_count,
  };
  candidate.facts_digest = compute_d4_completion_facts_digest(candidate);
  if (!valid_d4_completion_image(candidate, trigger.committed_tick))
    return D4CompletionEventStatus::InvalidExistingEvent;
  output = candidate;
  return D4CompletionEventStatus::Emitted;
}

std::uint64_t bind_d4_completion_to_hash(
    std::uint64_t d4_hash,
    const checkpoint::D4CompletionImage &completion) noexcept {
  if (d4_hash == 0U || !valid_d4_completion_image(
                            completion, UINT64_MAX))
    return 0U;
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kCompletionHashDomain);
  hash_u64(value, d4_hash);
  hash_u64(value, completion.version);
  hash_u64(value, completion.event_count);
  hash_u64(value, completion.facts_digest);
  return value;
}

D4CompletionIssueStatus
validate_d4_completion_facts(const checkpoint::CanonicalBaseState &state,
                             const D4ObjectiveFacts &facts,
                             const D4CompletionAttestation &attestation) noexcept {
  if (!valid_public_d4_state(state)) {
    return D4CompletionIssueStatus::InvalidBaseState;
  }
  if (!facts.objective_complete) {
    return D4CompletionIssueStatus::ObjectiveIncomplete;
  }
  if (facts.version != kD4ObjectiveFactsVersion ||
      facts.completion_event_identity == 0U ||
      facts.completion_event_version == 0U ||
      facts.source_document_digest == 0U) {
    return D4CompletionIssueStatus::InvalidObjectiveFacts;
  }
  const auto &completion = state.d4.completion;
  if (completion.event_count != 1U ||
      facts.completion_event_identity != completion.event_identity ||
      facts.completion_event_version != completion.event_version ||
      facts.committed_tick != state.canonical.tick ||
      facts.observed_state_digest != state.state_digest ||
      facts.observed_canonical_hash != state.canonical_hash ||
      facts.source_document_digest != completion.facts_digest) {
    return D4CompletionIssueStatus::ObjectiveStateMismatch;
  }
  const auto validation = validate_d4_completion_attestation(state, attestation);
  if (validation == D4CompletionValidationStatus::Valid)
    return D4CompletionIssueStatus::Validated;
  return validation == D4CompletionValidationStatus::StateMismatch
             ? D4CompletionIssueStatus::ObjectiveStateMismatch
             : D4CompletionIssueStatus::InvalidObjectiveFacts;
}

D4CompletionValidationStatus validate_d4_completion_attestation(
    const checkpoint::CanonicalBaseState &state,
    const D4CompletionAttestation &attestation) noexcept {
  if (!valid_public_d4_state(state)) {
    return D4CompletionValidationStatus::InvalidBaseState;
  }
  if (attestation.version != kD4CompletionAttestationVersion) {
    return D4CompletionValidationStatus::UnsupportedVersion;
  }
  if (attestation.session_id != state.configuration.session_id ||
      attestation.committed_tick != state.canonical.tick ||
      attestation.d4_state_digest != state.state_digest ||
      attestation.d4_canonical_hash != state.canonical_hash ||
      attestation.d4_schema_digest != state.environment.schema_digest ||
      attestation.completion_event_identity !=
          state.d4.completion.event_identity ||
      attestation.completion_event_version !=
          state.d4.completion.event_version ||
      attestation.completion_facts_digest !=
          state.d4.completion.facts_digest ||
      attestation.objective_id != state.d4.completion.objective_id ||
      attestation.objective_head != state.d4.completion.objective_head ||
      attestation.objective_guard_count !=
          state.d4.completion.objective_guard_count ||
      attestation.boss_strike_count !=
          state.d4.completion.boss_strike_count) {
    return D4CompletionValidationStatus::StateMismatch;
  }
  if (attestation.source_document_digest !=
          state.d4.completion.facts_digest ||
      attestation.completion_event_identity == 0U ||
      attestation.completion_event_version == 0U ||
      attestation.attestation_digest == 0U ||
      attestation.attestation_digest !=
          compute_d4_completion_attestation_digest(attestation)) {
    return D4CompletionValidationStatus::Tampered;
  }
  return D4CompletionValidationStatus::Valid;
}

D4SchemaBridgeAssessment assess_d4_schema_bridge(
    const checkpoint::CanonicalBaseState &state,
    const universe::progression::MandatoryAxisPolicy &policy) noexcept {
  D4SchemaBridgeAssessment result{
      .source_schema_digest = state.environment.schema_digest,
      .required_schema_digest = policy.predecessor_schema.schema_digest,
  };
  if (!valid_public_d4_state(state))
    return result;
  if (policy.version != universe::progression::kMandatoryAxisPolicyVersion ||
      policy.policy_digest == 0U ||
      policy.policy_digest !=
          universe::progression::compute_mandatory_axis_policy_digest(policy)) {
    result.status = D4SchemaBridgeStatus::InvalidPolicy;
    return result;
  }
  const auto &source = state.environment;
  const auto &required = policy.predecessor_schema;
  if (source.dimension != required.dimension)
    result.mismatch_mask |= D4SchemaMismatchDimension;
  if (source.universe_id != required.universe_id)
    result.mismatch_mask |= D4SchemaMismatchUniverse;
  if (source.world_id != required.world_id)
    result.mismatch_mask |= D4SchemaMismatchWorld;
  if (source.topology_epoch != required.topology_epoch)
    result.mismatch_mask |= D4SchemaMismatchTopologyEpoch;
  if (source.schema_digest != required.schema_digest)
    result.mismatch_mask |= D4SchemaMismatchDigest;
  result.status = result.mismatch_mask == D4SchemaMismatchNone
                      ? D4SchemaBridgeStatus::Exact
                      : D4SchemaBridgeStatus::AdaptationRequired;
  return result;
}

} // namespace latticewake::sim::progression
