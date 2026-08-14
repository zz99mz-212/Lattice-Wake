#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1_internal.hpp"

#include <atomic>
#include <limits>
#include <memory>
#include <new>
#include <vector>

#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/d6/v1/verifier_token/verifier_token_composition_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::sim::progression::d6::v1::product_trust {

bool detail::derive_sav004_source_pins_v1(
    const CampaignStateImage& campaign, detail::Sav004SourcePinsV1& output) noexcept {
  const auto product = universe::progression::d5_live_product_contract();
  const auto& anchor = campaign.d4_anchor;
  if (anchor.configuration.content_setup.catalog_digest == 0U ||
      anchor.configuration.content_setup.catalog_digest != product.content_head ||
      anchor.environment.content_setup != anchor.configuration.content_setup ||
      campaign.worldgen_link.content_head != product.content_head ||
      campaign.worldgen_link.content_head !=
          anchor.configuration.content_setup.catalog_digest)
    return false;
  std::uint64_t climate_pin = 0U;
  if (anchor.d4.climate.enabled) {
    if (anchor.environment.climate_gameplay_contract_version == 0U ||
        anchor.environment.climate_manifest_schema_version == 0U ||
        anchor.environment.climate_manifest_digest == 0U ||
        anchor.d4.climate.state_id == 0U || anchor.d4.climate.generation == 0U ||
        anchor.d4.climate.output_digest == 0U || anchor.d4.climate.seed == 0U ||
        anchor.d4.climate.context.universe_id != anchor.environment.universe_id ||
        anchor.d4.climate.context.world_id != anchor.environment.world_id ||
        // Climate evolves against its admitted climate-topology epoch; this
        // is not the D4 seam-registry head. Both are already committed by the
        // immutable campaign/environment root, so forcing equality rejects a
        // valid climate save. Only a missing climate context is malformed.
        anchor.d4.climate.context.topology_head == 0U)
      return false;
    climate_pin = anchor.environment.climate_manifest_digest;
  } else if (anchor.environment.climate_gameplay_contract_version != 0U ||
             anchor.environment.climate_manifest_schema_version != 0U ||
             anchor.environment.climate_manifest_digest != 0U) {
    return false;
  }
  output = {.lore_pin = anchor.configuration.content_setup.catalog_digest,
            .climate_pin = climate_pin};
  return true;
}

