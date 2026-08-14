#include "sim/progression/d6/v1/d6_progression_adapter_v1.hpp"

#include <new>

namespace latticewake::sim::progression::d6::v1 {
namespace {

namespace high_migration =
    persistence::migrations::high_dimensions;
namespace high_policy = universe::progression::high_dimensions;
namespace substrate = universe::worldgen::high_dimensions::v1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kProposalDomain = UINT64_C(0x443650524f503031);

void hash_u8(std::uint64_t &value, std::uint8_t input) noexcept {
  value ^= input;
  value *= kFnvPrime;
}

void hash_u16(std::uint64_t &value, std::uint16_t input) noexcept {
  hash_u8(value, static_cast<std::uint8_t>(input));
  hash_u8(value, static_cast<std::uint8_t>(input >> 8U));
}

void hash_u32(std::uint64_t &value, std::uint32_t input) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U)
    hash_u8(value, static_cast<std::uint8_t>(input >> shift));
}

void hash_u64(std::uint64_t &value, std::uint64_t input) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    hash_u8(value, static_cast<std::uint8_t>(input >> shift));
}

void hash_bool(std::uint64_t &value, bool input) noexcept {
  hash_u8(value, input ? 1U : 0U);
}

void hash_heads(std::uint64_t &value,
                const high_migration::ContractHeads &heads) noexcept {
  hash_u64(value, heads.universe_head);
  hash_u64(value, heads.topology_head);
  hash_u64(value, heads.law_head);
  hash_u64(value, heads.content_head);
}

[[nodiscard]] constexpr high_migration::ContractHeads migration_heads(
    const universe::progression::AuthorityHeads &heads) noexcept {
  return {.universe_head = heads.universe_head,
          .topology_head = heads.topology_head,
          .law_head = heads.law_head,
          .content_head = heads.content_head};
}

[[nodiscard]] constexpr high_migration::ContractHeads migration_heads(
    const high_policy::HighDimensionAuthorityHeads &heads) noexcept {
  return {.universe_head = heads.universe_head,
          .topology_head = heads.topology_head,
          .law_head = heads.law_head,
          .content_head = heads.content_head};
}

