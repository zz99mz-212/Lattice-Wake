#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

#include "content/catalog/d4_fixture.hpp"
#include "persistence/migrations/d4_to_d5.hpp"
#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/tick/simulation.hpp"
#include "sim/progression/d6/v1/d6_progression_adapter_v1.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace checkpoint = latticewake::sim::checkpoint;
namespace catalog = latticewake::content::catalog;
namespace sim = latticewake::sim;
namespace d5 = latticewake::sim::progression;
namespace d6 = latticewake::sim::progression::d6::v1;
namespace migration = latticewake::persistence::migrations;
namespace high_migration = latticewake::persistence::migrations::high_dimensions;
namespace progression = latticewake::universe::progression;
namespace high = latticewake::universe::progression::high_dimensions;
namespace high_session = latticewake::sim::progression::high_dimensions;
namespace production = latticewake::universe::progression::production::v1;
namespace substrate = latticewake::universe::worldgen::high_dimensions::v1;
namespace worldgen = latticewake::universe::worldgen;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

const progression::MandatoryAxisPolicy &d5_policy() {
  static const auto value = progression::make_d5_live_product_fixture();
  return value;
}

const progression::MandatoryAxisAdmission &d5_admission() {
  static const auto value = [] {
    progression::MandatoryAxisAdmission admission{};
    (void)progression::admit_mandatory_axis_policy(d5_policy(), admission);
    return admission;
  }();
  return value;
}

d5::D5ProjectionAcceptance d5_projection() {
  return {.version = 1U,
          .schema_id = d5_policy().projection.schema_id,
          .hidden_axis_mask = d5_policy().projection.hidden_axis_mask,
          .route_preview_capacity =
              d5_policy().projection.required_route_previews,
          .disclosure_flags = d5_policy().projection.disclosure_flags};
}

catalog::Catalog admitted_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "D4 catalog admits for completed campaign fixture");
  return result;
}

sim::D4ContentSetup content_setup(const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) == catalog::AdmissionStatus::Valid,
         "D4 catalog canonicalizes for completed campaign fixture");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = value.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = sim::D4ContentControl::Q,
                                .action = sim::ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::W,
                                .action = sim::ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::D,
                                .action = sim::ActionKind::CausalBandage,
                                .content_entry = 1U}}}};
}

struct WorldgenEvidence final {
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};

WorldgenEvidence worldgen_evidence(const catalog::Catalog& catalog_value) {
  const auto contract = progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = d5_policy().successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  WorldgenEvidence result{};
  const worldgen::ProgressionProof proof{.d5_policy = &d5_policy()};
  expect(worldgen::generate_world_candidate(request, catalog_value, proof,
                                             result.candidate) ==
             worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, catalog_value, proof,
                                             result.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "D5 worldgen evidence admits for completed campaign fixture");
  return result;
}

sim::Command objective_command(const checkpoint::CanonicalBaseState& source,
                               std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind kind) {
  sim::Command command{.session_id = 9001U,
                       .target_tick = tick,
                       .issuer_id = actor,
                       .issuer_sequence = sequence,
                       .kind = kind,
                       .actor_id = actor,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  sim::encode_action_payload(command, sim::ObjectivePayload{
                                         .objective_id = source.d4.encounter.objective_id,
                                         .objective_head = source.d4.encounter.objective_head});
  return command;
}

void complete_d4(sim::Simulation& simulation) {
  sim::checkpoint::CanonicalBaseState state{};
  sim::Command command{.session_id = 9001U, .target_tick = 1U, .issuer_id = 0U,
                       .issuer_sequence = 1U, .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U, .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "completed campaign fixture reaches D4 seam");
  const auto transition = [&](std::uint64_t tick, std::uint64_t sequence) {
    sim::Command value{.session_id = 9001U, .target_tick = tick, .issuer_id = 0U,
                       .issuer_sequence = sequence, .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U, .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
    expect(sim::integration::write_transition_payload(simulation.preview_d4_transition(), value),
           "completed campaign fixture writes D4 seam transition");
    return value;
  };
  command = transition(2U, 2U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "completed campaign fixture settles forward vow");
  command = transition(4U, 3U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "completed campaign fixture settles inverse vow");
  command = {.session_id = 9001U, .target_tick = 6U, .issuer_id = 0U,
             .issuer_sequence = 4U, .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U, .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state),
         "completed campaign fixture returns to D5 ingress");
  command = objective_command(state, 7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state), "completed campaign fixture telegraphs");
  command = objective_command(state, 8U, 0U, 5U, sim::ActionKind::GuardObjective);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state), "completed campaign fixture guards");
  command = objective_command(state, 9U, 1U, 2U, sim::ActionKind::CommitBossStrike);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "completed campaign fixture completes D4 objective");
}