namespace {

namespace high_migration = persistence::migrations::high_dimensions;
namespace production = universe::progression::production::v1;
namespace substrate = universe::worldgen::high_dimensions::v1;
namespace token = verifier_token;

constexpr std::uint64_t kAuthorityContractId = UINT64_C(0x4436505452555354);  // D6TRUST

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

[[nodiscard]] bool same_attestation(
    const high_dimensions::HighDimensionExternalAttestation& left,
    const high_dimensions::HighDimensionExternalAttestation& right) noexcept {
  return left.version == right.version &&
         left.predecessor_dimension == right.predecessor_dimension &&
         left.predecessor_schema_digest == right.predecessor_schema_digest &&
         left.predecessor_heads == right.predecessor_heads &&
         left.predecessor_completion_provenance_digest ==
             right.predecessor_completion_provenance_digest &&
         left.predecessor_completion_issuance_sequence ==
             right.predecessor_completion_issuance_sequence &&
         left.predecessor_campaign_version == right.predecessor_campaign_version &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.predecessor_d5_image_digest ==
             right.predecessor_d5_image_digest &&
         left.source_document_digest == right.source_document_digest &&
         left.prior_policy_digest == right.prior_policy_digest &&
         left.prior_policy_evidence_head == right.prior_policy_evidence_head &&
         left.completion_event_identity == right.completion_event_identity &&
         left.completion_event_version == right.completion_event_version &&
         left.committed_tick == right.committed_tick &&
         left.prior_session_head == right.prior_session_head &&
         left.actor_identity == right.actor_identity &&
         left.actor_class == right.actor_class &&
         left.actor_node_id == right.actor_node_id &&
         left.actor_state_head == right.actor_state_head &&
         left.actor_energy == right.actor_energy &&
         left.actor_cooldown_until_tick == right.actor_cooldown_until_tick &&
         left.attestation_digest == right.attestation_digest;
}

[[nodiscard]] substrate::ChunkRequestV1 make_product_chunk_request(
    const substrate::HighDimensionWorldManifestV1& manifest) noexcept {
  substrate::ChunkRequestV1 request{};
  request.key = {
      .universe_seed = UINT64_C(0x443643414d505231),  // D6CAMPR1: campaign owner
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = manifest.session_entry_schema.world_id,
      .world_ordinal = 1U,
      .dimension = kD6Dimension,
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

[[nodiscard]] bool validate_campaign_provenance(
    const CampaignStateImage& campaign) noexcept {
  if (campaign.version != kCampaignStateImageVersion ||
      campaign.phase != CampaignPhase::D5 || campaign.campaign_hash == 0U ||
      !campaign.d5.active || !campaign.d5.objective_complete ||
      campaign.d5.image_digest == 0U ||
      campaign.d5.image_digest != compute_d5_session_state_image_digest(campaign.d5) ||
      campaign.version != kCampaignStateImageVersion ||
      !campaign.completion_provenance.issued ||
      campaign.completion_provenance.issuance_sequence != 1U ||
      validate_d4_completion_attestation(campaign.d4_anchor, campaign.completion) !=
          D4CompletionValidationStatus::Valid)
    return false;
  const auto policy = universe::progression::make_d5_live_product_fixture();
  universe::progression::MandatoryAxisAdmission admission{};
  return universe::progression::mandatory_axis_policy_equal(campaign.policy, policy) &&
         campaign.policy.policy_digest == policy.policy_digest &&
         campaign.d5.policy_digest == policy.policy_digest &&
         universe::progression::admit_mandatory_axis_policy(policy, admission) ==
             universe::progression::MandatoryAxisStatus::Valid &&
         campaign.migration_receipt.destination_digest ==
             campaign.d5.migration_destination_digest &&
         campaign.d4_anchor.configuration.session_id != 0U;
}

[[nodiscard]] bool derive_sav004(
    const CampaignStateImage& campaign,
    const production::D6ProductionPolicyV1& production_policy,
    high_migration::MigrationResult& output) noexcept {
  const auto d5_policy = universe::progression::make_d5_live_product_fixture();
  detail::Sav004SourcePinsV1 pins{};
  if (!detail::derive_sav004_source_pins_v1(campaign, pins)) return false;

  high_migration::SessionDocument source{};
  source.contract = {
      .coordinate_schema = d5_policy.successor_schema,
      .heads = {.universe_head = d5_policy.heads.universe_head,
                .topology_head = d5_policy.heads.topology_head,
                .law_head = d5_policy.heads.law_head,
                .content_head = d5_policy.heads.content_head}};
  source.records.push_back(
      {.kind = high_migration::SessionRecordKind::Actor,
       .identity = campaign.d5.actor.actor_id,
       .axes = campaign.d5.actor.position.axes,
       .edge_progress = campaign.d5.actor.position.edge_progress,
       .state_identity = campaign.d5.actor.node_id,
       .reference_identity = campaign.d5.actor.actor_class,
       .causal_head = campaign.d5.actor.state_head,
       .resource_quantity = campaign.d5.actor.energy,
       .lore_pin = pins.lore_pin,
       .climate_pin = pins.climate_pin});
  std::vector<std::byte> source_bytes{};
  if (high_migration::encode_document(source, source_bytes) !=
      high_migration::MigrationError::None)
    return false;
  high_migration::MigrationResult candidate{};
  const high_migration::MigrationRequest migration_request{
      .expected_source = source.contract,
      .policy = &production_policy.policy,
      .admission = &production_policy.admission};
  if (high_migration::migrate_one_dimension(source_bytes, migration_request,
                                            candidate) !=
          high_migration::MigrationError::None ||
      candidate.original_bytes.empty() || candidate.successor_bytes.empty() ||
      candidate.original_bytes.size() >
          high_migration::kMaximumHighDimensionMigrationBytes ||
      candidate.successor_bytes.size() >
          high_migration::kMaximumHighDimensionMigrationBytes ||
      candidate.receipt.source_digest !=
          high_migration::document_digest(candidate.original_bytes) ||
      candidate.receipt.destination_digest !=
          high_migration::document_digest(candidate.successor_bytes))
    return false;
  output = std::move(candidate);
  return true;

}

[[nodiscard]] bool copy_climate_setup(
    const std::shared_ptr<const persistence::ResumableClimateSetup>& source,
    std::shared_ptr<const ::latticewake::sim::D4ResumableClimateSetupImage>&
        output) noexcept {
  if (source == nullptr ||
      source->emitted_event_count > source->emitted_events.size()) {
    return false;
  }
  const auto manifest = universe::climate::make_climate_manifest(source->manifest);
  if (manifest.status != universe::climate::ManifestStatus::Valid ||
      !manifest.manifest.has_value() ||
      manifest.manifest->canonical_digest != source->manifest_digest) {
    return false;
  }
  try {
    auto candidate = std::make_shared<::latticewake::sim::D4ResumableClimateSetupImage>();
    candidate->manifest = source->manifest;
    candidate->evolution_contract_version = source->evolution_contract_version;
    candidate->manifest_digest = source->manifest_digest;
    candidate->input_digest = source->input_digest;
    candidate->output_digest = source->output_digest;
    candidate->universe_tick = source->universe_tick;
    candidate->deterministic_seed = source->deterministic_seed;
    candidate->scalar_cpu_fallback_complete = source->scalar_cpu_fallback_complete;
    candidate->emitted_event_count = source->emitted_event_count;
    for (std::size_t index = 0U; index < candidate->emitted_event_count; ++index) {
      candidate->emitted_events[index] = source->emitted_events[index];
    }
    output = std::move(candidate);
    return true;
  } catch (const std::bad_alloc&) {
    return false;
  }
}

[[nodiscard]] bool same_migration(
    const high_migration::MigrationResult& left,
    const high_migration::MigrationResult& right) noexcept {
  return left.receipt == right.receipt &&
         left.original_bytes == right.original_bytes &&
         left.successor_bytes == right.successor_bytes;
}

struct FrozenCompositionV1 final {
  ::latticewake::sim::Simulation* simulation = nullptr;
  CampaignStateImage campaign{};
  D6ProgressionProposalV1 proposal{};
  token::VerifierTokenIdentityV1 identity{};
  std::uint64_t minimum_simulation_tick = 0U;
  std::uint64_t last_simulation_tick = 0U;
  std::uint64_t authority_head = 0U;
  bool callback_window_open = false;
};

static_assert(sizeof(FrozenCompositionV1) <=
                  kD6ProductTrustMaximumResidentBytesV1,
              "D6 product trust composition must stay fixed and bounded");

// This comparison binds the activation callback to a D5 campaign-owned
// false->true record that was already independently replayed before it was
// frozen.  It intentionally does not derive an authority claim from the D6
// proposal: proposal equality merely detects an altered activation input.
[[nodiscard]] bool attestation_matches_issued_completion(
    const FrozenCompositionV1& context,
    const high_dimensions::HighDimensionExternalAttestation& attestation) noexcept {
  const auto& campaign = context.campaign;
  const auto& issued = campaign.completion_provenance;
  return issued.version == kD5CompletionProvenanceVersionV1 && issued.issued &&
         issued.issuance_sequence == 1U && issued.provenance_digest != 0U &&
         issued.session_id == context.identity.session_id &&
         issued.predecessor_campaign_version != 0U &&
         issued.predecessor_campaign_hash != 0U &&
         issued.d5_image_digest == campaign.d5.image_digest &&
         issued.d5_canonical_head == campaign.d5.canonical_head &&
         issued.d5_committed_tick == campaign.d5.tick &&
         issued.d5_actor_identity == campaign.d5.actor.actor_id &&
         attestation.predecessor_completion_provenance_digest ==
             issued.provenance_digest &&
         attestation.predecessor_completion_issuance_sequence ==
             issued.issuance_sequence &&
         attestation.predecessor_campaign_version == campaign.version &&
         attestation.predecessor_campaign_hash == campaign.campaign_hash &&
         attestation.predecessor_d5_image_digest == campaign.d5.image_digest &&
         attestation.completion_event_identity == issued.completion_event_identity &&
         attestation.completion_event_version == issued.completion_event_version &&
         attestation.committed_tick == issued.d5_committed_tick &&
         attestation.prior_session_head == issued.d5_canonical_head &&
         attestation.actor_identity == issued.d5_actor_identity &&
         attestation.actor_class == campaign.d5.actor.actor_class &&
         attestation.actor_node_id == campaign.d5.actor.node_id &&
         attestation.actor_state_head == campaign.d5.actor.state_head &&
         attestation.actor_energy == campaign.d5.actor.energy &&
         attestation.actor_cooldown_until_tick ==
             campaign.d5.actor.cooldown_until_tick &&
         context.authority_head == campaign.campaign_hash;
}

[[nodiscard]] bool sample_simulation_tick(std::uint64_t& out_tick,
                                          void* raw_context) noexcept {
  auto* context = static_cast<FrozenCompositionV1*>(raw_context);
  if (context == nullptr || !context->callback_window_open ||
      context->simulation == nullptr ||
      context->simulation->session_id() != context->identity.session_id ||
      context->simulation->campaign_phase() != CampaignPhase::D5 ||
      context->simulation->campaign_hash() !=
          context->identity.predecessor_campaign_hash)
    return false;
  const auto tick = context->simulation->tick();
  if (tick < context->minimum_simulation_tick ||
      tick < context->last_simulation_tick ||
      context->minimum_simulation_tick != context->campaign.d5.tick ||
      context->campaign.completion_provenance.d5_committed_tick !=
          context->campaign.d5.tick)
    return false;
  context->last_simulation_tick = tick;
  out_tick = tick;
  return true;
}

[[nodiscard]] bool verify_frozen_completion(
    const high_dimensions::HighDimensionExternalAttestation& attestation,
    high_dimensions::HighDimensionAttestationVerification& verification,
    void* raw_context) noexcept {
  auto* context = static_cast<FrozenCompositionV1*>(raw_context);
  if (context == nullptr || !context->callback_window_open ||
      !same_attestation(attestation,
                        context->proposal.predecessor_external_attestation) ||
      !attestation_matches_issued_completion(*context, attestation))
    return false;
  verification.accepted = true;
  verification.authority_contract_id = kAuthorityContractId;
  verification.authority_head = context->authority_head;
  verification.attestation_digest = attestation.attestation_digest;
  return true;
}

struct ActivationBridgeContextV1 final {
  FrozenCompositionV1* frozen = nullptr;
  token::VerifierTokenHandleV1 handle = 0U;
};

[[nodiscard]] bool verify_activation_bridge(
    const high_dimensions::HighDimensionExternalAttestation& attestation,
    high_dimensions::HighDimensionAttestationVerification& verification,
    void* raw_context) noexcept {
  auto* bridge = static_cast<ActivationBridgeContextV1*>(raw_context);
  if (bridge == nullptr || bridge->frozen == nullptr || bridge->handle == 0U ||
      !bridge->frozen->callback_window_open ||
      !same_attestation(attestation,
                        bridge->frozen->proposal.predecessor_external_attestation))
    return false;
  token::VerifierTokenObservationV1 observation{};
  observation.identity = bridge->frozen->identity;
  token::VerifierTokenVerificationReceiptV1 receipt{};
  const auto status = token::VerifierTokenRegistryV1::instance().verify_v1(
      bridge->handle, observation, receipt);
  if (status != token::VerifierTokenStatusV1::Ok || !receipt.callback_invoked ||
      !receipt.accepted || receipt.remaining_uses != 0U ||
      receipt.authority_contract_id != kAuthorityContractId ||
      receipt.authority_head != bridge->frozen->authority_head ||
      receipt.attestation_digest != attestation.attestation_digest)
    return false;
  verification.accepted = true;
  verification.authority_contract_id = receipt.authority_contract_id;
  verification.authority_head = receipt.authority_head;
  verification.attestation_digest = receipt.attestation_digest;
  return true;
}

[[nodiscard]] D6ProductTrustCutoverStatusV1 map_cutover_status(
    const D5ToD6CutoverStatus status) noexcept {
  switch (status) {
    case D5ToD6CutoverStatus::CutOver:
      return D6ProductTrustCutoverStatusV1::CutOver;
    case D5ToD6CutoverStatus::AlreadyInD6:
      return D6ProductTrustCutoverStatusV1::AlreadyInD6;
    case D5ToD6CutoverStatus::Cancelled:
      return D6ProductTrustCutoverStatusV1::Cancelled;
    case D5ToD6CutoverStatus::D5NotActive:
      return D6ProductTrustCutoverStatusV1::D5NotActive;
    case D5ToD6CutoverStatus::D5ObjectiveIncomplete:
      return D6ProductTrustCutoverStatusV1::D5ObjectiveIncomplete;
    case D5ToD6CutoverStatus::InvalidProductionPolicy:
      return D6ProductTrustCutoverStatusV1::PolicyRejected;
    case D5ToD6CutoverStatus::AllocationFailure:
      return D6ProductTrustCutoverStatusV1::AllocationFailure;
    default:
      return D6ProductTrustCutoverStatusV1::CutoverRejected;
  }
}

}  // namespace

D6ProductTrustCutoverStatusV1 cut_over_to_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const D6ProductTrustCutoverRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept {
  if (request.cancellation_requested)
    return D6ProductTrustCutoverStatusV1::Cancelled;
  if (simulation.campaign_phase() == CampaignPhase::D6)
    return D6ProductTrustCutoverStatusV1::AlreadyInD6;
  if (simulation.campaign_phase() != CampaignPhase::D5)
    return D6ProductTrustCutoverStatusV1::D5NotActive;

  try {
    CampaignStateImage campaign{};
    if (!simulation.export_campaign_state(campaign))
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    if (!campaign.d5.objective_complete)
      return D6ProductTrustCutoverStatusV1::D5ObjectiveIncomplete;
    if (!validate_campaign_provenance(campaign))
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;

    D4ToD5CampaignCutover reconstructed{};
    if (reconstructed.import_state(campaign) != CampaignStateImportStatus::Imported)
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    D5SessionStateImage reconstructed_d5{};
    if (!reconstructed.d5_session().export_state(reconstructed_d5) ||
        !same_d5_image(reconstructed_d5, campaign.d5))
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    const auto* issued = reconstructed.completion_provenance();
    if (issued == nullptr || issued->issuance_sequence != 1U ||
        issued->provenance_digest != campaign.completion_provenance.provenance_digest ||
        issued->predecessor_campaign_hash !=
            campaign.completion_provenance.predecessor_campaign_hash) {
      return D6ProductTrustCutoverStatusV1::CompletionProvenanceUnavailable;
    }

    production::D6ProductionPolicyV1 production_policy{};
    if (production::build_d6_production_policy_v1({}, production_policy) !=
            production::D6ProductionStatusV1::Valid ||
        production::admit_d6_production_policy_v1(production_policy) !=
            production::D6ProductionStatusV1::Valid)
      return D6ProductTrustCutoverStatusV1::PolicyRejected;

    high_migration::MigrationResult migration{};
    if (!derive_sav004(campaign, production_policy, migration))
      return D6ProductTrustCutoverStatusV1::Sav004ProvenanceRejected;

    const auto d5_policy = universe::progression::make_d5_live_product_fixture();
    universe::progression::MandatoryAxisAdmission d5_admission{};
    if (universe::progression::admit_mandatory_axis_policy(d5_policy,
                                                             d5_admission) !=
        universe::progression::MandatoryAxisStatus::Valid)
      return D6ProductTrustCutoverStatusV1::PolicyRejected;
    std::atomic_bool cancelled{false};
    D6ProgressionProposalV1 proposal{};
    const D6ProgressionRequestV1 seal_request{
        .d5_authority = &reconstructed.d5_session(),
        .completed_campaign = &campaign,
        .d5_policy = &d5_policy,
        .d5_admission = &d5_admission,
        .migration = &migration,
        .d6_policy = &production_policy.policy,
        .d6_admission = &production_policy.admission,
        .substrate_manifest = &production_policy.substrate,
        .chunk_request = make_product_chunk_request(production_policy.substrate),
        .actor_identity = campaign.d5.actor.actor_id,
        .cancel_requested = &cancelled,
        .cancel_after_work_units = request.cancel_after_work_units,
        .worker_count_hint = request.worker_count_hint};
    const auto sealed = seal_d5_to_d6(seal_request, proposal);
    if (sealed == D6ProgressionStatus::Cancelled)
      return D6ProductTrustCutoverStatusV1::Cancelled;
    if (sealed != D6ProgressionStatus::Sealed)
      return D6ProductTrustCutoverStatusV1::ProposalRejected;

    FrozenCompositionV1 frozen{};
    frozen.simulation = &simulation;
    frozen.campaign = campaign;
    frozen.proposal = proposal;
    frozen.minimum_simulation_tick = simulation.tick();
    frozen.last_simulation_tick = frozen.minimum_simulation_tick;
    // CampaignStateImage's hash is the canonical post-completion head.  It is
    // issued by the campaign root and is not a product-composition digest.
    frozen.authority_head = campaign.campaign_hash;
    if (frozen.authority_head == 0U ||
        frozen.minimum_simulation_tick != campaign.d5.tick ||
        campaign.completion_provenance.d5_committed_tick != campaign.d5.tick ||
        simulation.campaign_hash() != campaign.campaign_hash)
      return D6ProductTrustCutoverStatusV1::TickGenerationRejected;
    frozen.identity = {
        .session_id = campaign.d4_anchor.configuration.session_id,
        .predecessor_campaign_hash = campaign.campaign_hash,
        .predecessor_d5_image_digest = campaign.d5.image_digest,
        .migration_source_digest = migration.receipt.source_digest,
        .migration_destination_digest = migration.receipt.destination_digest,
        .policy_digest = proposal.successor_policy_digest,
        .policy_evidence_head = proposal.successor_policy_evidence_head,
        .substrate_manifest_digest = proposal.substrate.manifest_digest,
        .substrate_chunk_digest = proposal.substrate.chunk_digest,
        .substrate_evidence_head = proposal.substrate.chunk_evidence_head,
        .external_authority_contract_id = kAuthorityContractId,
        .external_authority_head = frozen.authority_head,
        .external_attestation = proposal.predecessor_external_attestation};

    frozen.callback_window_open = true;
    token::D6SessionCompositionRootV1 token_root{};
    token::VerifierTokenHandleV1 handle = 0U;
    const token::VerifierTokenRegistrationV1 registration{
        .identity = frozen.identity,
        .expires_at_tick = frozen.minimum_simulation_tick,
        .use_mode = token::VerifierTokenUseModeV1::OneShot,
        .lease_uses = 1U,
        .verifier = verify_frozen_completion,
        .verifier_context = &frozen,
        .trusted_live_tick_provider = sample_simulation_tick,
        .trusted_live_tick_context = &frozen};
    if (token_root.activate_v1(registration, handle) != token::VerifierTokenStatusV1::Ok ||
        handle == 0U) {
      frozen.callback_window_open = false;
      return D6ProductTrustCutoverStatusV1::TokenRegistrationRejected;
    }
    ActivationBridgeContextV1 bridge{.frozen = &frozen, .handle = handle};
    const D5ToD6CutoverRequest activation{
        .migration = &migration,
        .verifier = verify_activation_bridge,
        .verifier_context = &bridge,
        .cancellation_requested = false,
        .cancel_after_work_units = request.cancel_after_work_units,
        .worker_count_hint = request.worker_count_hint};
    const auto activated = simulation.cut_over_to_d6(activation);
    frozen.callback_window_open = false;
    (void)token_root.close_v1();  // consumed token returns InvalidHandle by design.
    if (activated != D5ToD6CutoverStatus::CutOver)
      return map_cutover_status(activated);

    D6ProductTrustCutoverReceiptV1 candidate{};
    candidate.session_id = frozen.identity.session_id;
    candidate.predecessor_campaign_hash = campaign.campaign_hash;
    candidate.predecessor_d5_image_digest = campaign.d5.image_digest;
    candidate.sav004 = migration.receipt;
    candidate.proposal_digest = proposal.proposal_digest;
    candidate.authority_contract_id = kAuthorityContractId;
    candidate.authority_head = frozen.authority_head;
    candidate.sampled_simulation_tick = frozen.last_simulation_tick;
    candidate.one_shot_token_consumed = true;
    output = candidate;
    return D6ProductTrustCutoverStatusV1::CutOver;
  } catch (const std::bad_alloc&) {
    return D6ProductTrustCutoverStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D6ProductTrustCutoverStatusV1::AllocationFailure;
  }
}

D6ProductTrustCutoverStatusV1 import_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const ::latticewake::persistence::d6::v1::D6PersistencePackageV1& package,
    const D6ProductTrustColdImportRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept {
  using ImportStatus = D6CampaignImportStatus;
  if (request.cancellation_requested)
    return D6ProductTrustCutoverStatusV1::Cancelled;
  if (simulation.campaign_phase() == CampaignPhase::D6)
    return D6ProductTrustCutoverStatusV1::AlreadyInD6;
  // A cold package is a replacement of an untouched target.  Permitting it
  // to replace a live D5 root would make cancellation/rollback ambiguous.
  if (simulation.campaign_phase() != CampaignPhase::D4)
    return D6ProductTrustCutoverStatusV1::D5NotActive;
  try {
    if (package.version != persistence::d6::v1::kD6PersistenceWireVersion ||
        package.migration.receipt != package.state.migration ||
        package.migration.original_bytes.empty() ||
        package.migration.successor_bytes.empty() ||
        package.predecessor_save.empty()) {
      return D6ProductTrustCutoverStatusV1::MigrationRejected;
    }

    persistence::ResumableSave predecessor{};
    if (persistence::decode_resumable_save(package.predecessor_save, predecessor) !=
            persistence::ArtifactError::None ||
        predecessor.phase != CampaignPhase::D5 ||
        predecessor.campaign_state == nullptr ||
        predecessor.campaign_state->version != kCampaignStateImageVersion ||
        predecessor.campaign_state->campaign_hash == 0U ||
        predecessor.campaign_state->campaign_hash !=
            package.state.predecessor_campaign_hash ||
        predecessor.campaign_state->d5.image_digest !=
            package.state.predecessor_d5_image_digest ||
        predecessor.base_state.state_digest !=
            predecessor.campaign_state->d4_anchor.state_digest) {
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    }
    const CampaignStateImage campaign = *predecessor.campaign_state;
    if (!validate_campaign_provenance(campaign))
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;

    std::shared_ptr<const ::latticewake::sim::D4ResumableClimateSetupImage>
        climate_setup{};
    const bool climate_enabled = campaign.d4_anchor.d4.climate.enabled;
    if (climate_enabled != static_cast<bool>(predecessor.climate_setup) ||
        (climate_enabled &&
         !copy_climate_setup(predecessor.climate_setup, climate_setup))) {
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    }

    // Re-admit the exact embedded completed-D5 authority into an isolated,
    // heap-owned same-configuration candidate. The later raw import builds a
    // second candidate for `simulation`; this staging authority is never
    // published and is only the phase-aware tick source for the verifier
    // token. Heap ownership keeps the substantial Simulation state out of the
    // import frame and makes allocation failure an atomic rejection.
    auto staged = simulation.make_d6_cold_staging_candidate();
    if (staged == nullptr ||
        staged->import_campaign_state(campaign) != CampaignStateImportStatus::Imported)
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    CampaignStateImage staged_campaign{};
    if (!staged->export_campaign_state(staged_campaign) ||
        staged_campaign.campaign_hash != campaign.campaign_hash ||
        !same_d5_image(staged_campaign.d5, campaign.d5)) {
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    }

    production::D6ProductionPolicyV1 production_policy{};
    if (production::build_d6_production_policy_v1({}, production_policy) !=
            production::D6ProductionStatusV1::Valid ||
        production::admit_d6_production_policy_v1(production_policy) !=
            production::D6ProductionStatusV1::Valid) {
      return D6ProductTrustCutoverStatusV1::PolicyRejected;
    }
    high_migration::MigrationResult migration{};
    if (!derive_sav004(campaign, production_policy, migration) ||
        !same_migration(migration, package.migration)) {
      return D6ProductTrustCutoverStatusV1::MigrationRejected;
    }
    const auto d5_policy = universe::progression::make_d5_live_product_fixture();
    universe::progression::MandatoryAxisAdmission d5_admission{};
    if (universe::progression::admit_mandatory_axis_policy(d5_policy,
                                                             d5_admission) !=
        universe::progression::MandatoryAxisStatus::Valid) {
      return D6ProductTrustCutoverStatusV1::PolicyRejected;
    }
    D4ToD5CampaignCutover reconstructed{};
    if (reconstructed.import_state(campaign) != CampaignStateImportStatus::Imported)
      return D6ProductTrustCutoverStatusV1::ProvenanceRejected;
    std::atomic_bool cancelled{false};
    D6ProgressionProposalV1 proposal{};
    const D6ProgressionRequestV1 seal_request{
        .d5_authority = &reconstructed.d5_session(),
        .completed_campaign = &campaign,
        .d5_policy = &d5_policy,
        .d5_admission = &d5_admission,
        .migration = &migration,
        .d6_policy = &production_policy.policy,
        .d6_admission = &production_policy.admission,
        .substrate_manifest = &production_policy.substrate,
        .chunk_request = make_product_chunk_request(production_policy.substrate),
        .actor_identity = campaign.d5.actor.actor_id,
        .cancel_requested = &cancelled,
        .cancel_after_work_units = request.cancel_after_work_units,
        .worker_count_hint = request.worker_count_hint};
    const auto sealed = seal_d5_to_d6(seal_request, proposal);
    if (sealed == D6ProgressionStatus::Cancelled)
      return D6ProductTrustCutoverStatusV1::Cancelled;
    if (sealed != D6ProgressionStatus::Sealed ||
        proposal.proposal_digest != package.state.proposal_digest ||
        proposal.migration != package.state.migration) {
      return D6ProductTrustCutoverStatusV1::ProposalRejected;
    }

    FrozenCompositionV1 frozen{};
    frozen.simulation = staged.get();
    frozen.campaign = campaign;
    frozen.proposal = proposal;
    frozen.minimum_simulation_tick = staged->tick();
    frozen.last_simulation_tick = frozen.minimum_simulation_tick;
    frozen.authority_head = campaign.campaign_hash;
    if (frozen.authority_head == 0U ||
        frozen.minimum_simulation_tick != campaign.d5.tick ||
        campaign.completion_provenance.d5_committed_tick != campaign.d5.tick ||
        staged->campaign_hash() != campaign.campaign_hash) {
      return D6ProductTrustCutoverStatusV1::TickGenerationRejected;
    }
    frozen.identity = {
        .session_id = campaign.d4_anchor.configuration.session_id,
        .predecessor_campaign_hash = campaign.campaign_hash,
        .predecessor_d5_image_digest = campaign.d5.image_digest,
        .migration_source_digest = migration.receipt.source_digest,
        .migration_destination_digest = migration.receipt.destination_digest,
        .policy_digest = proposal.successor_policy_digest,
        .policy_evidence_head = proposal.successor_policy_evidence_head,
        .substrate_manifest_digest = proposal.substrate.manifest_digest,
        .substrate_chunk_digest = proposal.substrate.chunk_digest,
        .substrate_evidence_head = proposal.substrate.chunk_evidence_head,
        .external_authority_contract_id = kAuthorityContractId,
        .external_authority_head = frozen.authority_head,
        .external_attestation = proposal.predecessor_external_attestation};
    frozen.callback_window_open = true;
    token::D6SessionCompositionRootV1 token_root{};
    token::VerifierTokenHandleV1 handle = 0U;
    const token::VerifierTokenRegistrationV1 registration{
        .identity = frozen.identity,
        .expires_at_tick = frozen.minimum_simulation_tick,
        .use_mode = token::VerifierTokenUseModeV1::OneShot,
        .lease_uses = 1U,
        .verifier = verify_frozen_completion,
        .verifier_context = &frozen,
        .trusted_live_tick_provider = sample_simulation_tick,
        .trusted_live_tick_context = &frozen};
    if (token_root.activate_v1(registration, handle) != token::VerifierTokenStatusV1::Ok ||
        handle == 0U) {
      frozen.callback_window_open = false;
      return D6ProductTrustCutoverStatusV1::TokenRegistrationRejected;
    }
    ActivationBridgeContextV1 bridge{.frozen = &frozen, .handle = handle};
    const auto imported = simulation.import_d6_campaign_state(
        campaign, package.state,
        {.migration = &migration,
         .verifier = verify_activation_bridge,
         .verifier_context = &bridge,
         .predecessor_climate_setup = std::move(climate_setup),
         .cancellation_requested = false,
         .cancel_after_work_units = request.cancel_after_work_units,
         .worker_count_hint = request.worker_count_hint});
    frozen.callback_window_open = false;
    (void)token_root.close_v1();
    if (imported == ImportStatus::Cancelled)
      return D6ProductTrustCutoverStatusV1::Cancelled;
    if (imported == ImportStatus::AllocationFailure)
      return D6ProductTrustCutoverStatusV1::AllocationFailure;
    if (imported != ImportStatus::Imported)
      return D6ProductTrustCutoverStatusV1::CutoverRejected;

    D6ProductTrustCutoverReceiptV1 candidate{};
    candidate.session_id = frozen.identity.session_id;
    candidate.predecessor_campaign_hash = campaign.campaign_hash;
    candidate.predecessor_d5_image_digest = campaign.d5.image_digest;
    candidate.sav004 = migration.receipt;
    candidate.proposal_digest = proposal.proposal_digest;
    candidate.authority_contract_id = kAuthorityContractId;
    candidate.authority_head = frozen.authority_head;
    candidate.sampled_simulation_tick = frozen.last_simulation_tick;
    candidate.one_shot_token_consumed = true;
    output = candidate;
    return D6ProductTrustCutoverStatusV1::CutOver;
  } catch (const std::bad_alloc&) {
    return D6ProductTrustCutoverStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D6ProductTrustCutoverStatusV1::AllocationFailure;
  }
}

}  // namespace latticewake::sim::progression::d6::v1::product_trust
