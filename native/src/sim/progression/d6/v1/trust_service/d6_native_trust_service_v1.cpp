#include "sim/progression/d6/v1/trust_service/d6_native_trust_service_v1.hpp"

#include "sim/progression/d5_session_authority.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::sim::progression::d6::v1::trust_service {
namespace {

namespace high_migration = persistence::migrations::high_dimensions;
namespace production = universe::progression::production::v1;
namespace substrate = universe::worldgen::high_dimensions::v1;

[[nodiscard]] substrate::ChunkRequestV1 make_product_chunk_request(
    const substrate::HighDimensionWorldManifestV1& manifest) noexcept {
  substrate::ChunkRequestV1 request{};
  request.key = {
      .universe_seed = UINT64_C(0x4436545255535431),  // D6TRUST1
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = manifest.session_entry_schema.world_id,
      .world_ordinal = 1U,
      .dimension = manifest.dimension,
      .axis_schema_digest = manifest.session_entry_schema.schema_digest,
      .topology_epoch = manifest.session_entry_schema.topology_epoch,
      .law_head = manifest.laws.law_head,
      .content_head = manifest.laws.content_head,
      .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
      .resource_catalog_head = manifest.catalogs.resource_catalog_head,
      .event_catalog_head = manifest.catalogs.event_catalog_head};
  for (std::uint8_t axis = 0U; axis < manifest.dimension; ++axis)
    request.key.chunk.minimum_cell[axis] =
        manifest.axes[axis].session_bounds.minimum;
  return request;
}

[[nodiscard]] bool same_d5_image(const D5SessionStateImage& left,
                                 const D5SessionStateImage& right) noexcept {
  return left.version == right.version && left.active == right.active &&
         left.objective_complete == right.objective_complete &&
         left.d4_state_digest == right.d4_state_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.policy_digest == right.policy_digest &&
         left.canonical_head == right.canonical_head && left.tick == right.tick &&
         left.actor == right.actor &&
         left.selected_route_id == right.selected_route_id &&
         left.next_route_step == right.next_route_step &&
         left.image_digest == right.image_digest;
}

[[nodiscard]] D6NativeTrustStatusV1 map_seal_status(
    const D6ProgressionStatus status) noexcept {
  switch (status) {
    case D6ProgressionStatus::Cancelled:
      return D6NativeTrustStatusV1::Cancelled;
    case D6ProgressionStatus::D5NotActive:
      return D6NativeTrustStatusV1::InvalidD5Campaign;
    case D6ProgressionStatus::D5ObjectiveIncomplete:
      return D6NativeTrustStatusV1::D5ObjectiveIncomplete;
    case D6ProgressionStatus::InvalidMigration:
      return D6NativeTrustStatusV1::InvalidSav004Migration;
    case D6ProgressionStatus::Sealed:
      return D6NativeTrustStatusV1::ProposalRejected;
    default:
      return D6NativeTrustStatusV1::ProposalRejected;
  }
}

}  // namespace