[[nodiscard]] bool cancelled(const D6ProgressionRequestV1 &request) noexcept {
  return request.cancel_requested != nullptr &&
         request.cancel_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] bool same_d5_image(const D5SessionStateImage &left,
                                 const D5SessionStateImage &right) noexcept {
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

[[nodiscard]] bool same_completion_provenance(
    const D5CompletionProvenanceV1 &left,
    const D5CompletionProvenanceV1 &right) noexcept {
  return left.version == right.version && left.issued == right.issued &&
         left.issuance_sequence == right.issuance_sequence &&
         left.session_id == right.session_id &&
         left.predecessor_campaign_version == right.predecessor_campaign_version &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.d4_anchor_state_digest == right.d4_anchor_state_digest &&
         left.d4_anchor_canonical_hash == right.d4_anchor_canonical_hash &&
         left.d4_completion_attestation_digest ==
             right.d4_completion_attestation_digest &&
         left.d4_completion_facts_digest == right.d4_completion_facts_digest &&
         left.content_digest == right.content_digest &&
         left.climate_manifest_digest == right.climate_manifest_digest &&
         left.worldgen_candidate_digest == right.worldgen_candidate_digest &&
         left.worldgen_admission_head == right.worldgen_admission_head &&
         left.d4_to_d5_migration_source_digest ==
             right.d4_to_d5_migration_source_digest &&
         left.d4_to_d5_migration_destination_digest ==
             right.d4_to_d5_migration_destination_digest &&
         left.d5_policy_digest == right.d5_policy_digest &&
         left.d5_image_digest == right.d5_image_digest &&
         left.d5_canonical_head == right.d5_canonical_head &&
         left.d5_committed_tick == right.d5_committed_tick &&
         left.d5_actor_identity == right.d5_actor_identity &&
         same_d5_image(left.pre_completion_state, right.pre_completion_state) &&
         left.completion_intent.kind == right.completion_intent.kind &&
         left.completion_intent.route_id == right.completion_intent.route_id &&
         left.completion_intent.transition_id == right.completion_intent.transition_id &&
         left.completion_intent.authority_head ==
             right.completion_intent.authority_head &&
         left.completion_intent.target_tick == right.completion_intent.target_tick &&
         left.completion_event_identity == right.completion_event_identity &&
         left.completion_event_version == right.completion_event_version &&
         left.provenance_digest == right.provenance_digest;
}

// The caller's D5 session is only the live authority being compared.  The
// completion root is never accepted as loose version/hash/provenance fields:
// importing the full immutable CampaignStateImage runs the native cold
// campaign hash validation and its sole false->true D5 replay before this
// adapter copies the validated facts into a D6 attestation.
[[nodiscard]] bool completed_campaign_matches_live_d5(
    const D6ProgressionRequestV1 &request,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission,
    const D5SessionStateImage &live,
    D5CompletionProvenanceV1 &validated_provenance,
    std::uint32_t &validated_campaign_version,
    std::uint64_t &validated_campaign_hash) noexcept {
  const auto *campaign = request.completed_campaign;
  if (campaign == nullptr || campaign->version != kCampaignStateImageVersion ||
      campaign->phase != CampaignPhase::D5 || campaign->campaign_hash == 0U ||
      !campaign->d5.active || !campaign->d5.objective_complete ||
      !campaign->consequence.recovery_route_available ||
      (campaign->consequence.choice != D5AftermathChoice::BindWitness &&
       campaign->consequence.choice != D5AftermathChoice::SealWake) ||
      (campaign->consequence.choice == D5AftermathChoice::BindWitness &&
       campaign->consequence.route_condition !=
           D5RouteCondition::ConcordRouteAvailable) ||
      (campaign->consequence.choice == D5AftermathChoice::SealWake &&
       campaign->consequence.route_condition !=
           D5RouteCondition::VeilRouteAvailable) ||
      !universe::progression::mandatory_axis_policy_equal(campaign->policy, policy) ||
      !universe::progression::mandatory_axis_admission_matches(admission, policy)) {
    return false;
  }
  D4ToD5CampaignCutover imported{};
  if (imported.import_state(*campaign) != CampaignStateImportStatus::Imported ||
      imported.phase() != CampaignPhase::D5 ||
      imported.campaign_hash() != campaign->campaign_hash)
    return false;
  CampaignStateImage exported{};
  D5SessionStateImage reconstructed{};
  const auto *provenance = imported.completion_provenance();
  if (!imported.export_state(exported) ||
      !imported.d5_session().export_state(reconstructed) ||
      provenance == nullptr || !provenance->issued ||
      provenance->version != kD5CompletionProvenanceVersionV1 ||
      provenance->issuance_sequence != 1U ||
      provenance->provenance_digest == 0U ||
      provenance->provenance_digest !=
          compute_d5_completion_provenance_digest_v1(*provenance) ||
      exported.version != campaign->version ||
      exported.phase != campaign->phase ||
      exported.campaign_hash != campaign->campaign_hash ||
      !same_d5_image(exported.d5, campaign->d5) ||
      !same_completion_provenance(exported.completion_provenance,
                                  campaign->completion_provenance) ||
      !same_d5_image(reconstructed, campaign->d5) ||
      !same_d5_image(reconstructed, live) ||
      provenance->predecessor_campaign_version == 0U ||
      provenance->predecessor_campaign_hash == 0U ||
      provenance->d5_policy_digest != policy.policy_digest ||
      provenance->d5_image_digest != live.image_digest ||
      provenance->d5_canonical_head != live.canonical_head ||
      provenance->d5_committed_tick != live.tick ||
      provenance->d5_actor_identity != live.actor.actor_id ||
      provenance->completion_event_identity != policy.completion_event_identity ||
      provenance->completion_event_version != policy.completion_event_version) {
    return false;
  }
  validated_provenance = *provenance;
  validated_campaign_version = exported.version;
  validated_campaign_hash = exported.campaign_hash;
  return true;
}

[[nodiscard]] bool actor_record_exists(
    const high_migration::SessionDocument &document,
    std::uint64_t actor_identity) noexcept {
  for (const auto &record : document.records) {
    if (record.kind == high_migration::SessionRecordKind::Actor &&
        record.identity == actor_identity)
      return true;
  }
  return false;
}

[[nodiscard]] const high_migration::SessionRecord *find_actor_record(
    const high_migration::SessionDocument &document,
    const std::uint64_t actor_identity) noexcept {
  for (const auto &record : document.records) {
    if (record.kind == high_migration::SessionRecordKind::Actor &&
        record.identity == actor_identity)
      return &record;
  }
  return nullptr;
}

[[nodiscard]] bool actor_record_matches_d5_image(
    const high_migration::SessionDocument &document,
    const D5SessionStateImage &image) noexcept {
  for (const auto &record : document.records) {
    if (record.kind != high_migration::SessionRecordKind::Actor ||
        record.identity != image.actor.actor_id)
      continue;
    return record.axes == image.actor.position.axes &&
           record.edge_progress == image.actor.position.edge_progress &&
           record.state_identity == image.actor.node_id &&
           record.reference_identity == image.actor.actor_class &&
           record.causal_head == image.actor.state_head &&
           record.resource_quantity == image.actor.energy;
  }
  return false;
}

[[nodiscard]] bool migrated_actor_is_exact_d6_start(
    const high_migration::SessionDocument &source,
    const high_migration::SessionDocument &successor,
    const high_policy::HighDimensionPolicy &d6,
    const std::uint64_t actor_identity) noexcept {
  const auto *source_actor = find_actor_record(source, actor_identity);
  const auto *successor_actor = find_actor_record(successor, actor_identity);
  if (source_actor == nullptr || successor_actor == nullptr)
    return false;
  const high_policy::HighDimensionNode *start = nullptr;
  for (std::size_t index = 0U; index < d6.node_count; ++index) {
    if (d6.nodes[index].id == d6.start_node_id) {
      start = &d6.nodes[index];
      break;
    }
  }
  if (start == nullptr || successor_actor->axes != start->coordinate.axes ||
      successor_actor->edge_progress != source_actor->edge_progress ||
      successor_actor->state_identity != source_actor->state_identity ||
      successor_actor->reference_identity != source_actor->reference_identity ||
      successor_actor->causal_head != source_actor->causal_head ||
      successor_actor->resource_quantity != source_actor->resource_quantity ||
      successor_actor->lore_pin != source_actor->lore_pin ||
      successor_actor->climate_pin != source_actor->climate_pin)
    return false;
  for (std::uint8_t axis = 0U; axis < kD5Dimension; ++axis) {
    if (successor_actor->axes[axis] != source_actor->axes[axis])
      return false;
  }
  return successor_actor->axes[d6.added_axis.axis_index] ==
         d6.added_axis.spawn_coordinate;
}

[[nodiscard]] bool same_contract(
    const high_migration::SessionContract &contract,
    const universe::AxisSchema &schema,
    const high_migration::ContractHeads &heads) noexcept {
  return contract.coordinate_schema == schema && contract.heads == heads;
}

[[nodiscard]] bool migration_receipt_matches(
    const high_migration::MigrationResult &migration,
    const high_migration::SessionDocument &source,
    const high_migration::SessionDocument &successor,
    const universe::progression::MandatoryAxisPolicy &d5,
    const universe::progression::high_dimensions::HighDimensionPolicy &d6,
    const universe::progression::high_dimensions::HighDimensionAdmission
        &d6_admission,
    std::uint64_t actor_identity,
    const D5SessionStateImage &d5_image) noexcept {
  const auto &receipt = migration.receipt;
  if (migration.original_bytes.empty() || migration.successor_bytes.empty() ||
      receipt.tool_version != high_migration::kHighDimensionMigrationToolVersion ||
      receipt.policy_version == 0U || receipt.predecessor_dimension != kD5Dimension ||
      receipt.successor_dimension != kD6Dimension ||
      receipt.predecessor_schema_digest !=
          d5.successor_schema.schema_digest ||
      receipt.successor_schema_digest != d6.successor_schema.schema_digest ||
      receipt.predecessor_heads != migration_heads(d5.heads) ||
      receipt.successor_heads != migration_heads(d6.heads) ||
      receipt.policy_digest != d6_admission.policy_digest ||
      receipt.policy_evidence_head != d6_admission.evidence_head ||
      receipt.source_digest !=
          high_migration::document_digest(migration.original_bytes) ||
      receipt.destination_digest !=
          high_migration::document_digest(migration.successor_bytes) ||
      successor.receipt != receipt ||
      !actor_record_exists(source, actor_identity) ||
      !actor_record_exists(successor, actor_identity) ||
      !actor_record_matches_d5_image(source, d5_image) ||
      !migrated_actor_is_exact_d6_start(source, successor, d6,
                                        actor_identity))
    return false;

  if (!same_contract(source.contract, d5.successor_schema,
                     migration_heads(d5.heads)) ||
      !same_contract(successor.contract, d6.successor_schema,
                     migration_heads(d6.heads)))
    return false;

  return high_migration::validate_document_against_policy(
             successor, d6, d6_admission) == high_migration::MigrationError::None;
}

[[nodiscard]] bool valid_chunk_request(
    const substrate::ChunkRequestV1 &request,
    const substrate::HighDimensionWorldManifestV1 &manifest) noexcept {
  const auto &key = request.key;
  return request.version == substrate::kChunkVersionV1 &&
         key.version == 1U && key.universe_seed != 0U &&
         key.world_identity != 0U &&
         key.universe_identity == manifest.session_entry_schema.universe_id &&
         key.dimension == kD6Dimension &&
         key.axis_schema_digest == manifest.session_entry_schema.schema_digest &&
         key.topology_epoch == manifest.session_entry_schema.topology_epoch &&
         key.generator_identity == substrate::kGeneratorIdentityV1 &&
         key.generator_version == substrate::kGeneratorVersionV1 &&
         key.law_head == manifest.laws.law_head &&
         key.content_head == manifest.laws.content_head &&
         key.habitat_catalog_head == manifest.catalogs.habitat_catalog_head &&
         key.resource_catalog_head == manifest.catalogs.resource_catalog_head &&
         key.event_catalog_head == manifest.catalogs.event_catalog_head;
}

void hash_d5_image(std::uint64_t &value,
                   const D5SessionStateImage &image) noexcept {
  hash_u32(value, image.version);
  hash_bool(value, image.active);
  hash_bool(value, image.objective_complete);
  hash_u64(value, image.d4_state_digest);
  hash_u64(value, image.migration_destination_digest);
  hash_u64(value, image.policy_digest);
  hash_u64(value, image.canonical_head);
  hash_u64(value, image.tick);
  const auto &actor = image.actor;
  hash_u64(value, actor.actor_id);
  hash_u64(value, actor.actor_class);
  hash_u8(value, actor.position.dimension);
  hash_u64(value, actor.position.schema_digest);
  hash_u64(value, actor.position.universe_id);
  hash_u64(value, actor.position.world_id);
  hash_u64(value, actor.position.topology_epoch);
  for (const auto axis : actor.position.axes)
    hash_u64(value, static_cast<std::uint64_t>(axis));
  hash_u64(value, actor.position.edge_progress.edge_id);
  hash_u64(value, actor.position.edge_progress.units);
  hash_u64(value, actor.node_id);
  hash_u8(value, static_cast<std::uint8_t>(actor.phase));
  hash_u64(value, actor.energy);
  hash_u64(value, actor.cooldown_until_tick);
  hash_u64(value, actor.state_head);
  hash_u64(value, actor.active_seam_id);
  hash_u8(value, actor.transit_origin.dimension);
  hash_u64(value, actor.transit_origin.schema_digest);
  hash_u64(value, actor.transit_origin.universe_id);
  hash_u64(value, actor.transit_origin.world_id);
  hash_u64(value, actor.transit_origin.topology_epoch);
  for (const auto axis : actor.transit_origin.axes)
    hash_u64(value, static_cast<std::uint64_t>(axis));
  hash_u64(value, actor.transit_origin.edge_progress.edge_id);
  hash_u64(value, actor.transit_origin.edge_progress.units);
  hash_u64(value, actor.origin_node_id);
  hash_u8(value, actor.pending_destination.dimension);
  hash_u64(value, actor.pending_destination.schema_digest);
  hash_u64(value, actor.pending_destination.universe_id);
  hash_u64(value, actor.pending_destination.world_id);
  hash_u64(value, actor.pending_destination.topology_epoch);
  for (const auto axis : actor.pending_destination.axes)
    hash_u64(value, static_cast<std::uint64_t>(axis));
  hash_u64(value, actor.pending_destination.edge_progress.edge_id);
  hash_u64(value, actor.pending_destination.edge_progress.units);
  hash_u64(value, actor.pending_destination_node_id);
  hash_u64(value, actor.departure_tick);
  hash_u64(value, actor.arrival_tick);
  hash_u8(value, static_cast<std::uint8_t>(actor.pending_occupancy_policy));
  hash_u64(value, image.selected_route_id);
  hash_u8(value, image.next_route_step);
  hash_u64(value, image.image_digest);
}

void hash_receipt(std::uint64_t &value,
                  const high_migration::MigrationReceipt &receipt) noexcept {
  hash_u32(value, receipt.tool_version);
  hash_u32(value, receipt.policy_version);
  hash_u8(value, receipt.predecessor_dimension);
  hash_u8(value, receipt.successor_dimension);
  hash_u64(value, receipt.predecessor_schema_digest);
  hash_u64(value, receipt.successor_schema_digest);
  hash_heads(value, receipt.predecessor_heads);
  hash_heads(value, receipt.successor_heads);
  hash_u64(value, receipt.policy_digest);
  hash_u64(value, receipt.policy_evidence_head);
  hash_u64(value, receipt.source_digest);
  hash_u64(value, receipt.destination_digest);
}

void hash_completion(std::uint64_t &value,
                     const D6D5CompletionReceiptV1 &receipt) noexcept {
  hash_u32(value, receipt.version);
  hash_u8(value, receipt.predecessor_dimension);
  hash_u64(value, receipt.policy_digest);
  hash_u64(value, receipt.session_image_digest);
  hash_u64(value, receipt.canonical_head);
  hash_u64(value, receipt.committed_tick);
  hash_u64(value, receipt.actor_identity);
  hash_u64(value, receipt.completion_event_identity);
  hash_u32(value, receipt.completion_event_version);
}

void hash_external_attestation(
    std::uint64_t &value,
    const high_dimensions::HighDimensionExternalAttestation &attestation) noexcept {
  hash_u32(value, attestation.version);
  hash_u8(value, attestation.predecessor_dimension);
  hash_u64(value, attestation.predecessor_schema_digest);
  hash_heads(value, attestation.predecessor_heads);
  hash_u64(value, attestation.predecessor_completion_provenance_digest);
  hash_u64(value, attestation.predecessor_completion_issuance_sequence);
  hash_u32(value, attestation.predecessor_campaign_version);
  hash_u64(value, attestation.predecessor_campaign_hash);
  hash_u64(value, attestation.predecessor_d5_image_digest);
  hash_u64(value, attestation.source_document_digest);
  hash_u64(value, attestation.prior_policy_digest);
  hash_u64(value, attestation.prior_policy_evidence_head);
  hash_u64(value, attestation.completion_event_identity);
  hash_u32(value, attestation.completion_event_version);
  hash_u64(value, attestation.committed_tick);
  hash_u64(value, attestation.prior_session_head);
  hash_u64(value, attestation.actor_identity);
  hash_u64(value, attestation.actor_class);
  hash_u64(value, attestation.actor_node_id);
  hash_u64(value, attestation.actor_state_head);
  hash_u64(value, attestation.actor_energy);
  hash_u64(value, attestation.actor_cooldown_until_tick);
  hash_u64(value, attestation.attestation_digest);
}

void hash_substrate(std::uint64_t &value,
                    const D6SubstrateReceiptV1 &receipt) noexcept {
  hash_u32(value, receipt.version);
  hash_u8(value, receipt.dimension);
  hash_u64(value, receipt.successor_schema_digest);
  hash_u64(value, receipt.policy_digest);
  hash_u64(value, receipt.policy_evidence_head);
  hash_u64(value, receipt.manifest_digest);
  hash_u64(value, receipt.generator_identity);
  hash_u32(value, receipt.generator_version);
  hash_u64(value, receipt.generation_key_digest);
  hash_u64(value, receipt.chunk_digest);
  hash_u64(value, receipt.chunk_evidence_head);
  hash_u16(value, receipt.reachable_node_count);
  hash_u8(value, receipt.inverse_seam_pair_count);
  hash_u32(value, receipt.logical_resident_bytes);
  hash_u64(value, receipt.generation_work_units);
}

}  // namespace