bool complete_d5_route(sim::Simulation& simulation) {
  auto consequence = simulation.campaign_snapshot();
  if (simulation.confront_d5_deception(
          consequence.campaign_hash, consequence.d5_evidence_chain_head) !=
      d5::D5DeceptionStatus::Confronted)
    return false;
  consequence = simulation.campaign_snapshot();
  if (simulation.choose_d5_aftermath(
          d5::D5AftermathChoice::SealWake, consequence.campaign_hash,
          consequence.d5_consequence_head) !=
      d5::D5ConsequenceStatus::Selected)
    return false;
  const auto route = simulation.d5_route_previews()[1U];
  if (!route.ready || simulation.submit_d5_intent({.kind = d5::D5IntentKind::SelectRoute,
                                                   .route_id = route.route_id,
                                                   .authority_head = route.authority_head}).status !=
                         d5::D5IntentStatus::Committed) return false;
  auto snapshot = simulation.campaign_snapshot().d5;
  if (simulation.submit_d5_intent({.kind = d5::D5IntentKind::TraverseOrdinaryEdge,
                                   .route_id = route.route_id,
                                   .transition_id = d5_policy().routes[1U].steps[0U].transition_id,
                                   .authority_head = snapshot.canonical_head}).status !=
      d5::D5IntentStatus::Committed) return false;
  const auto seam = simulation.preview_d5_seam(route.route_id);
  snapshot = simulation.campaign_snapshot().d5;
  if (!seam.ready || simulation.submit_d5_intent({.kind = d5::D5IntentKind::CommitSeam,
                                                  .route_id = route.route_id,
                                                  .transition_id = seam.plan.seam_id,
                                                  .authority_head = snapshot.canonical_head,
                                                  .target_tick = snapshot.tick}).status !=
                         d5::D5IntentStatus::Committed) return false;
  snapshot = simulation.campaign_snapshot().d5;
  return simulation.submit_d5_intent({.kind = d5::D5IntentKind::SettleTransit,
                                      .route_id = route.route_id,
                                      .authority_head = snapshot.canonical_head,
                                      .target_tick = seam.plan.arrival_tick}).status ==
         d5::D5IntentStatus::Committed;
}

struct CompletedCampaign final {
  d5::CampaignStateImage image{};
  d5::D4ToD5CampaignCutover live{};
};

CompletedCampaign completed_campaign() {
  const auto catalog_value = admitted_catalog();
  const auto evidence = worldgen_evidence(catalog_value);
  sim::Simulation simulation({.session_id = 9001U, .master_seed = 9002U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U,
                              .content_setup = content_setup(catalog_value)});
  complete_d4(simulation);
  expect(simulation.cut_over_to_d5({.expected_d4_canonical_hash = simulation.canonical_hash(),
                                    .world_candidate = &evidence.candidate,
                                    .world_admission = &evidence.admission,
                                    .projection = d5_projection()}) ==
             d5::D4ToD5CutoverStatus::CutOver && complete_d5_route(simulation),
         "native campaign fixture completes the D5 objective");
  CompletedCampaign result{};
  expect(simulation.export_campaign_state(result.image) &&
             result.image.version == d5::kCampaignStateImageVersion &&
             result.image.d5.objective_complete &&
             result.live.import_state(result.image) == d5::CampaignStateImportStatus::Imported,
         "completed campaign root cold-imports before D6 sealing");
  return result;
}