D6NativeTrustStatusV1 prepare_d6_native_trust_v1(
    const D6NativeTrustRequestV1& request,
    D6NativeTrustEvidenceV1& output) noexcept {
  if (request.live_d5_campaign == nullptr || request.sav004_migration == nullptr)
    return D6NativeTrustStatusV1::InvalidRequest;
  if (request.cancellation_requested) return D6NativeTrustStatusV1::Cancelled;
  if (request.live_d5_campaign->phase() != CampaignPhase::D5 ||
      request.live_d5_campaign->campaign_hash() == 0U)
    return D6NativeTrustStatusV1::InvalidD5Campaign;

  CampaignStateImage campaign{};
  D5SessionStateImage live_d5{};
  if (!request.live_d5_campaign->export_state(campaign) ||
      !request.live_d5_campaign->d5_session().export_state(live_d5) ||
      campaign.version != kCampaignStateImageVersion ||
      campaign.phase != CampaignPhase::D5 || campaign.campaign_hash == 0U ||
      !same_d5_image(campaign.d5, live_d5))
    return D6NativeTrustStatusV1::InvalidD5Campaign;
  if (!live_d5.active || !live_d5.objective_complete)
    return D6NativeTrustStatusV1::D5ObjectiveIncomplete;
  if (live_d5.image_digest == 0U ||
      live_d5.image_digest != compute_d5_session_state_image_digest(live_d5))
    return D6NativeTrustStatusV1::InvalidD5Image;

  const auto d5_policy = universe::progression::make_d5_live_product_fixture();
  universe::progression::MandatoryAxisAdmission d5_admission{};
  if (!universe::progression::mandatory_axis_policy_equal(campaign.policy,
                                                           d5_policy) ||
      campaign.policy.policy_digest != d5_policy.policy_digest ||
      live_d5.policy_digest != d5_policy.policy_digest ||
      universe::progression::admit_mandatory_axis_policy(d5_policy,
                                                           d5_admission) !=
          universe::progression::MandatoryAxisStatus::Valid)
    return D6NativeTrustStatusV1::InvalidD5Policy;

  production::D6ProductionPolicyV1 d6_policy{};
  if (production::build_d6_production_policy_v1({}, d6_policy) !=
          production::D6ProductionStatusV1::Valid ||
      production::admit_d6_production_policy_v1(d6_policy) !=
          production::D6ProductionStatusV1::Valid)
    return D6NativeTrustStatusV1::InvalidD6ProductionPolicy;

  const auto& migration = *request.sav004_migration;
  if (migration.original_bytes.empty() || migration.successor_bytes.empty() ||
      migration.original_bytes.size() > high_migration::kMaximumHighDimensionMigrationBytes ||
      migration.successor_bytes.size() > high_migration::kMaximumHighDimensionMigrationBytes ||
      migration.receipt.source_digest !=
          high_migration::document_digest(migration.original_bytes) ||
      migration.receipt.destination_digest !=
          high_migration::document_digest(migration.successor_bytes))
    return D6NativeTrustStatusV1::InvalidSav004Migration;

  D6ProgressionProposalV1 proposal{};
  const D6ProgressionRequestV1 seal_request{
      .d5_authority = &request.live_d5_campaign->d5_session(),
      .completed_campaign = &campaign,
      .d5_policy = &d5_policy,
      .d5_admission = &d5_admission,
      .migration = &migration,
      .d6_policy = &d6_policy.policy,
      .d6_admission = &d6_policy.admission,
      .substrate_manifest = &d6_policy.substrate,
      .chunk_request = make_product_chunk_request(d6_policy.substrate),
      .actor_identity = live_d5.actor.actor_id,
      .cancel_after_work_units = request.cancel_after_work_units,
      .worker_count_hint = request.worker_count_hint};
  const auto seal_status = seal_d5_to_d6(seal_request, proposal);
  if (seal_status != D6ProgressionStatus::Sealed)
    return map_seal_status(seal_status);

  D6NativeTrustEvidenceV1 candidate{};
  candidate.session_id = campaign.d4_anchor.configuration.session_id;
  candidate.predecessor_campaign_hash = campaign.campaign_hash;
  candidate.predecessor_d5_image_digest = live_d5.image_digest;
  candidate.sav004_source_digest = migration.receipt.source_digest;
  candidate.sav004_destination_digest = migration.receipt.destination_digest;
  candidate.d6_policy_digest = d6_policy.admission.policy_digest;
  candidate.d6_policy_evidence_head = d6_policy.admission.evidence_head;
  candidate.substrate_manifest_digest = proposal.substrate.manifest_digest;
  candidate.substrate_chunk_digest = proposal.substrate.chunk_digest;
  candidate.substrate_evidence_head = proposal.substrate.chunk_evidence_head;
  candidate.proposal = proposal;
  // No D5-D12 attestation ledger or canonical tick-provider contract exists
  // in the current production graph.  Do not forge one from these witnesses.
  candidate.authority_ready = false;
  output = candidate;
  return D6NativeTrustStatusV1::PreparedAuthorityUnavailable;
}

}  // namespace latticewake::sim::progression::d6::v1::trust_service
