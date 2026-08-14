#include <cstdint>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

#include "content/catalog/d4_fixture.hpp"
#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/tick/simulation.hpp"
#include "sim/progression/d6/v1/trust_service/d6_native_trust_service_v1.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace trust = latticewake::sim::progression::d6::v1::trust_service;
namespace catalog = latticewake::content::catalog;
namespace sim = latticewake::sim;
namespace progression = latticewake::sim::progression;
namespace high_migration = latticewake::persistence::migrations::high_dimensions;
namespace d6_production = latticewake::universe::progression::production::v1;
namespace universe_progression = latticewake::universe::progression;
namespace worldgen = latticewake::universe::worldgen;

template <typename T>
concept HasCallerVerifier = requires(T value) { value.verifier; };
template <typename T>
concept HasCallerTick = requires(T value) { value.current_tick; };
template <typename T>
concept HasCallerIdentity = requires(T value) { value.identity; };
template <typename T>
concept HasTokenOutput = requires(T value) { value.out_handle; };

static_assert(!HasCallerVerifier<trust::D6NativeTrustRequestV1>);
static_assert(!HasCallerTick<trust::D6NativeTrustRequestV1>);
static_assert(!HasCallerIdentity<trust::D6NativeTrustRequestV1>);
static_assert(!HasTokenOutput<trust::D6NativeTrustRequestV1>);

int failures = 0;

void expect(const bool condition, const std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

trust::D6NativeTrustEvidenceV1 sentinel() {
  trust::D6NativeTrustEvidenceV1 value{};
  value.session_id = UINT64_C(0x1122334455667788);
  value.predecessor_campaign_hash = UINT64_C(0x8877665544332211);
  value.authority_ready = true;
  value.proposal.proposal_digest = UINT64_C(0xa5a5a5a5a5a5a5a5);
  return value;
}

bool same_sentinel(const trust::D6NativeTrustEvidenceV1& value) {
  return value.session_id == UINT64_C(0x1122334455667788) &&
         value.predecessor_campaign_hash == UINT64_C(0x8877665544332211) &&
         value.authority_ready &&
         value.proposal.proposal_digest == UINT64_C(0xa5a5a5a5a5a5a5a5);
}

catalog::Catalog admitted_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "D4 catalog admits for the positive trust preflight");
  return result;
}

sim::D4ContentSetup content_setup(const catalog::Catalog& catalog_value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(catalog_value, bytes) ==
             catalog::AdmissionStatus::Valid,
         "D4 catalog canonicalizes for the positive trust preflight");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = catalog_value.header.content_generation,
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

WorldgenEvidence make_worldgen_evidence(const catalog::Catalog& catalog_value) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(
                     worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  WorldgenEvidence evidence{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, catalog_value, proof,
                                             evidence.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(evidence.candidate, catalog_value,
                                              proof, evidence.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "exact D5 product world evidence admits for positive trust preflight");
  return evidence;
}

sim::Command transition_command(sim::Simulation& simulation,
                                const std::uint64_t tick,
                                const std::uint64_t sequence) {
  sim::Command command{.session_id = 9001U,
                       .target_tick = tick,
                       .issuer_id = 0U,
                       .issuer_sequence = sequence,
                       .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), command),
         "D4 transition command encodes for positive trust preflight");
  return command;
}