substrate::ChunkRequestV1 chunk_request(
    const substrate::HighDimensionWorldManifestV1 &manifest) {
  substrate::ChunkRequestV1 request{};
  request.key = {
      .universe_seed = UINT64_C(0xd600000000000001),
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = UINT64_C(0x574f524c44000006),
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

high_migration::MigrationResult migrate_completed_d5(
    const d5::D5SessionStateImage &image,
    const high::HighDimensionPolicy &d6_policy,
    const high::HighDimensionAdmission &d6_admission,
    const bool alter_source_actor = false) {
  high_migration::SessionDocument source{};
  source.contract = {
      .coordinate_schema = d5_policy().successor_schema,
      .heads = {.universe_head = d5_policy().heads.universe_head,
                .topology_head = d5_policy().heads.topology_head,
                .law_head = d5_policy().heads.law_head,
                .content_head = d5_policy().heads.content_head}};
  high_migration::SessionRecord actor{
      .kind = high_migration::SessionRecordKind::Actor,
      .identity = image.actor.actor_id,
      .axes = image.actor.position.axes,
      .edge_progress = image.actor.position.edge_progress,
      .state_identity = image.actor.node_id,
      .reference_identity = image.actor.actor_class,
      .causal_head = image.actor.state_head,
      .resource_quantity = image.actor.energy,
      .lore_pin = UINT64_C(0xd500000000000001),
      .climate_pin = UINT64_C(0xd500000000000002)};
  if (alter_source_actor)
    ++actor.axes[0];
  source.records.push_back(actor);
  std::vector<std::byte> source_bytes{};
  expect(high_migration::encode_document(source, source_bytes) ==
             high_migration::MigrationError::None,
         "completed D5 SAV-004 source encodes");
  high_migration::MigrationResult result{};
  expect(high_migration::migrate_one_dimension(
             source_bytes,
             {.expected_source = source.contract,
              .policy = &d6_policy,
              .admission = &d6_admission},
             result) == high_migration::MigrationError::None,
         "completed D5 source migrates exactly one dimension");
  return result;
}

bool verifier(
    const high_session::HighDimensionExternalAttestation &attestation,
    high_session::HighDimensionAttestationVerification &output,
    void *context) noexcept {
  const bool accepted = context != nullptr &&
                        *static_cast<const bool *>(context);
  output = {.accepted = accepted,
            .authority_contract_id = UINT64_C(0xd60000000000a001),
            .authority_head = UINT64_C(0xd60000000000a002),
            .attestation_digest = attestation.attestation_digest};
  return accepted;
}

// D4ToD5CampaignCutover keeps this route private because campaign hashing is
// an authority concern.  The hostile fixture below nevertheless needs to
// prove that a forged image is not rejected merely for carrying a stale outer
// checksum.  Keep this test helper byte-for-byte aligned with the current
// canonical route in d4_to_d5_cutover.cpp; it is deliberately not a second
// runtime authority.
std::uint64_t rehash_campaign_for_test(
    const d5::CampaignStateImage &image,
    const d5::D5SessionAuthority &final_session) noexcept {
  constexpr std::uint64_t kOffset = UINT64_C(14695981039346656037);
  constexpr std::uint64_t kPrime = UINT64_C(1099511628211);
  constexpr std::uint64_t kCampaignDomain = UINT64_C(0x4434544f44354331);
  std::uint64_t value = kOffset;
  const auto hash_u64 = [&value](const std::uint64_t input) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      value ^= (input >> shift) & UINT64_C(0xff);
      value *= kPrime;
    }
  };
  const auto &anchor = image.d4_anchor;
  const auto actor_id = anchor.d4.player;
  if (actor_id.slot >= anchor.d4.roster.slots.size()) return 0U;
  const auto &slot = anchor.d4.roster.slots[actor_id.slot];
  if (!slot.occupied || slot.actor.id != actor_id) return 0U;
  const auto &actor = slot.actor;
  const auto hash_actor = [&]() noexcept {
    hash_u64(actor.id.slot);
    hash_u64(actor.id.generation);
    hash_u64(actor.identity.universe_generation);
    hash_u64(actor.identity.spawn_serial);
    hash_u64(actor.content_generation);
    hash_u64(static_cast<std::uint8_t>(actor.archetype.classification));
    hash_u64(actor.archetype.stable_id);
    hash_u64(actor.archetype.generation);
    hash_u64(static_cast<std::uint8_t>(actor.team));
    const auto hash_pool = [&hash_u64](const auto &pool) noexcept {
      hash_u64(static_cast<std::uint32_t>(pool.current.milli_units));
      hash_u64(static_cast<std::uint32_t>(pool.maximum.milli_units));
    };
    hash_pool(actor.resources.vitality);
    hash_pool(actor.resources.stability);
    hash_pool(actor.resources.lattice_energy);
    hash_pool(actor.resources.supplies);
    hash_u64(actor.inventory_count);
    for (const auto &item : actor.inventory) {
      hash_u64(item.item_id);
      hash_u64(item.content_generation);
    }
    hash_u64(actor.status_count);
    for (const auto &status : actor.statuses) {
      hash_u64(static_cast<std::uint8_t>(status.kind));
      hash_u64(static_cast<std::uint8_t>(status.time_basis));
      hash_u64(static_cast<std::uint32_t>(status.intensity.milli_units));
      hash_u64(status.remaining_ticks);
    }
    hash_u64(actor.defeated ? 1U : 0U);
  };

  hash_u64(kCampaignDomain);
  hash_u64(anchor.state_digest);
  hash_u64(anchor.canonical_hash);
  hash_u64(image.completion.attestation_digest);
  hash_u64(image.completion.completion_facts_digest);
  hash_u64(image.policy.policy_digest);
  hash_u64(image.worldgen_link.policy_topology_head);
  hash_u64(image.worldgen_link.world_candidate_digest);
  hash_u64(image.worldgen_link.world_admission_evidence_head);
  hash_u64(image.migration_receipt.source_digest);
  hash_u64(image.migration_receipt.destination_digest);
  hash_u64(image.migration_receipt.mandatory_axis_policy_digest);
  hash_u64(image.migration_receipt.mandatory_axis_evidence_head);
  hash_actor();
  d5::D5SessionStateImage final_state{};
  if (!final_session.export_state(final_state)) return 0U;
  hash_u64(final_state.image_digest);
  if (image.version >= d5::kCampaignStateImageVersionV2) {
    hash_u64(image.version);
    hash_u64(image.completion_provenance.issuance_sequence);
    hash_u64(image.completion_provenance.provenance_digest);
  }
  if (image.version >= d5::kCampaignStateImageVersionV3) {
    hash_u64(image.consequence.continuity_digest);
    hash_u64(image.consequence.admitted_overlay_digest);
    hash_u64(image.consequence.state_digest);
  }
  if (image.version >= d5::kCampaignStateImageVersion) {
    hash_u64(image.deception.evidence_chain_head);
    hash_u64(image.deception.state_digest);
  }
  return value;
}

