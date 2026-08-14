#include "sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.hpp"

#include <span>

namespace latticewake::sim::bootstrap::mixed_v2 {
namespace {

namespace binding = content::mixed_v2::binding;
namespace generation = ::latticewake::actors::generation::embodiment;
namespace resident = state::mixed_resident;

struct Work final {
  std::uint16_t used = 0U;
  bool exceeded = false;
  void add() noexcept {
    if (used == kMixedSevenBootstrapMaximumWorkUnitsV1) { exceeded = true; return; }
    ++used;
  }
};

template <std::size_t Count>
[[nodiscard]] bool zero(const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}

[[nodiscard]] bool digest_present(const content::mixed_v2::DigestV1& digest) noexcept {
  for (const auto byte : digest.bytes) if (byte != 0U) return true;
  return false;
}

[[nodiscard]] bool equal_heads(const resident::MixedResidentCatalogHeadsV1& left,
                               const resident::MixedResidentCatalogHeadsV1& right) noexcept {
  return left.configuration_head == right.configuration_head &&
         left.content_catalog_head == right.content_catalog_head &&
         left.faction_catalog_head == right.faction_catalog_head &&
         left.doctrine_catalog_head == right.doctrine_catalog_head &&
         left.embodiment_catalog_head == right.embodiment_catalog_head &&
         left.status_catalog_head == right.status_catalog_head;
}

[[nodiscard]] resident::ResidentTeamV1 team(const std::size_t lane) noexcept {
  if (lane == 0U) return resident::ResidentTeamV1::Wayfarer;
  if (lane == 1U) return resident::ResidentTeamV1::Allied;
  if (lane < 5U) return resident::ResidentTeamV1::Hostile;
  return resident::ResidentTeamV1::Boss;
}

[[nodiscard]] MixedSevenBootstrapResultV1 fail(const MixedSevenBootstrapStatusV1 status,
                                                const Work& work) noexcept {
  return {.status = status, .work_units = work.used};
}

[[nodiscard]] bool binding_valid(const binding::MixedSevenBindingProposalV1& proposal,
                                 const binding::MixedSevenBindingReceiptV1& receipt,
                                 const content::mixed_v2::DigestV1& expected) noexcept {
  if (receipt.runtime_authority || receipt.contract_version != binding::kMixedSevenBindingContractVersionV1 ||
      receipt.active_lane_count != binding::kMixedSevenActiveLaneCountV1 ||
      receipt.catalog_generation != binding::kMixedSevenCatalogGenerationV1 ||
      receipt.work_units == 0U || receipt.source_transport_sha256 != expected ||
      !digest_present(expected) || proposal.contract_version != binding::kMixedSevenBindingContractVersionV1 ||
      proposal.catalog_generation != binding::kMixedSevenCatalogGenerationV1 ||
      proposal.embodiment_request_count != kMixedSevenBootstrapActorCountV1 || !zero(proposal.reserved)) return false;
  for (std::size_t lane = 0U; lane < kMixedSevenBootstrapLaneCountV1; ++lane) {
    const auto& entry = proposal.lanes[lane];
    if (entry.lane != lane || entry.role != static_cast<binding::MixedSevenLaneRoleV1>(lane) ||
        entry.active != 1U || entry.content_identity.string_index == 0U ||
        entry.faction_identity.string_index == 0U || entry.faction_doctrine_identity.string_index == 0U ||
        entry.primary_action_identity.string_index == 0U || entry.tell_count == 0U ||
        entry.tell_identities[0].string_index == 0U) return false;
  }
  const auto& reserved = proposal.lanes[7];
  return reserved.lane == 7U && reserved.role == binding::MixedSevenLaneRoleV1::Reserved &&
         reserved.active == 0U && reserved.content_identity.string_index == 0U;
}

[[nodiscard]] bool initial_valid(const MixedSevenInitialLaneV1& source,
                                 const resident::MixedResidentCatalogHeadsV1& heads,
                                 const bool boss) noexcept {
  if (source.issuer_sequence_head == 0U || source.coordinate.coordinate_head == 0U ||
      source.coordinate.reference_frame_id == 0U || source.health_status.reserved0 != 0U ||
      source.health_status.status_head != heads.status_catalog_head ||
      source.health_status.maximum_health == 0U ||
      source.health_status.current_health > source.health_status.maximum_health) return false;
  const bool retired = (source.health_status.status_mask & resident::kStatusRetiredBitV1) != 0U;
  return boss || (!retired && source.health_status.status_mask == 0U);
}

[[nodiscard]] std::uint64_t bootstrap_digest(const MixedSevenBootstrapProposalV1& value,
                                             const MixedSevenBootstrapReceiptV1& receipt) noexcept {
  std::uint64_t hash = UINT64_C(14695981039346656037);
  const auto mix = [&hash](std::uint64_t input) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      hash ^= static_cast<std::uint8_t>(input >> shift);
      hash *= UINT64_C(1099511628211);
    }
  };
  // Explicit declaration-order fields only: C++ padding is never canonical
  // state and differs across otherwise conforming compiler ABIs.
  mix(value.contract_version);
  mix(value.heads.resident.configuration_head);
  mix(value.heads.resident.content_catalog_head);
  mix(value.heads.resident.faction_catalog_head);
  mix(value.heads.resident.doctrine_catalog_head);
  mix(value.heads.resident.embodiment_catalog_head);
  mix(value.heads.resident.status_catalog_head);
  mix(value.heads.d4_law_generation_head);
  mix(value.heads.d4_habitat_head);
  mix(value.deterministic_generation_seed);
  for (const auto& roster : value.roster) {
    mix(roster.content.lane); mix(static_cast<std::uint8_t>(roster.content.role));
    mix(roster.content.active); mix(roster.content.tell_count);
    mix(roster.content.content_identity.string_index);
    mix(roster.content.faction_catalog_identity.string_index);
    mix(roster.content.faction_identity.string_index);
    mix(roster.content.faction_doctrine_identity.string_index);
    mix(roster.content.actor_doctrine_identity.string_index);
    for (const auto tell : roster.content.tell_identities) mix(tell.string_index);
    mix(roster.content.primary_action_identity.string_index);
    mix(roster.content.boss_parent_identity.string_index);
    mix(roster.stable_identity); mix(roster.faction_binding_identity);
    mix(roster.issuer_lane);
    for (const auto byte : roster.reserved) mix(byte);
  }
  for (const auto& actor : value.actor_embodiments) {
    mix(actor.manifest.canonical_size); mix(actor.manifest.canonical_digest);
    mix(actor.manifest.stable_identity); mix(actor.manifest.generation_seed);
    mix(actor.admission.contract_version); mix(actor.admission.canonical_size);
    mix(actor.admission.manifest_digest); mix(actor.admission.stable_identity);
    mix(actor.admission.law_generation_head); mix(actor.admission.habitat_receipt_id);
    mix(actor.admission.mechanical_domain_count); mix(actor.admission.retained_bytes);
    mix(actor.admission.scratch_bytes); mix(actor.admission.candidate_work_units);
    mix(actor.receipt.contract_version); mix(actor.receipt.canonical_size);
    mix(actor.receipt.canonical_digest); mix(actor.receipt.request_digest);
    mix(actor.receipt.manifest_digest); mix(actor.receipt.stable_identity);
    mix(actor.receipt.d4_habitat_head); mix(actor.receipt.catalog_generation_head);
    mix(actor.receipt.faction_identity); mix(actor.receipt.faction_receipt_id);
    mix(actor.receipt.retained_bytes); mix(actor.receipt.candidate_work_units);
    mix(actor.receipt.operational_axis_mask); mix(actor.receipt.operational_dimension);
    mix(static_cast<std::uint8_t>(actor.receipt.axis_schema));
    mix(static_cast<std::uint8_t>(actor.receipt.morphology));
    mix(static_cast<std::uint8_t>(actor.receipt.support_medium));
    for (const auto byte : actor.receipt.reserved) mix(byte);
  }
  mix(value.residents.state.canonical_size);
  mix(value.residents.state.canonical_digest);
  mix(value.residents.receipt.canonical_size);
  mix(value.residents.receipt.canonical_digest);
  mix(value.residents.receipt.state_digest);
  mix(value.residents.receipt.context_digest);
  mix(value.residents.receipt.work_units);
  for (const auto byte : value.reserved) mix(byte);
  mix(receipt.runtime_authority ? 1U : 0U);
  mix(receipt.active_roster_count); mix(receipt.work_units);
  mix(receipt.contract_version);
  for (const auto byte : receipt.source_transport_sha256.bytes) mix(byte);
  mix(receipt.resident_state_digest);
  return hash;
}

}  // namespace