void complete_d4(sim::Simulation& simulation) {
  sim::checkpoint::CanonicalBaseState state{};
  expect(simulation.export_base_state(state), "initial D4 base state exports");
  sim::Command command{.session_id = 9001U,
                       .target_tick = 1U,
                       .issuer_id = 0U,
                       .issuer_sequence = 1U,
                       .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "D4 reaches its transition seam");
  command = transition_command(simulation, 2U, 2U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 settles the forward Return Vow");
  command = transition_command(simulation, 4U, 3U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 settles the inverse Return Vow");
  command = {.session_id = 9001U,
             .target_tick = 6U,
             .issuer_id = 0U,
             .issuer_sequence = 4U,
             .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U,
             .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "D4 returns to the D5 ingress");
  expect(simulation.export_base_state(state), "D4 ingress state exports");
  const auto objective = [&](const std::uint64_t tick, const std::uint32_t actor,
                             const std::uint64_t sequence,
                             const sim::ActionKind action) {
    sim::Command value{.session_id = 9001U,
                       .target_tick = tick,
                       .issuer_id = actor,
                       .issuer_sequence = sequence,
                       .kind = action,
                       .actor_id = actor,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
    sim::encode_action_payload(
        value, sim::ObjectivePayload{.objective_id = state.d4.encounter.objective_id,
                                     .objective_head = state.d4.encounter.objective_head});
    return value;
  };
  command = objective(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state),
         "D4 telegraph commits");
  command = objective(8U, 0U, 5U, sim::ActionKind::GuardObjective);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state),
         "D4 guard commits");
  command = objective(9U, 1U, 2U, sim::ActionKind::CommitBossStrike);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "D4 objective completion commits");
}

bool complete_d5_route(progression::D4ToD5CampaignCutover& campaign) {
  auto consequence = campaign.snapshot();
  if (campaign.confront_deception(consequence.campaign_hash,
                                  consequence.d5_evidence_chain_head) !=
      progression::D5DeceptionStatus::Confronted)
    return false;
  consequence = campaign.snapshot();
  if (campaign.choose_aftermath(
          progression::D5AftermathChoice::BindWitness,
          consequence.campaign_hash, consequence.d5_consequence_head) !=
      progression::D5ConsequenceStatus::Selected)
    return false;
  const auto previews = campaign.route_previews();
  const auto route = previews[0U];
  if (!route.ready || campaign.submit({.kind = progression::D5IntentKind::SelectRoute,
                                       .route_id = route.route_id,
                                       .authority_head = route.authority_head})
                          .status != progression::D5IntentStatus::Committed)
    return false;
  const auto policy = universe_progression::make_d5_live_product_fixture();
  auto snapshot = campaign.d5_session().snapshot();
  if (campaign.submit({.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                       .route_id = route.route_id,
                       .transition_id = policy.routes[0U].steps[0U].transition_id,
                       .authority_head = snapshot.canonical_head})
          .status != progression::D5IntentStatus::Committed)
    return false;
  snapshot = campaign.d5_session().snapshot();
  const auto seam = campaign.preview_seam(route.route_id);
  if (!seam.ready ||
      campaign.submit({.kind = progression::D5IntentKind::CommitSeam,
                       .route_id = route.route_id,
                       .transition_id = seam.plan.seam_id,
                       .authority_head = snapshot.canonical_head,
                       .target_tick = snapshot.tick})
              .status != progression::D5IntentStatus::Committed)
    return false;
  snapshot = campaign.d5_session().snapshot();
  return campaign.submit({.kind = progression::D5IntentKind::SettleTransit,
                          .route_id = route.route_id,
                          .authority_head = snapshot.canonical_head,
                          .target_tick = seam.plan.arrival_tick})
             .status == progression::D5IntentStatus::Committed;
}

