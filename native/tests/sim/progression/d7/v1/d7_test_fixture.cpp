#include "sim/progression/d7/v1/d7_test_fixture.hpp"

#include <memory>
#include <span>
#include <cstdio>

#include "content/catalog/d4_fixture.hpp"
#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace latticewake::sim::progression::d6::v1::test_access {
D5ToD6CutoverStatus SimulationD6RawAccessV1::cut_over(
    ::latticewake::sim::Simulation& simulation,
    const D5ToD6CutoverRequest& request) noexcept {
  return simulation.cut_over_to_d6(request);
}
D6CampaignImportStatus SimulationD6RawAccessV1::import_state(
    ::latticewake::sim::Simulation& simulation,
    const CampaignStateImage& predecessor,
    const D6CampaignPersistenceImage& image,
    const D6CampaignColdImportRequest& request) noexcept {
  return simulation.import_d6_campaign_state(predecessor, image, request);
}
}  // namespace latticewake::sim::progression::d6::v1::test_access

namespace latticewake::tests::d7::v1 {
namespace {

namespace catalog = content::catalog;
namespace checkpoint = sim::checkpoint;
namespace d5 = sim::progression;
namespace d6 = sim::progression::d6::v1;
namespace d6_persistence = persistence::d6::v1;
namespace migration = persistence::migrations::high_dimensions;
namespace progression = universe::progression;
namespace production = universe::progression::production::v1;
namespace worldgen = universe::worldgen;

constexpr std::uint64_t kSession = 9001U;

const progression::MandatoryAxisPolicy& d5_policy() {
  static const auto value = progression::make_d5_live_product_fixture();
  return value;
}

sim::D4ContentSetup content_setup(const catalog::Catalog& value) {
  catalog::CanonicalBytes bytes{};
  if (catalog::encode_canonical(value, bytes) != catalog::AdmissionStatus::Valid)
    return {};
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

sim::Command command(std::uint64_t tick, std::uint64_t sequence,
                     sim::ActionKind kind, std::uint32_t actor = 0U) {
  return {.session_id = kSession, .target_tick = tick, .issuer_id = actor,
          .issuer_sequence = sequence, .kind = kind, .actor_id = actor,
          .ruleset_generation = 1U, .content_compatibility_generation = 1U,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

sim::Command objective_command(const checkpoint::CanonicalBaseState& source,
                               std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind kind) {
  auto value = command(tick, sequence, kind, actor);
  sim::encode_action_payload(value, sim::ObjectivePayload{
      .objective_id = source.d4.encounter.objective_id,
      .objective_head = source.d4.encounter.objective_head});
  return value;
}

bool complete_d4(sim::Simulation& simulation) {
  auto value = command(1U, 1U, sim::ActionKind::MovePositiveAxis0);
  if (!simulation.advance_one_tick(std::span(&value, 1U)).committed) return false;
  bool transition_ok = true;
  const auto traverse = [&](std::uint64_t tick, std::uint64_t sequence) {
    auto result = command(tick, sequence, sim::ActionKind::MovePositiveAxis0);
    transition_ok = sim::integration::write_transition_payload(
        simulation.preview_d4_transition(), result);
    return result;
  };
  value = traverse(2U, 2U);
  if (!transition_ok ||
      !simulation.advance_one_tick(std::span(&value, 1U)).committed ||
      !simulation.advance_one_tick({}).committed) return false;
  value = traverse(4U, 3U);
  if (!transition_ok ||
      !simulation.advance_one_tick(std::span(&value, 1U)).committed ||
      !simulation.advance_one_tick({}).committed) return false;
  value = command(6U, 4U, sim::ActionKind::MoveNegativeAxis0);
  if (!simulation.advance_one_tick(std::span(&value, 1U)).committed) return false;
  checkpoint::CanonicalBaseState state{};
  if (!simulation.export_base_state(state)) return false;
  value = objective_command(state, 7U, 1U, 1U,
                            sim::ActionKind::TelegraphBossStrike);
  if (!simulation.advance_one_tick(std::span(&value, 1U)).committed ||
      !simulation.export_base_state(state)) return false;
  value = objective_command(state, 8U, 0U, 5U,
                            sim::ActionKind::GuardObjective);
  if (!simulation.advance_one_tick(std::span(&value, 1U)).committed ||
      !simulation.export_base_state(state)) return false;
  value = objective_command(state, 9U, 1U, 2U,
                            sim::ActionKind::CommitBossStrike);
  return simulation.advance_one_tick(std::span(&value, 1U)).committed;
}

bool complete_d5(sim::Simulation& simulation) {
  auto consequence = simulation.campaign_snapshot();
  const auto deception = simulation.confront_d5_deception(
      consequence.campaign_hash, consequence.d5_evidence_chain_head);
  if (deception != d5::D5DeceptionStatus::Confronted) {
    std::fprintf(stderr, "d5 deception %u hash %llu evidence %llu\n",
                 static_cast<unsigned>(deception),
                 static_cast<unsigned long long>(consequence.campaign_hash),
                 static_cast<unsigned long long>(consequence.d5_evidence_chain_head));
    return false;
  }
  consequence = simulation.campaign_snapshot();
  if (simulation.choose_d5_aftermath(d5::D5AftermathChoice::SealWake,
                                     consequence.campaign_hash,
                                     consequence.d5_consequence_head) !=
      d5::D5ConsequenceStatus::Selected) { std::fprintf(stderr, "d5 consequence\n"); return false; }
  const auto route = simulation.d5_route_previews()[1U];
  if (!route.ready || simulation.submit_d5_intent({
          .kind = d5::D5IntentKind::SelectRoute, .route_id = route.route_id,
          .authority_head = route.authority_head}).status !=
      d5::D5IntentStatus::Committed) { std::fprintf(stderr, "d5 select\n"); return false; }
  auto state = simulation.campaign_snapshot().d5;
  if (simulation.submit_d5_intent({
          .kind = d5::D5IntentKind::TraverseOrdinaryEdge,
          .route_id = route.route_id,
          .transition_id = d5_policy().routes[1U].steps[0U].transition_id,
          .authority_head = state.canonical_head}).status !=
      d5::D5IntentStatus::Committed) { std::fprintf(stderr, "d5 ordinary\n"); return false; }
  const auto seam = simulation.preview_d5_seam(route.route_id);
  state = simulation.campaign_snapshot().d5;
  if (!seam.ready || simulation.submit_d5_intent({
          .kind = d5::D5IntentKind::CommitSeam, .route_id = route.route_id,
          .transition_id = seam.plan.seam_id,
          .authority_head = state.canonical_head,
          .target_tick = state.tick}).status != d5::D5IntentStatus::Committed)
    { std::fprintf(stderr, "d5 seam\n"); return false; }
  state = simulation.campaign_snapshot().d5;
  const auto settled = simulation.submit_d5_intent({
      .kind = d5::D5IntentKind::SettleTransit, .route_id = route.route_id,
      .authority_head = state.canonical_head,
      .target_tick = seam.plan.arrival_tick}).status == d5::D5IntentStatus::Committed;
  if (!settled) std::fprintf(stderr, "d5 settle\n");
  return settled;
}

bool verifier(const high::HighDimensionExternalAttestation& attestation,
              high::HighDimensionAttestationVerification& output,
              void*) noexcept {
  output = {.accepted = true, .authority_contract_id = 0xd600a001U,
            .authority_head = 0xd600a002U,
            .attestation_digest = attestation.attestation_digest};
  return true;
}

bool build_valid_d6(std::unique_ptr<sim::Simulation>& simulation,
                    std::vector<std::byte>& wire,
                    d6_persistence::D6PersistencePackageV1& package) {
  catalog::Catalog admitted{};
  if (catalog::admit(catalog::make_d4_fixture(), admitted) !=
      catalog::AdmissionStatus::Valid) return false;
  simulation = std::make_unique<sim::Simulation>(sim::SimulationConfig{
      .session_id = kSession, .master_seed = 9002U,
      .ruleset_generation = 1U, .content_compatibility_generation = 1U,
      .content_setup = content_setup(admitted)});
  if (!complete_d4(*simulation)) { std::fprintf(stderr, "fixture d4\n"); return false; }
  const auto contract = progression::d5_live_product_contract();
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
  const worldgen::WorldGenerationRequest request{
      .schema = d5_policy().successor_schema, .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  const worldgen::ProgressionProof proof{.d5_policy = &d5_policy()};
  progression::MandatoryAxisAdmission d5_admission{};
  if (worldgen::generate_world_candidate(request, admitted, proof, candidate) !=
          worldgen::WorldgenStatus::Valid ||
      worldgen::admit_world_candidate(candidate, admitted, proof, admission) !=
          worldgen::WorldgenStatus::Valid ||
      progression::admit_mandatory_axis_policy(d5_policy(), d5_admission) !=
          progression::MandatoryAxisStatus::Valid) {
    std::fprintf(stderr, "fixture d5 deps\n"); return false;
  }
  const auto d5_cutover = simulation->cut_over_to_d5({.expected_d4_canonical_hash = simulation->canonical_hash(),
          .world_candidate = &candidate, .world_admission = &admission,
          .projection = {.version = 1U, .schema_id = d5_policy().projection.schema_id,
              .hidden_axis_mask = d5_policy().projection.hidden_axis_mask,
              .route_preview_capacity = d5_policy().projection.required_route_previews,
              .disclosure_flags = d5_policy().projection.disclosure_flags}});
  if (d5_cutover != d5::D4ToD5CutoverStatus::CutOver) {
    std::fprintf(stderr, "fixture d5 cutover %u\n", static_cast<unsigned>(d5_cutover));
    return false;
  }
  if (!complete_d5(*simulation)) {
    std::fprintf(stderr, "fixture d5 route\n"); return false;
  }
  d5::CampaignStateImage d5_campaign{};
  d5::D5SessionStateImage d5_image{};
  if (!simulation->export_campaign_state(d5_campaign) ||
      !d5_campaign.d5.objective_complete) { std::fprintf(stderr, "fixture d5 export\n"); return false; }
  d5_image = d5_campaign.d5;
  const auto d6_policy = production::make_d6_production_policy_v1();
  migration::SessionDocument source{};
  source.contract = {
      .coordinate_schema = d6_policy.policy.predecessor_schema,
      .heads = {.universe_head = d6_policy.bridge.predecessor_heads.universe_head,
                .topology_head = d6_policy.bridge.predecessor_heads.topology_head,
                .law_head = d6_policy.bridge.predecessor_heads.law_head,
                .content_head = d6_policy.bridge.predecessor_heads.content_head}};
  source.records.push_back({.kind = migration::SessionRecordKind::Actor,
      .identity = d5_image.actor.actor_id, .axes = d5_image.actor.position.axes,
      .edge_progress = d5_image.actor.position.edge_progress,
      .state_identity = d5_image.actor.node_id,
      .reference_identity = d5_image.actor.actor_class,
      .causal_head = d5_image.actor.state_head,
      .resource_quantity = d5_image.actor.energy,
      .lore_pin = 0xd5000001U, .climate_pin = 0xd5000002U});
  std::vector<std::byte> source_bytes{};
  migration::MigrationResult migrated{};
  if (migration::encode_document(source, source_bytes) != migration::MigrationError::None ||
      migration::migrate_one_dimension(source_bytes,
          {.expected_source = source.contract, .policy = &d6_policy.policy,
           .admission = &d6_policy.admission}, migrated) !=
          migration::MigrationError::None ||
      d6::test_access::SimulationD6RawAccessV1::cut_over(
          *simulation, {.migration = &migrated,
                        .verifier = verifier}) != d6::D5ToD6CutoverStatus::CutOver)
    { std::fprintf(stderr, "fixture d6 cutover\n"); return false; }
  const auto route = simulation->d6_route_previews()[1U];
  if (!route.ready || simulation->submit_d6_intent({
          .kind = high::HighDimensionIntentKind::SelectRoute,
          .route_id = route.route_id,
          .authority_head = route.authority_head}).status !=
      high::HighDimensionIntentStatus::Committed) { std::fprintf(stderr, "fixture d6 select\n"); return false; }
  for (std::uint8_t step = 0U; step < d6_policy.policy.routes[1U].step_count;
       ++step) {
    auto snapshot = simulation->d6_campaign_snapshot().topology;
    if (snapshot.tick < snapshot.inherited_cooldown_until_tick &&
        simulation->submit_d6_intent({
            .kind = high::HighDimensionIntentKind::AdvanceToCooldown,
            .authority_head = snapshot.canonical_head,
            .target_tick = snapshot.inherited_cooldown_until_tick}).status !=
            high::HighDimensionIntentStatus::Committed) { std::fprintf(stderr, "fixture d6 cooldown\n"); return false; }
    const auto preview = simulation->d6_transition_preview();
    snapshot = simulation->d6_campaign_snapshot().topology;
    if (!preview.ready || simulation->submit_d6_intent({
            .kind = high::HighDimensionIntentKind::CommitTransition,
            .route_id = preview.route_id, .transition_id = preview.transition_id,
            .authority_head = snapshot.canonical_head,
            .target_tick = snapshot.tick}).status !=
            high::HighDimensionIntentStatus::Committed) { std::fprintf(stderr, "fixture d6 commit\n"); return false; }
    snapshot = simulation->d6_campaign_snapshot().topology;
    if (simulation->submit_d6_intent({
            .kind = high::HighDimensionIntentKind::SettleTransition,
            .route_id = snapshot.selected_route_id,
            .authority_head = snapshot.canonical_head,
            .target_tick = snapshot.pending_arrival_tick}).status !=
        high::HighDimensionIntentStatus::Committed) { std::fprintf(stderr, "fixture d6 settle\n"); return false; }
  }
  if (!simulation->d6_campaign_snapshot().topology.objective_complete) {
    std::fprintf(stderr, "fixture d6 objective\n"); return false;
  }
  const auto exported = d6_persistence::export_d6_persistence_package_v1(
      *simulation, package);
  if (exported != d6_persistence::D6PersistenceStatusV1::Encoded) {
    std::fprintf(stderr, "fixture d6 export %u\n", static_cast<unsigned>(exported));
    return false;
  }
  const auto encoded = d6_persistence::encode_d6_persistence_package_v1(
      package, wire);
  if (encoded != d6_persistence::D6PersistenceStatusV1::Encoded) {
    std::fprintf(stderr, "fixture d6 encode %u\n", static_cast<unsigned>(encoded));
    return false;
  }
  return true;
}

}  // namespace

bool build_bundle(campaign::D7ProgressionBundleV1& out) {
  std::unique_ptr<sim::Simulation> simulation{};
  std::vector<std::byte> d6_wire{};
  d6_persistence::D6PersistencePackageV1 d6_package{};
  if (!build_valid_d6(simulation, d6_wire, d6_package)) return false;
  std::atomic_bool cancelled{true};
  campaign::D7ProgressionBundleV1 cancellation_sentinel{};
  cancellation_sentinel.proposal.actor_identity = 99U;
  cancellation_sentinel.predecessor_d6_wire = {std::byte{0x5a}};
  const campaign::D7ProgressionRequestV1 cancelled_request{
      .d6_simulation = simulation.get(),
      .predecessor_d6_wire = d6_wire,
      .cancel_requested = &cancelled};
  if (campaign::seal_d6_to_d7_v1(cancelled_request,
                                 cancellation_sentinel) !=
          campaign::D7ProgressionStatusV1::Cancelled ||
      cancellation_sentinel.proposal.actor_identity != 99U ||
      cancellation_sentinel.predecessor_d6_wire !=
          std::vector<std::byte>{std::byte{0x5a}})
    return false;
  const campaign::D7ProgressionRequestV1 request{
      .d6_simulation = simulation.get(), .predecessor_d6_wire = d6_wire};
  return campaign::seal_d6_to_d7_v1(request, out) ==
         campaign::D7ProgressionStatusV1::Sealed;
}

campaign::D7IntentReceiptV1 select_route(campaign::D7CampaignStateV1& state,
                                         std::uint64_t route) {
  return state.submit({.kind = high::HighDimensionIntentKind::SelectRoute,
                       .route_id = route,
                       .authority_head = state.canonical_hash()});
}
campaign::D7IntentReceiptV1 commit(campaign::D7CampaignStateV1& state) {
  const auto preview = state.transition_preview();
  return state.submit({.kind = high::HighDimensionIntentKind::CommitTransition,
      .route_id = preview.transition.route_id,
      .transition_id = preview.transition.transition_id,
      .authority_head = state.canonical_hash(),
      .target_tick = state.snapshot().topology.tick});
}
campaign::D7IntentReceiptV1 settle(campaign::D7CampaignStateV1& state) {
  const auto snapshot = state.snapshot();
  return state.submit({.kind = high::HighDimensionIntentKind::SettleTransition,
      .route_id = snapshot.topology.selected_route_id, .transition_id = 0U,
      .authority_head = snapshot.canonical_hash,
      .target_tick = snapshot.topology.pending_arrival_tick});
}

}  // namespace latticewake::tests::d7::v1