std::uint64_t compute_d6_progression_proposal_digest(
    const D6ProgressionProposalV1 &proposal) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kProposalDomain);
  hash_u32(value, proposal.version);
  hash_u8(value, proposal.predecessor_dimension);
  hash_u8(value, proposal.successor_dimension);
  hash_u64(value, proposal.actor_identity);
  hash_d5_image(value, proposal.predecessor_state);
  hash_completion(value, proposal.predecessor_completion);
  hash_external_attestation(value, proposal.predecessor_external_attestation);
  hash_receipt(value, proposal.migration);
  hash_u64(value, proposal.successor_policy_digest);
  hash_u64(value, proposal.successor_policy_evidence_head);
  hash_u64(value, proposal.successor_schema_digest);
  hash_u64(value, proposal.successor_start_node_id);
  hash_u64(value, proposal.successor_objective_node_id);
  hash_substrate(value, proposal.substrate);
  return value;
}

D6ProgressionStatus seal_d5_to_d6(const D6ProgressionRequestV1 &request,
                                  D6ProgressionProposalV1 &output) noexcept {
  if (request.d5_authority == nullptr || request.completed_campaign == nullptr ||
      request.d5_policy == nullptr ||
      request.d5_admission == nullptr || request.migration == nullptr ||
      request.d6_policy == nullptr || request.d6_admission == nullptr ||
      request.substrate_manifest == nullptr || request.actor_identity == 0U)
    return D6ProgressionStatus::InvalidRequest;
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  const auto &d5 = *request.d5_policy;
  const auto &d6 = *request.d6_policy;
  const auto &d6_admission = *request.d6_admission;
  const auto &manifest = *request.substrate_manifest;
  if (!universe::progression::mandatory_axis_admission_matches(
          *request.d5_admission, d5))
    return D6ProgressionStatus::InvalidD5Policy;
  if (d5.successor_schema.dimension != kD5Dimension)
    return D6ProgressionStatus::InvalidD5Policy;
  if (!request.d5_authority->d5_active())
    return D6ProgressionStatus::D5NotActive;

  D5SessionStateImage d5_image{};
  if (!request.d5_authority->export_state(d5_image) || !d5_image.active)
    return D6ProgressionStatus::D5NotActive;
  const auto d5_snapshot = request.d5_authority->snapshot();
  if (!d5_image.objective_complete || !d5_snapshot.objective_complete ||
      d5_snapshot.canonical_head != d5_image.canonical_head ||
      d5_snapshot.tick != d5_image.tick ||
      d5_snapshot.node_id != d5_image.actor.node_id ||
      d5_snapshot.energy != d5_image.actor.energy)
    return D6ProgressionStatus::D5ObjectiveIncomplete;
  if (d5_image.image_digest == 0U ||
      d5_image.image_digest != compute_d5_session_state_image_digest(d5_image))
    return D6ProgressionStatus::InvalidD5Completion;
  if (d5_image.policy_digest != d5.policy_digest ||
      d5_image.actor.actor_id != request.actor_identity ||
      d5_image.actor.position.schema_digest != d5.successor_schema.schema_digest ||
      d5_image.actor.phase != universe::ActorTransitState::Phase::AtNode ||
      d5_image.actor.node_id != d5.objective_node_id ||
      d5_image.actor.position.edge_progress.edge_id != 0U ||
      d5_image.actor.position.edge_progress.units != 0U)
    return D6ProgressionStatus::D5ActorMismatch;
  const universe::TopologyNode *d5_objective = nullptr;
  for (std::size_t index = 0U; index < d5.node_count; ++index) {
    if (d5.nodes[index].id == d5.objective_node_id) {
      d5_objective = &d5.nodes[index];
      break;
    }
  }
  if (d5_objective == nullptr ||
      universe::validate_coordinate(d5.successor_schema,
                                    d5_image.actor.position) !=
          universe::CoordinateStatus::Valid ||
      d5_image.actor.position != d5_objective->coordinate)
    return D6ProgressionStatus::D5ActorMismatch;
  for (std::size_t axis = 0U; axis < d5_snapshot.axes.size(); ++axis) {
    if (d5_snapshot.axes[axis] != d5_image.actor.position.axes[axis])
      return D6ProgressionStatus::D5ActorMismatch;
  }
  if (d5_image.migration_destination_digest == 0U ||
      d5_image.canonical_head == 0U || d5_image.actor.state_head == 0U)
    return D6ProgressionStatus::InvalidD5Completion;
  D5CompletionProvenanceV1 completion_provenance{};
  std::uint32_t completed_campaign_version = 0U;
  std::uint64_t completed_campaign_hash = 0U;
  if (!completed_campaign_matches_live_d5(
          request, d5, *request.d5_admission, d5_image, completion_provenance,
          completed_campaign_version, completed_campaign_hash))
    return D6ProgressionStatus::InvalidD5Completion;
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  if (!high_policy::high_dimension_admission_matches(d6_admission, d6) ||
      d6_admission.dimension != kD6Dimension)
    return D6ProgressionStatus::InvalidD6Policy;
  if (d6.predecessor_schema != d5.successor_schema)
    return D6ProgressionStatus::PredecessorSchemaMismatch;
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  try {
    high_migration::SessionDocument source{};
    high_migration::SessionDocument successor{};
    const auto source_status = high_migration::decode_document(
        request.migration->original_bytes, source);
    const auto successor_status = high_migration::decode_document(
        request.migration->successor_bytes, successor);
    if (source_status == high_migration::MigrationError::AllocationFailure ||
        successor_status == high_migration::MigrationError::AllocationFailure)
      return D6ProgressionStatus::AllocationFailure;
    if (source_status != high_migration::MigrationError::None ||
        successor_status != high_migration::MigrationError::None ||
        !migration_receipt_matches(*request.migration, source, successor, d5,
                                   d6, d6_admission, request.actor_identity,
                                   d5_image))
      return D6ProgressionStatus::InvalidMigration;
  } catch (const std::bad_alloc &) {
    return D6ProgressionStatus::AllocationFailure;
  } catch (...) {
    return D6ProgressionStatus::InvalidMigration;
  }
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  substrate::HighDimensionWorldManifestV1 canonical_manifest{};
  const auto manifest_status = substrate::admit_world_manifest(
      d6, d6_admission, canonical_manifest);
  if (manifest_status != substrate::SubstrateStatusV1::Valid ||
      canonical_manifest != manifest ||
      substrate::validate_world_manifest(manifest) !=
          substrate::SubstrateStatusV1::Valid)
    return D6ProgressionStatus::InvalidSubstrateManifest;
  if (!valid_chunk_request(request.chunk_request, manifest))
    return D6ProgressionStatus::InvalidChunkRequest;
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  substrate::SparseChunkV1 chunk{};
  const substrate::GenerationControlV1 control{
      .cancel_requested = request.cancel_requested,
      .cancel_after_work_units = request.cancel_after_work_units,
      .worker_count_hint = request.worker_count_hint};
  const auto generated = substrate::generate_chunk(
      manifest, request.chunk_request, chunk, control);
  if (generated == substrate::SubstrateStatusV1::Cancelled)
    return D6ProgressionStatus::Cancelled;
  if (generated == substrate::SubstrateStatusV1::WorkBudgetExceeded)
    return D6ProgressionStatus::WorkBudgetExceeded;
  if (generated == substrate::SubstrateStatusV1::ArithmeticOverflow)
    return D6ProgressionStatus::ArithmeticOverflow;
  if (generated != substrate::SubstrateStatusV1::Valid)
    return D6ProgressionStatus::InvalidChunk;
  substrate::ChunkAdmissionV1 chunk_admission{};
  const auto admitted = substrate::admit_chunk(manifest, chunk, chunk_admission,
                                               control);
  if (admitted == substrate::SubstrateStatusV1::Cancelled)
    return D6ProgressionStatus::Cancelled;
  if (admitted == substrate::SubstrateStatusV1::WorkBudgetExceeded)
    return D6ProgressionStatus::WorkBudgetExceeded;
  if (admitted == substrate::SubstrateStatusV1::ArithmeticOverflow)
    return D6ProgressionStatus::ArithmeticOverflow;
  if (admitted != substrate::SubstrateStatusV1::Valid)
    return D6ProgressionStatus::InvalidChunk;
  if (cancelled(request)) return D6ProgressionStatus::Cancelled;

  D6ProgressionProposalV1 candidate{};
  candidate.predecessor_state = d5_image;
  candidate.actor_identity = request.actor_identity;
  candidate.predecessor_completion = {
      .policy_digest = d5.policy_digest,
      .session_image_digest = completion_provenance.d5_image_digest,
      .canonical_head = completion_provenance.d5_canonical_head,
      .committed_tick = completion_provenance.d5_committed_tick,
      .actor_identity = completion_provenance.d5_actor_identity,
      .completion_event_identity =
          completion_provenance.completion_event_identity,
      .completion_event_version =
          completion_provenance.completion_event_version,
  };
  candidate.migration = request.migration->receipt;
  candidate.predecessor_external_attestation = {
      .predecessor_dimension = kD5Dimension,
      .predecessor_schema_digest = candidate.migration.predecessor_schema_digest,
      .predecessor_heads = candidate.migration.predecessor_heads,
      .predecessor_completion_provenance_digest =
          completion_provenance.provenance_digest,
      .predecessor_completion_issuance_sequence =
          completion_provenance.issuance_sequence,
      .predecessor_campaign_version = completed_campaign_version,
      .predecessor_campaign_hash = completed_campaign_hash,
      .predecessor_d5_image_digest = d5_image.image_digest,
      .source_document_digest = candidate.migration.source_digest,
      .completion_event_identity =
          completion_provenance.completion_event_identity,
      .completion_event_version =
          completion_provenance.completion_event_version,
      .committed_tick = completion_provenance.d5_committed_tick,
      .prior_session_head = completion_provenance.d5_canonical_head,
      .actor_identity = completion_provenance.d5_actor_identity,
      .actor_class = d5_image.actor.actor_class,
      .actor_node_id = d5_image.actor.node_id,
      .actor_state_head = d5_image.actor.state_head,
      .actor_energy = d5_image.actor.energy,
      .actor_cooldown_until_tick = d5_image.actor.cooldown_until_tick};
  candidate.predecessor_external_attestation.attestation_digest =
      high_dimensions::compute_high_dimension_external_attestation_digest(
          candidate.predecessor_external_attestation);
  candidate.successor_policy_digest = d6_admission.policy_digest;
  candidate.successor_policy_evidence_head = d6_admission.evidence_head;
  candidate.successor_schema_digest = d6.successor_schema.schema_digest;
  candidate.successor_start_node_id = d6.start_node_id;
  candidate.successor_objective_node_id = d6.objective_node_id;
  candidate.substrate = {
      .dimension = kD6Dimension,
      .successor_schema_digest = d6.successor_schema.schema_digest,
      .policy_digest = d6_admission.policy_digest,
      .policy_evidence_head = d6_admission.evidence_head,
      .manifest_digest = manifest.manifest_digest,
      .generator_identity = manifest.generator_identity,
      .generator_version = manifest.generator_version,
      .generation_key_digest = chunk.key_digest,
      .chunk_digest = chunk.chunk_digest,
      .chunk_evidence_head = chunk_admission.evidence_head,
      .reachable_node_count = chunk_admission.reachable_node_count,
      .inverse_seam_pair_count = chunk_admission.inverse_seam_pair_count,
      .logical_resident_bytes = chunk_admission.logical_resident_bytes,
      .generation_work_units = chunk.generation_work_units,
  };
  if (candidate.predecessor_completion.completion_event_identity == 0U ||
      candidate.predecessor_completion.completion_event_version == 0U ||
      candidate.predecessor_external_attestation
              .predecessor_completion_provenance_digest == 0U ||
      candidate.predecessor_external_attestation
              .predecessor_completion_issuance_sequence == 0U ||
      candidate.predecessor_external_attestation.predecessor_campaign_version ==
          0U ||
      candidate.predecessor_external_attestation.predecessor_campaign_hash ==
          0U ||
      candidate.predecessor_external_attestation.predecessor_d5_image_digest ==
          0U ||
      candidate.substrate.manifest_digest == 0U ||
      candidate.substrate.generation_key_digest == 0U ||
      candidate.substrate.chunk_digest == 0U ||
      candidate.substrate.chunk_evidence_head == 0U)
    return D6ProgressionStatus::InvalidD6Policy;
  candidate.proposal_digest = compute_d6_progression_proposal_digest(candidate);
  if (candidate.proposal_digest == 0U)
    return D6ProgressionStatus::ArithmeticOverflow;
  output = candidate;
  return D6ProgressionStatus::Sealed;
}

}  // namespace latticewake::sim::progression::d6::v1