high_migration::MigrationResult migrate_completed_d5(
    const progression::D5SessionStateImage& image,
    const d6_production::D6ProductionPolicyV1& production) {
  const auto d5_policy = universe_progression::make_d5_live_product_fixture();
  high_migration::SessionDocument source{};
  source.contract = {
      .coordinate_schema = d5_policy.successor_schema,
      .heads = {.universe_head = d5_policy.heads.universe_head,
                .topology_head = d5_policy.heads.topology_head,
                .law_head = d5_policy.heads.law_head,
                .content_head = d5_policy.heads.content_head}};
  source.records.push_back(
      {.kind = high_migration::SessionRecordKind::Actor,
       .identity = image.actor.actor_id,
       .axes = image.actor.position.axes,
       .edge_progress = image.actor.position.edge_progress,
       .state_identity = image.actor.node_id,
       .reference_identity = image.actor.actor_class,
       .causal_head = image.actor.state_head,
       .resource_quantity = image.actor.energy,
       .lore_pin = UINT64_C(0xd500000000000001),
       .climate_pin = UINT64_C(0xd500000000000002)});
  std::vector<std::byte> source_bytes{};
  expect(high_migration::encode_document(source, source_bytes) ==
             high_migration::MigrationError::None,
         "completed D5 SAV-004 source encodes");
  high_migration::MigrationResult result{};
  expect(high_migration::migrate_one_dimension(
             source_bytes,
             {.expected_source = source.contract,
              .policy = &production.policy,
              .admission = &production.admission},
             result) == high_migration::MigrationError::None,
         "completed D5 SAV-004 migrates into exact D6 production policy");
  return result;
}

void test_absent_or_tampered_inputs_fail_closed_and_atomic() {
  auto output = sentinel();
  expect(trust::prepare_d6_native_trust_v1({}, output) ==
             trust::D6NativeTrustStatusV1::InvalidRequest &&
             same_sentinel(output),
         "missing live campaign and SAV-004 never produce evidence");

  latticewake::sim::progression::D4ToD5CampaignCutover inactive{};
  latticewake::persistence::migrations::high_dimensions::MigrationResult
      empty_migration{};
  trust::D6NativeTrustRequestV1 request{
      .live_d5_campaign = &inactive, .sav004_migration = &empty_migration};
  expect(trust::prepare_d6_native_trust_v1(request, output) ==
             trust::D6NativeTrustStatusV1::InvalidD5Campaign &&
             same_sentinel(output),
         "inactive D5 cannot be substituted for a completed product campaign");

  request.cancellation_requested = true;
  expect(trust::prepare_d6_native_trust_v1(request, output) ==
             trust::D6NativeTrustStatusV1::Cancelled && same_sentinel(output),
         "cancellation precedes all derived authority work atomically");
}

void test_no_self_attested_success_path_exists() {
  // The only public path returns a status, never a verifier handle.  A
  // malicious caller may mutate arbitrary migration bytes, but without a
  // completed native campaign it still fails before any identity is derived.
  latticewake::sim::progression::D4ToD5CampaignCutover inactive{};
  latticewake::persistence::migrations::high_dimensions::MigrationResult
      forged{};
  forged.receipt.source_digest = 1U;
  forged.receipt.destination_digest = 2U;
  auto output = sentinel();
  const trust::D6NativeTrustRequestV1 request{
      .live_d5_campaign = &inactive, .sav004_migration = &forged};
  expect(trust::prepare_d6_native_trust_v1(request, output) ==
             trust::D6NativeTrustStatusV1::InvalidD5Campaign &&
             same_sentinel(output),
         "forged SAV-004 receipt cannot bootstrap self-attested D6 trust");
}