MixedSevenBootstrapResultV1 assemble_mixed_seven_bootstrap_v1(
    const MixedSevenBootstrapRequestV1& request, MixedSevenBootstrapProposalV1& output,
    MixedSevenBootstrapReceiptV1& receipt) noexcept {
  Work work{};
  if (request.cancellation_requested > 1U) return fail(MixedSevenBootstrapStatusV1::InvalidCancellation, work);
  if (request.cancellation_requested != 0U) return fail(MixedSevenBootstrapStatusV1::Cancelled, work);
  if (request.binding == nullptr || request.binding_receipt == nullptr || !zero(request.reserved) ||
      request.deterministic_generation_seed == 0U || request.boss_parent_identity == 0U ||
      request.work_ceiling == 0U || request.work_ceiling > kMixedSevenBootstrapMaximumWorkUnitsV1) {
    return fail(MixedSevenBootstrapStatusV1::InvalidArgument, work);
  }
  if (!binding_valid(*request.binding, *request.binding_receipt,
                     request.expected_source_transport_sha256)) {
    return fail(MixedSevenBootstrapStatusV1::StaleOrForgedBinding, work);
  }
  if (!equal_heads(request.heads.resident, request.resident_context.expected_heads) ||
      request.resident_context.universe_id == 0U || request.resident_context.world_id == 0U ||
      request.resident_context.axis_schema_digest == 0U || request.heads.d4_law_generation_head == 0U ||
      request.heads.d4_habitat_head == 0U || request.heads.resident.content_catalog_head == 0U) {
    return fail(MixedSevenBootstrapStatusV1::CatalogConfigurationMismatch, work);
  }

  MixedSevenBootstrapProposalV1 candidate{};
  candidate.heads = request.heads;
  candidate.deterministic_generation_seed = request.deterministic_generation_seed;
  resident::MixedResidentStateV1 state{};
  state.heads = request.heads.resident;
  state.universe_id = request.resident_context.universe_id;
  state.world_id = request.resident_context.world_id;
  state.axis_schema_digest = request.resident_context.axis_schema_digest;
  state.dimension = resident::kMixedResidentDimensionV1;
  state.active_lane_count = resident::kMixedResidentActiveCountV1;

  for (std::size_t lane = 0U; lane < kMixedSevenBootstrapLaneCountV1; ++lane) {
    work.add();
    if (work.exceeded || work.used > request.work_ceiling) return fail(MixedSevenBootstrapStatusV1::WorkBudgetExceeded, work);
    const auto& bound = request.binding->lanes[lane];
    const auto& initial = request.initial_lanes[lane];
    const bool boss = lane >= kMixedSevenBootstrapActorCountV1;
    if (!initial_valid(initial, request.heads.resident, boss)) {
      return fail(MixedSevenBootstrapStatusV1::InvalidInitialState, work);
    }
    auto& lane_state = state.lanes[lane];
    lane_state.content_binding_head = state.heads.content_catalog_head;
    lane_state.faction_binding_head = state.heads.faction_catalog_head;
    lane_state.doctrine_binding_head = state.heads.doctrine_catalog_head;
    lane_state.embodiment_binding_head = state.heads.embodiment_catalog_head;
    lane_state.issuer_sequence = initial.issuer_sequence;
    lane_state.issuer_sequence_head = initial.issuer_sequence_head;
    lane_state.coordinate = initial.coordinate;
    lane_state.health_status = initial.health_status;
    lane_state.role = static_cast<resident::ResidentRoleV1>(lane);
    lane_state.team = team(lane);
    lane_state.lane = static_cast<std::uint8_t>(lane);
    auto& roster = candidate.roster[lane];
    roster.content = bound;
    roster.issuer_lane = static_cast<std::uint8_t>(lane);
    if (lane < kMixedSevenBootstrapActorCountV1) {
      const auto& input = request.actors[lane];
      const auto& adapter = request.binding->embodiment_requests[lane];
      if (!zero(input.reserved) || input.actor_identity != bound.content_identity ||
          input.faction_identity != bound.faction_identity ||
          input.faction_doctrine_identity != bound.faction_doctrine_identity ||
          adapter.lane != lane || adapter.actor_identity != input.actor_identity ||
          adapter.faction_identity != input.faction_identity ||
          adapter.faction_doctrine_identity != input.faction_doctrine_identity ||
          input.faction_binding_identity == 0U ||
          input.generation.catalog_generation_head != state.heads.content_catalog_head ||
          input.generation.faction.catalog_generation_head != state.heads.content_catalog_head ||
          input.generation.habitat.law_generation_head != request.heads.d4_law_generation_head ||
          input.generation.d4_habitat_head != request.heads.d4_habitat_head ||
          input.generation.explicit_seed != request.deterministic_generation_seed + lane) {
        return fail(MixedSevenBootstrapStatusV1::CatalogConfigurationMismatch, work);
      }
      for (std::size_t previous = 0U; previous < lane; ++previous) {
        if (request.actors[previous].faction_binding_identity == input.faction_binding_identity) {
          return fail(MixedSevenBootstrapStatusV1::PerEntryFactionLoss, work);
        }
      }
      generation::D4GenerationResultV2 generated{};
      if (generation::generate_d4_embodiment(input.generation, generated) != generation::D4GenerationStatusV2::Ready ||
          generation::validate_d4_generation_result(input.generation, generated) != generation::D4GenerationStatusV2::Ready) {
        return fail(MixedSevenBootstrapStatusV1::InvalidEmbodiment, work);
      }
      candidate.actor_embodiments[lane] = generated;
      lane_state.stable_identity = generated.manifest.stable_identity;
      lane_state.faction_binding_identity = input.faction_binding_identity;
      roster.stable_identity = lane_state.stable_identity;
      roster.faction_binding_identity = input.faction_binding_identity;
    } else {
      const std::size_t component = lane - kMixedSevenBootstrapActorCountV1;
      const auto& input = request.boss_components[component];
      if (!zero(input.reserved) || input.component_identity != bound.content_identity ||
          input.faction_identity != bound.faction_identity ||
          input.faction_doctrine_identity != bound.faction_doctrine_identity ||
          input.stable_identity == 0U || input.faction_binding_identity == 0U ||
          input.parent_identity != request.boss_parent_identity || input.phase_head == 0U ||
          input.phase_generation == 0U || input.active > 1U || input.retired > 1U ||
          input.active == input.retired) {
        return fail(MixedSevenBootstrapStatusV1::InvalidBossStructure, work);
      }
      for (std::size_t previous = 0U; previous < lane; ++previous) {
        if (candidate.roster[previous].faction_binding_identity == input.faction_binding_identity) {
          return fail(MixedSevenBootstrapStatusV1::PerEntryFactionLoss, work);
        }
      }
      const bool retired = input.retired == 1U;
      if (retired != ((initial.health_status.status_mask & resident::kStatusRetiredBitV1) != 0U) ||
          (retired ? initial.health_status.current_health != 0U : initial.health_status.current_health == 0U)) {
        return fail(MixedSevenBootstrapStatusV1::InvalidBossStructure, work);
      }
      lane_state.stable_identity = input.stable_identity;
      lane_state.faction_binding_identity = input.faction_binding_identity;
      lane_state.boss = {.parent_identity = input.parent_identity, .phase_head = input.phase_head,
                         .phase_generation = input.phase_generation,
                         .component_ordinal = static_cast<std::uint8_t>(component),
                         .active = input.active, .retired = input.retired};
      roster.stable_identity = input.stable_identity;
      roster.faction_binding_identity = input.faction_binding_identity;
    }
    if (lane_state.stable_identity == lane_state.faction_binding_identity) {
      return fail(MixedSevenBootstrapStatusV1::PerEntryFactionLoss, work);
    }
  }
  if (request.boss_components[0].parent_identity != request.boss_components[1].parent_identity ||
      request.boss_components[0].phase_head != request.boss_components[1].phase_head ||
      request.boss_components[0].phase_generation != request.boss_components[1].phase_generation) {
    return fail(MixedSevenBootstrapStatusV1::InvalidBossStructure, work);
  }
  resident::seal_mixed_resident_state_v1(state);
  resident::MixedResidentImportRequestV1 import_request{.source = &state,
      .context = request.resident_context,
      .work_ceiling = resident::kMixedResidentValidationWorkCeilingV1};
  if (resident::import_mixed_resident_state_v1(import_request, candidate.residents) != resident::MixedResidentStateStatusV1::Ready) {
    return fail(MixedSevenBootstrapStatusV1::ResidentImportRejected, work);
  }
  MixedSevenBootstrapReceiptV1 receipt_candidate{};
  receipt_candidate.active_roster_count = static_cast<std::uint8_t>(kMixedSevenBootstrapLaneCountV1);
  receipt_candidate.work_units = work.used;
  receipt_candidate.source_transport_sha256 = request.expected_source_transport_sha256;
  receipt_candidate.resident_state_digest = candidate.residents.state.canonical_digest;
  receipt_candidate.proposal_digest = bootstrap_digest(candidate, receipt_candidate);
  receipt_candidate.receipt_digest = receipt_candidate.proposal_digest ^ UINT64_C(0x4253545250435031);
  if (validate_mixed_seven_bootstrap_v1(candidate, receipt_candidate) != MixedSevenBootstrapStatusV1::Ready)
    return fail(MixedSevenBootstrapStatusV1::NonCanonicalResult, work);
  output = candidate;
  receipt = receipt_candidate;
  return {.status = MixedSevenBootstrapStatusV1::Ready, .work_units = work.used};
}