void test_rehashed_completion_history_tamper_rejects() {
  auto completed = completed_campaign();
  const auto production_policy = production::make_d6_production_policy_v1();
  expect(production::admit_d6_production_policy_v1(production_policy) ==
             production::D6ProductionStatusV1::Valid,
         "production D6 dependency policy admits for rehashed hostile fixture");
  d5::D5SessionStateImage d5_image{};
  expect(completed.live.d5_session().export_state(d5_image),
         "completed D5 state exports for rehashed hostile fixture");
  const auto migration = migrate_completed_d5(
      d5_image, production_policy.policy, production_policy.admission);
  const auto request_chunk = chunk_request(production_policy.substrate);

  auto tampered_campaign = completed.image;
  auto &tampered_pre = tampered_campaign.completion_provenance.pre_completion_state;
  ++tampered_pre.canonical_head;
  tampered_pre.image_digest = d5::compute_d5_session_state_image_digest(tampered_pre);
  auto &tampered_provenance = tampered_campaign.completion_provenance;
  tampered_provenance.provenance_digest =
      d5::compute_d5_completion_provenance_digest_v1(tampered_provenance);
  tampered_campaign.campaign_hash =
      rehash_campaign_for_test(tampered_campaign, completed.live.d5_session());
  expect(tampered_pre.image_digest != 0U &&
             tampered_provenance.provenance_digest != 0U &&
             tampered_provenance.provenance_digest ==
                 d5::compute_d5_completion_provenance_digest_v1(tampered_provenance) &&
             tampered_campaign.campaign_hash != completed.image.campaign_hash &&
             tampered_campaign.campaign_hash ==
                 rehash_campaign_for_test(tampered_campaign, completed.live.d5_session()),
         "hostile completion history recomputes both inner and enclosing witnesses");

  d5::D4ToD5CampaignCutover cold_import{};
  expect(cold_import.import_state(tampered_campaign) ==
             d5::CampaignStateImportStatus::InvalidCompletionProvenance,
         "rehashed pre-completion authority tamper fails cold replay history validation");

  d6::D6ProgressionRequestV1 request{
      .d5_authority = &completed.live.d5_session(),
      .completed_campaign = &tampered_campaign,
      .d5_policy = &d5_policy(),
      .d5_admission = &d5_admission(),
      .migration = &migration,
      .d6_policy = &production_policy.policy,
      .d6_admission = &production_policy.admission,
      .substrate_manifest = &production_policy.substrate,
      .chunk_request = request_chunk,
      .actor_identity = d5_image.actor.actor_id};
  d6::D6ProgressionProposalV1 sentinel{};
  sentinel.actor_identity = 0xfeedU;
  sentinel.proposal_digest = UINT64_C(0xdeadbeef);
  const auto before = sentinel;
  expect(d6::seal_d5_to_d6(request, sentinel) ==
             d6::D6ProgressionStatus::InvalidD5Completion &&
             sentinel.actor_identity == before.actor_identity &&
             sentinel.proposal_digest == before.proposal_digest,
         "seal rejects rehashed hostile completion history atomically");
}