void test_exact_completed_campaign_preflight_is_authority_unavailable() {
  const auto catalog_value = admitted_catalog();
  const auto world = make_worldgen_evidence(catalog_value);
  auto simulation = std::make_unique<sim::Simulation>(
      sim::SimulationConfig{.session_id = 9001U,
                            .master_seed = 9002U,
                            .ruleset_generation = 1U,
                            .content_compatibility_generation = 1U,
                            .content_setup = content_setup(catalog_value)});
  complete_d4(*simulation);
  const auto d5_policy = universe_progression::make_d5_live_product_fixture();
  expect(simulation->cut_over_to_d5(
             {.expected_d4_canonical_hash = simulation->canonical_hash(),
              .world_candidate = &world.candidate,
              .world_admission = &world.admission,
              .projection = {.schema_id = d5_policy.projection.schema_id,
                             .hidden_axis_mask = d5_policy.projection.hidden_axis_mask,
                             .route_preview_capacity =
                                 d5_policy.projection.required_route_previews,
                             .disclosure_flags = d5_policy.projection.disclosure_flags}}) ==
             progression::D4ToD5CutoverStatus::CutOver,
         "real completed D4 converts to D5 before trust preflight");
  if (simulation->campaign_phase() != progression::CampaignPhase::D5) return;
  progression::CampaignStateImage exported{};
  expect(simulation->export_campaign_state(exported),
         "real D5 campaign exports for standalone trust preflight");
  if (exported.phase != progression::CampaignPhase::D5) return;
  progression::D4ToD5CampaignCutover campaign{};
  expect(campaign.import_state(exported) ==
             progression::CampaignStateImportStatus::Imported &&
             complete_d5_route(campaign),
         "standalone native D5 campaign completes a legal route");
  if (campaign.phase() != progression::CampaignPhase::D5) return;
  progression::D5SessionStateImage d5_image{};
  expect(campaign.d5_session().export_state(d5_image) && d5_image.objective_complete,
         "completed standalone D5 image exports");
  if (!d5_image.objective_complete) return;
  d6_production::D6ProductionPolicyV1 production{};
  expect(d6_production::build_d6_production_policy_v1({}, production) ==
                 d6_production::D6ProductionStatusV1::Valid &&
             d6_production::admit_d6_production_policy_v1(production) ==
                 d6_production::D6ProductionStatusV1::Valid,
         "D6 production policy regenerates for positive trust preflight");
  if (production.policy_digest == 0U) return;
  const auto migration = migrate_completed_d5(d5_image, production);

  trust::D6NativeTrustEvidenceV1 evidence{};
  const trust::D6NativeTrustRequestV1 request{.live_d5_campaign = &campaign,
                                                .sav004_migration = &migration};
  expect(trust::prepare_d6_native_trust_v1(request, evidence) ==
                 trust::D6NativeTrustStatusV1::PreparedAuthorityUnavailable &&
             !evidence.authority_ready &&
             evidence.session_id == exported.d4_anchor.configuration.session_id &&
             evidence.predecessor_campaign_hash == campaign.campaign_hash() &&
             evidence.predecessor_d5_image_digest == d5_image.image_digest &&
             evidence.sav004_source_digest == migration.receipt.source_digest &&
             evidence.sav004_destination_digest == migration.receipt.destination_digest &&
             evidence.d6_policy_digest == production.admission.policy_digest &&
             evidence.d6_policy_evidence_head == production.admission.evidence_head &&
             evidence.substrate_manifest_digest == production.substrate.manifest_digest &&
             evidence.substrate_chunk_digest != 0U &&
             evidence.substrate_evidence_head != 0U &&
             evidence.proposal.proposal_digest != 0U &&
             evidence.proposal.predecessor_state.image_digest ==
                 d5_image.image_digest &&
             evidence.proposal.predecessor_state.canonical_head ==
                 d5_image.canonical_head &&
             evidence.proposal.predecessor_state.actor == d5_image.actor,
         "exact campaign/SAV-004/product evidence is derived but cannot mint authority");

  auto atomic_output = sentinel();
  auto tampered = migration;
  ++tampered.receipt.destination_digest;
  expect(trust::prepare_d6_native_trust_v1(
             {.live_d5_campaign = &campaign, .sav004_migration = &tampered},
             atomic_output) == trust::D6NativeTrustStatusV1::InvalidSav004Migration &&
             same_sentinel(atomic_output),
         "SAV-004 receipt mutation fails closed without publishing partial evidence");
}

}  // namespace

int main() {
  test_absent_or_tampered_inputs_fail_closed_and_atomic();
  test_no_self_attested_success_path_exists();
  test_exact_completed_campaign_preflight_is_authority_unavailable();
  if (failures != 0) {
    std::cerr << failures << " D6 native trust-service tests failed\n";
    return 1;
  }
  std::cout << "D6 native trust-service tests passed\n";
  return 0;
}