MixedSevenBootstrapStatusV1 validate_mixed_seven_bootstrap_v1(
    const MixedSevenBootstrapProposalV1& proposal,
    const MixedSevenBootstrapReceiptV1& receipt) noexcept {
  if (proposal.contract_version != kMixedSevenBootstrapContractVersionV1 ||
      receipt.runtime_authority || receipt.contract_version != kMixedSevenBootstrapContractVersionV1 ||
      receipt.active_roster_count != kMixedSevenBootstrapLaneCountV1 || receipt.work_units == 0U ||
      !digest_present(receipt.source_transport_sha256) || !zero(proposal.reserved) ||
      proposal.heads.resident.configuration_head == 0U ||
      proposal.heads.resident.content_catalog_head == 0U ||
      proposal.heads.resident.faction_catalog_head == 0U ||
      proposal.heads.resident.doctrine_catalog_head == 0U ||
      proposal.heads.resident.embodiment_catalog_head == 0U ||
      proposal.heads.resident.status_catalog_head == 0U ||
      proposal.heads.d4_law_generation_head == 0U || proposal.heads.d4_habitat_head == 0U ||
      proposal.deterministic_generation_seed == 0U ||
      receipt.resident_state_digest != proposal.residents.state.canonical_digest ||
      receipt.proposal_digest != bootstrap_digest(proposal, receipt) ||
      receipt.receipt_digest != (receipt.proposal_digest ^ UINT64_C(0x4253545250435031)) ||
      resident::validate_mixed_resident_state_v1(proposal.residents.state,
          {.expected_heads = proposal.residents.state.heads, .universe_id = proposal.residents.state.universe_id,
           .world_id = proposal.residents.state.world_id, .axis_schema_digest = proposal.residents.state.axis_schema_digest}) != resident::MixedResidentStateStatusV1::Ready)
    return MixedSevenBootstrapStatusV1::NonCanonicalResult;
  for (const auto& actor : proposal.actor_embodiments) {
    if (::latticewake::sim::actors::embodiment::validate_embodiment(actor.manifest) !=
            ::latticewake::sim::actors::embodiment::EmbodimentStatus::Ready ||
        actor.admission.manifest_digest != actor.manifest.canonical_digest ||
        actor.receipt.manifest_digest != actor.manifest.canonical_digest ||
        actor.admission.stable_identity != actor.manifest.stable_identity ||
        actor.receipt.stable_identity != actor.manifest.stable_identity ||
        actor.receipt.canonical_digest == 0U)
      return MixedSevenBootstrapStatusV1::NonCanonicalResult;
  }
  return MixedSevenBootstrapStatusV1::Ready;
}

}  // namespace latticewake::sim::bootstrap::mixed_v2