void test_fail_closed_and_atomic_output() {
  d6::D6ProgressionProposalV1 sentinel{};
  sentinel.actor_identity = 91U;
  sentinel.proposal_digest = 92U;
  const auto before = sentinel;
  expect(d6::seal_d5_to_d6({}, sentinel) == d6::D6ProgressionStatus::InvalidRequest &&
             sentinel.actor_identity == before.actor_identity &&
                 sentinel.proposal_digest == before.proposal_digest,
         "missing authority inputs reject without changing output");

  d5::D5SessionAuthority inactive{};
  const auto policy = high::make_high_dimension_fixture(d6::kD6Dimension);
  high::HighDimensionAdmission admission{};
  expect(high::admit_high_dimension_policy(policy, admission) ==
             high::HighDimensionStatus::Valid,
         "stock D6 policy admits for negative controls");
  substrate::HighDimensionWorldManifestV1 manifest{};
  expect(substrate::admit_world_manifest(policy, admission, manifest) ==
             substrate::SubstrateStatusV1::Valid,
         "stock D6 substrate admits for negative controls");
  high_migration::MigrationResult empty_migration{};
  d6::D6ProgressionRequestV1 request{
      .d5_authority = &inactive,
      .d5_policy = &d5_policy(),
      .d5_admission = &d5_admission(),
      .migration = &empty_migration,
      .d6_policy = &policy,
      .d6_admission = &admission,
      .substrate_manifest = &manifest,
      .chunk_request = chunk_request(manifest),
      .actor_identity = 1U};
  expect(d6::seal_d5_to_d6(request, sentinel) ==
             d6::D6ProgressionStatus::InvalidRequest &&
                 sentinel.actor_identity == before.actor_identity &&
                 sentinel.proposal_digest == before.proposal_digest,
         "inactive D5 authority rejects before any successor work");
  std::atomic_bool cancel{true};
  request.cancel_requested = &cancel;
  expect(d6::seal_d5_to_d6(request, sentinel) ==
             d6::D6ProgressionStatus::InvalidRequest &&
                 sentinel.actor_identity == before.actor_identity &&
                 sentinel.proposal_digest == before.proposal_digest,
         "a missing immutable campaign root rejects atomically even when cancelled");
}

void test_schema_dependency_is_explicit() {
  // The shipped high-dimensional fixtures intentionally use a source-local
  // D5 schema.  The adapter must expose that unresolved integration boundary,
  // never silently reinterpret it as the product D5 authority.
  auto completed = completed_campaign();
  auto stock_d6 = high::make_high_dimension_fixture(d6::kD6Dimension);
  high::HighDimensionAdmission stock_admission{};
  expect(high::admit_high_dimension_policy(stock_d6, stock_admission) ==
             high::HighDimensionStatus::Valid,
         "stock D6 policy admits");
  substrate::HighDimensionWorldManifestV1 manifest{};
  expect(substrate::admit_world_manifest(stock_d6, stock_admission, manifest) ==
             substrate::SubstrateStatusV1::Valid,
         "stock D6 manifest admits");
  high_migration::MigrationResult migration{};
  d6::D6ProgressionRequestV1 request{
      .d5_authority = &completed.live.d5_session(),
      .completed_campaign = &completed.image,
      .d5_policy = &d5_policy(),
      .d5_admission = &d5_admission(),
      .migration = &migration,
      .d6_policy = &stock_d6,
      .d6_admission = &stock_admission,
      .substrate_manifest = &manifest,
      .chunk_request = chunk_request(manifest),
      .actor_identity = completed.image.d5.actor.actor_id};
  d6::D6ProgressionProposalV1 sentinel{};
  expect(d6::seal_d5_to_d6(request, sentinel) ==
             d6::D6ProgressionStatus::PredecessorSchemaMismatch,
         "adapter exposes the unresolved D5-to-D6 schema bridge");
  // The test documents the concrete reason the production fixture cannot be
  // promoted yet; the adapter never silently reinterprets that boundary.
  expect(stock_d6.predecessor_schema != d5_policy().successor_schema,
         "stock D6 fixture exposes the predecessor-schema dependency");
}

void test_digest_is_pointer_free() {
  d6::D6ProgressionProposalV1 proposal{};
  proposal.actor_identity = 1U;
  proposal.predecessor_completion.policy_digest = 2U;
  proposal.predecessor_completion.session_image_digest = 3U;
  proposal.migration.policy_digest = 4U;
  proposal.substrate.manifest_digest = 5U;
  const auto digest = d6::compute_d6_progression_proposal_digest(proposal);
  expect(digest != 0U && digest ==
             d6::compute_d6_progression_proposal_digest(proposal),
         "proposal digest is deterministic and pointer-free");
  ++proposal.substrate.chunk_digest;
  expect(d6::compute_d6_progression_proposal_digest(proposal) != digest,
         "proposal digest binds substrate receipt bytes");
}

void test_live_d5_to_production_d6_handoff() {
  auto completed = completed_campaign();
  const auto &completion_provenance = completed.image.completion_provenance;
  d5::D5SessionStateImage d5_image{};
  expect(completed.live.d5_session().export_state(d5_image),
         "completed D5 state exports for exact handoff");
  const auto production_policy = production::make_d6_production_policy_v1();
  expect(production::admit_d6_production_policy_v1(production_policy) ==
             production::D6ProductionStatusV1::Valid,
         "production D6 dependency policy admits");
  const auto migration = migrate_completed_d5(
      d5_image, production_policy.policy, production_policy.admission);
  const auto request_chunk = chunk_request(production_policy.substrate);
  d6::D6ProgressionRequestV1 request{
      .d5_authority = &completed.live.d5_session(),
      .completed_campaign = &completed.image,
      .d5_policy = &d5_policy(),
      .d5_admission = &d5_admission(),
      .migration = &migration,
      .d6_policy = &production_policy.policy,
      .d6_admission = &production_policy.admission,
      .substrate_manifest = &production_policy.substrate,
      .chunk_request = request_chunk,
      .actor_identity = d5_image.actor.actor_id};
  d6::D6ProgressionProposalV1 proposal{};
  expect(d6::seal_d5_to_d6(request, proposal) == d6::D6ProgressionStatus::Sealed,
         "live completed D5 seals into production D6 proposal");
  auto bounded_request = request;
  bounded_request.cancel_after_work_units = 1U;
  d6::D6ProgressionProposalV1 bounded_sentinel{};
  bounded_sentinel.actor_identity = 81U;
  bounded_sentinel.proposal_digest = 82U;
  const auto bounded_before = bounded_sentinel;
  expect(d6::seal_d5_to_d6(bounded_request, bounded_sentinel) ==
             d6::D6ProgressionStatus::Cancelled &&
             bounded_sentinel.actor_identity == bounded_before.actor_identity &&
             bounded_sentinel.proposal_digest == bounded_before.proposal_digest,
         "deterministic substrate cancellation leaves proposal output unchanged");
  auto work_limited_request = request;
  work_limited_request.chunk_request.budget.maximum_work_units = 1U;
  expect(d6::seal_d5_to_d6(work_limited_request, bounded_sentinel) ==
             d6::D6ProgressionStatus::WorkBudgetExceeded &&
             bounded_sentinel.actor_identity == bounded_before.actor_identity &&
             bounded_sentinel.proposal_digest == bounded_before.proposal_digest,
         "substrate work-budget failure leaves proposal output unchanged");
  expect(proposal.predecessor_state.image_digest == d5_image.image_digest &&
             proposal.predecessor_state.canonical_head ==
                 d5_image.canonical_head &&
             proposal.predecessor_state.tick == d5_image.tick &&
             proposal.predecessor_state.actor.actor_id ==
                 d5_image.actor.actor_id &&
             proposal.predecessor_state.actor.position ==
                 d5_image.actor.position &&
             proposal.predecessor_completion.canonical_head ==
                 d5_image.canonical_head &&
             proposal.predecessor_completion.committed_tick == d5_image.tick &&
             proposal.predecessor_external_attestation
                     .predecessor_completion_provenance_digest ==
                 completion_provenance.provenance_digest &&
             proposal.predecessor_external_attestation
                     .predecessor_completion_issuance_sequence ==
                 completion_provenance.issuance_sequence &&
             proposal.predecessor_external_attestation
                     .predecessor_campaign_version ==
                 completed.image.version &&
             proposal.predecessor_external_attestation
                     .predecessor_campaign_hash ==
                 completed.image.campaign_hash &&
             proposal.predecessor_external_attestation
                     .predecessor_d5_image_digest == d5_image.image_digest &&
             proposal.actor_identity == d5_image.actor.actor_id,
         "proposal preserves exact issued D5 completion and campaign bindings");
  expect(proposal.substrate.dimension == 6U &&
             proposal.substrate.successor_schema_digest ==
                 production_policy.policy.successor_schema.schema_digest &&
             proposal.substrate.policy_digest ==
                 production_policy.admission.policy_digest &&
             proposal.substrate.policy_evidence_head ==
                 production_policy.admission.evidence_head &&
             proposal.substrate.manifest_digest ==
                 production_policy.substrate.manifest_digest &&
             proposal.substrate.chunk_digest != 0U &&
             proposal.substrate.chunk_evidence_head != 0U,
         "proposal binds admitted policy, manifest, chunk, and evidence heads");

  high_migration::SessionDocument successor{};
  expect(high_migration::decode_document(migration.successor_bytes, successor) ==
             high_migration::MigrationError::None,
         "sealed successor cold-decodes");
  const auto &migrated_actor = successor.records.front();
  const auto *start = &production_policy.policy.nodes[0];
  expect(start->id == production_policy.policy.start_node_id &&
             migrated_actor.identity == d5_image.actor.actor_id &&
             migrated_actor.axes == start->coordinate.axes,
         "exact migrated actor occupies the exact production D6 start");
  for (std::uint8_t axis = 0U; axis < 5U; ++axis)
    expect(migrated_actor.axes[axis] == d5_image.actor.position.axes[axis],
           "migrated actor preserves each completed D5 prefix coordinate");

  bool accepts = true;
  high_session::HighDimensionSessionAuthority authority{};
  const high_session::HighDimensionActivationRequest activation{
      .migration = &migration,
      .current_policy = &production_policy.policy,
      .current_admission = &production_policy.admission,
      .prior_completion = proposal.predecessor_external_attestation,
      .verify_prior_completion = verifier,
      .verifier_context = &accepts,
      .actor_identity = proposal.actor_identity,
      .projection = {
          .schema_id = production_policy.policy.projection.schema_id,
          .hidden_axis_mask =
              production_policy.policy.projection.hidden_axis_mask,
          .route_preview_capacity =
              production_policy.policy.projection.required_route_previews,
          .disclosure_flags =
              production_policy.policy.projection.disclosure_flags},
      .d6_substrate_evidence = &proposal.substrate};
  expect(authority.activate(activation) ==
             high_session::HighDimensionActivationStatus::Activated,
         "sealed proposal activates the bounded D6 traversal authority");
  const auto snapshot = authority.snapshot();
  expect(snapshot.tick == d5_image.tick &&
             snapshot.actor_identity == d5_image.actor.actor_id &&
             snapshot.predecessor_campaign_hash ==
                 completed.image.campaign_hash &&
             snapshot.axes == migrated_actor.axes &&
             snapshot.inherited_energy == d5_image.actor.energy &&
             snapshot.inherited_cooldown_until_tick ==
                 d5_image.actor.cooldown_until_tick &&
             snapshot.runtime_scope ==
                 high_session::HighDimensionRuntimeScope::TraversalConsequences &&
             !snapshot.threat_resolution_operational,
         "activation preserves handoff state and makes resource/threat scope explicit");

  d6::D6ProgressionProposalV1 provenance_sentinel{};
  provenance_sentinel.proposal_digest = 73U;
  const auto provenance_before = provenance_sentinel;
  auto missing_provenance = request;
  auto missing_provenance_campaign = completed.image;
  missing_provenance_campaign.completion_provenance = {};
  missing_provenance.completed_campaign = &missing_provenance_campaign;
  expect(d6::seal_d5_to_d6(missing_provenance, provenance_sentinel) ==
                 d6::D6ProgressionStatus::InvalidD5Completion &&
             provenance_sentinel.proposal_digest == provenance_before.proposal_digest,
         "missing issued D5 ledger rejects atomically");
  auto zero_digest_campaign = completed.image;
  zero_digest_campaign.completion_provenance.provenance_digest = 0U;
  auto zero_digest = request;
  zero_digest.completed_campaign = &zero_digest_campaign;
  expect(d6::seal_d5_to_d6(zero_digest, provenance_sentinel) ==
                 d6::D6ProgressionStatus::InvalidD5Completion &&
             provenance_sentinel.proposal_digest == provenance_before.proposal_digest,
         "zero issued D5 ledger digest rejects atomically");
  auto wrong_campaign = request;
  auto substituted_campaign = completed.image;
  ++substituted_campaign.campaign_hash;
  wrong_campaign.completed_campaign = &substituted_campaign;
  expect(d6::seal_d5_to_d6(wrong_campaign, provenance_sentinel) ==
                 d6::D6ProgressionStatus::InvalidD5Completion &&
             provenance_sentinel.proposal_digest == provenance_before.proposal_digest,
         "mismatched campaign hash rejects atomically");
  auto rehashed_campaign = completed.image;
  ++rehashed_campaign.completion_provenance.d5_image_digest;
  rehashed_campaign.completion_provenance.provenance_digest =
      d5::compute_d5_completion_provenance_digest_v1(
          rehashed_campaign.completion_provenance);
  auto rehashed_mutation = request;
  rehashed_mutation.completed_campaign = &rehashed_campaign;
  expect(d6::seal_d5_to_d6(rehashed_mutation, provenance_sentinel) ==
                 d6::D6ProgressionStatus::InvalidD5Completion &&
             provenance_sentinel.proposal_digest == provenance_before.proposal_digest,
         "rehashed mutated D5 ledger cannot substitute for authority facts");
  auto precompletion_root = completed.image;
  precompletion_root.d5 = precompletion_root.completion_provenance.pre_completion_state;
  precompletion_root.d5.image_digest =
      d5::compute_d5_session_state_image_digest(precompletion_root.d5);
  auto final_paired_with_precompletion = request;
  final_paired_with_precompletion.completed_campaign = &precompletion_root;
  expect(d6::seal_d5_to_d6(final_paired_with_precompletion, provenance_sentinel) ==
                 d6::D6ProgressionStatus::InvalidD5Completion &&
             provenance_sentinel.proposal_digest == provenance_before.proposal_digest,
         "pre-completion campaign root cannot be paired with final live D5 image");

  const auto altered_migration = migrate_completed_d5(
      d5_image, production_policy.policy, production_policy.admission, true);
  auto altered = request;
  altered.migration = &altered_migration;
  d6::D6ProgressionProposalV1 sentinel{};
  sentinel.proposal_digest = 91U;
  const auto before = sentinel;
  expect(d6::seal_d5_to_d6(altered, sentinel) ==
             d6::D6ProgressionStatus::InvalidMigration &&
             sentinel.proposal_digest == before.proposal_digest,
         "nonexact migrated actor rejects without publishing partial proposal");
}

}  // namespace

int main() {
  test_fail_closed_and_atomic_output();
  test_schema_dependency_is_explicit();
  test_digest_is_pointer_free();
  test_rehashed_completion_history_tamper_rejects();
  test_live_d5_to_production_d6_handoff();
  if (failures != 0) {
    std::cerr << failures << " D6 progression adapter assertions failed\n";
    return 1;
  }
  std::cout << "D5 to D6 progression adapter checks passed\n";
  return 0;
}
