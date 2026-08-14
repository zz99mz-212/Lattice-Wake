#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "content/catalog/d4_fixture.hpp"
#include "content/runtime/d5_receipt_loader.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace content_runtime = latticewake::content::runtime;
namespace overlay = latticewake::content::overlay_v2;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;
namespace worldgen = latticewake::universe::worldgen;
namespace universe_progression = latticewake::universe::progression;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

catalog::Catalog admitted_catalog() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) ==
             catalog::AdmissionStatus::Valid,
         "product D4 catalog admits");
  return result;
}

sim::D4ContentSetup content_setup(const catalog::Catalog &catalog) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(catalog, bytes) == catalog::AdmissionStatus::Valid,
         "product D4 catalog canonicalizes");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = catalog.header.content_generation,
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

WorldgenEvidence make_worldgen_evidence(const catalog::Catalog &catalog) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  WorldgenEvidence evidence{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, catalog, proof,
                                             evidence.candidate) ==
             worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(evidence.candidate, catalog, proof,
                                             evidence.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "exact product D5 candidate and admission are available");
  return evidence;
}

sim::Command objective_command(std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind action,
                               const sim::checkpoint::CanonicalBaseState &source) {
  sim::Command command{.session_id = 9001U,
                       .target_tick = tick,
                       .issuer_id = actor,
                       .issuer_sequence = sequence,
                       .kind = action,
                       .actor_id = actor,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  sim::encode_action_payload(command, sim::ObjectivePayload{
                                         .objective_id = source.d4.encounter.objective_id,
                                         .objective_head = source.d4.encounter.objective_head});
  return command;
}

sim::Command transition_command(sim::Simulation &simulation,
                                std::uint64_t tick,
                                std::uint64_t sequence) {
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
         "D4 completion fixture encodes a legal Return Vow seam command");
  return command;
}

void complete_d4(sim::Simulation &simulation) {
  sim::checkpoint::CanonicalBaseState state{};
  expect(simulation.export_base_state(state), "initial D4 base exports");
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
         "D4 completion fixture reaches the seam legally");
  command = transition_command(simulation, 2U, 2U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 completion fixture settles the forward Return Vow path");
  command = transition_command(simulation, 4U, 3U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 completion fixture settles the inverse Return Vow path");
  command = {.session_id = 9001U,
             .target_tick = 6U,
             .issuer_id = 0U,
             .issuer_sequence = 4U,
             .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U,
             .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state) &&
             state.d4.return_vow.forward_settled &&
             state.d4.return_vow.return_settled,
         "D4 completion fixture returns to the D5 ingress with settled Return Vow evidence");
  command = objective_command(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike,
                              state);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state),
         "telegraph commits");
  command = objective_command(8U, 0U, 5U, sim::ActionKind::GuardObjective,
                              state);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state),
         "guard commits");
  command = objective_command(9U, 1U, 2U, sim::ActionKind::CommitBossStrike,
                              state);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(state) && state.d4.completion.event_count == 1U,
         "guarded strike emits exactly one D4 completion");
}

progression::D5CutoverRequest request_for(const WorldgenEvidence &evidence,
                                           const sim::Simulation &simulation) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  return {.expected_d4_canonical_hash = simulation.canonical_hash(),
          .world_candidate = &evidence.candidate,
          .world_admission = &evidence.admission,
          .projection = {.schema_id = policy.projection.schema_id,
                         .hidden_axis_mask = policy.projection.hidden_axis_mask,
                         .route_preview_capacity = policy.projection.required_route_previews,
                         .disclosure_flags = policy.projection.disclosure_flags}};
}

bool complete_route(sim::Simulation &simulation, std::size_t route_index) {
  auto consequence = simulation.campaign_snapshot();
  if (consequence.d5_revelation_phase ==
          progression::D5RevelationPhase::AwaitingConfrontation &&
      simulation.confront_d5_deception(consequence.campaign_hash,
                                       consequence.d5_evidence_chain_head) !=
          progression::D5DeceptionStatus::Confronted)
    return false;
  consequence = simulation.campaign_snapshot();
  if (consequence.d5_aftermath_choice ==
          progression::D5AftermathChoice::Unresolved &&
      simulation.choose_d5_aftermath(
          route_index == 0U ? progression::D5AftermathChoice::BindWitness
                            : progression::D5AftermathChoice::SealWake,
          consequence.campaign_hash, consequence.d5_consequence_head) !=
          progression::D5ConsequenceStatus::Selected)
    return false;
  const auto previews = simulation.d5_route_previews();
  const auto route = previews[route_index];
  if (!route.ready) return false;
  const auto select = simulation.submit_d5_intent({.kind = progression::D5IntentKind::SelectRoute,
                                   .route_id = route.route_id,
                                   .authority_head = route.authority_head});
  if (select.status != progression::D5IntentStatus::Committed) return false;
  const auto selected = simulation.campaign_snapshot().d5;
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto ordinary = simulation.submit_d5_intent(
          {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
           .route_id = route.route_id,
           .transition_id = policy.routes[route_index].steps[0].transition_id,
           .authority_head = selected.canonical_head});
  if (ordinary.status != progression::D5IntentStatus::Committed) return false;
  const auto at_seam = simulation.campaign_snapshot().d5;
  const auto seam = simulation.preview_d5_seam(route.route_id);
  const auto commit = simulation.submit_d5_intent({.kind = progression::D5IntentKind::CommitSeam,
                                   .route_id = route.route_id,
                                   .transition_id = seam.plan.seam_id,
                                   .authority_head = at_seam.canonical_head,
                                   .target_tick = at_seam.tick});
  if (!seam.ready || commit.status != progression::D5IntentStatus::Committed) return false;
  const auto in_transit = simulation.campaign_snapshot().d5;
  const auto settle = simulation.submit_d5_intent({.kind = progression::D5IntentKind::SettleTransit,
                                      .route_id = route.route_id,
                                      .authority_head = in_transit.canonical_head,
                                      .target_tick = seam.plan.arrival_tick});
  return settle.status == progression::D5IntentStatus::Committed;
}

void test_atomic_single_handle_cutover_and_routes() {
  const auto catalog = admitted_catalog();
  const auto evidence = make_worldgen_evidence(catalog);
  auto cooked_overlay = overlay::make_d5_fixture();
  content_runtime::D5OverlayReceipt overlay_receipt{};
  expect(content_runtime::cook_d5_overlay_receipt(
             cooked_overlay, catalog, overlay_receipt).status ==
             content_runtime::D5ReceiptLoadStatus::Valid,
         "product D5 narrative overlay cooks against the same admitted D4 catalog");
  const sim::SimulationConfig config{.session_id = 9001U,
                                     .master_seed = 9002U,
                                     .ruleset_generation = 1U,
                                     .content_compatibility_generation = 1U,
                                     .content_setup = content_setup(catalog)};
  for (std::size_t route = 0; route < 2U; ++route) {
    sim::Simulation simulation(config);
    complete_d4(simulation);
    const auto d4_hash = simulation.canonical_hash();
    sim::checkpoint::CanonicalBaseState before{};
    expect(simulation.export_base_state(before), "completed D4 anchor exports");
    auto request = request_for(evidence, simulation);
    const auto cutover_status = simulation.cut_over_to_d5(request);
    expect(cutover_status == progression::D4ToD5CutoverStatus::CutOver &&
               simulation.campaign_phase() == progression::CampaignPhase::D5 &&
               simulation.campaign_snapshot().d4_anchor_digest == before.state_digest &&
               simulation.campaign_snapshot().d5.axes[4] == 0 &&
               simulation.campaign_hash() != 0U,
           "completed D4 atomically becomes a D5 campaign on the same Simulation");
    progression::CampaignStateImage campaign_image{};
    expect(simulation.export_campaign_state(campaign_image) &&
               campaign_image.consequence.admitted_overlay_digest ==
                   overlay_receipt.overlay_digest,
           "campaign consequence authority binds the exact canonical product overlay digest");
    const auto campaign_hash = simulation.canonical_hash();
    expect(campaign_hash == simulation.campaign_hash() && campaign_hash != d4_hash,
           "active canonical hash switches from immutable D4 anchor to campaign authority");
    const auto active_snapshot = simulation.snapshot();
    sim::D4ProjectionSnapshotV1 stale_projection{};
    expect(active_snapshot.dimension == 5U &&
               active_snapshot.canonical_hash == campaign_hash &&
               !simulation.export_d4_projection_snapshot_v1(stale_projection),
           "D5 never publishes a stale D4 snapshot or projection as active authority");
    sim::Command rejected{};
    expect(!simulation.advance_one_tick(std::span(&rejected, 1U)).committed &&
               simulation.canonical_hash() == campaign_hash &&
               simulation.campaign_snapshot().d4_anchor_digest == before.state_digest,
           "post-cutover D4 mutation is rejected without changing campaign or immutable anchor");
    const auto before_intent_hash = simulation.canonical_hash();
    expect(complete_route(simulation, route) &&
               simulation.campaign_snapshot().d5.objective_complete &&
               simulation.campaign_snapshot().d5.axes[4] == 1 &&
               simulation.canonical_hash() == simulation.campaign_hash() &&
               simulation.canonical_hash() != before_intent_hash,
           route == 0U ? "deadline-breach route resolves time/threat/energy seam consequences"
                       : "guarded-approach route resolves distinct time/threat/energy seam consequences");
    expect(simulation.cut_over_to_d5(request) == progression::D4ToD5CutoverStatus::AlreadyInD5,
           "duplicate cutover cannot create a second D5 authority");
  }
}

void test_rejections_are_atomic() {
  const auto catalog = admitted_catalog();
  const auto evidence = make_worldgen_evidence(catalog);
  sim::Simulation simulation({.session_id = 9001U,
                              .master_seed = 9002U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U,
                              .content_setup = content_setup(catalog)});
  complete_d4(simulation);
  const auto before = simulation.campaign_snapshot();
  sim::checkpoint::CanonicalBaseState completed{};
  progression::D4CompletionAttestation attestation{};
  expect(simulation.export_base_state(completed) &&
             simulation.issue_d4_completion_attestation({}, attestation) ==
                 progression::TrustedD4CompletionIssueStatus::Issued,
         "only the completed Simulation provides a D4 cutover attestation");
  auto forged = attestation;
  ++forged.objective_head;
  forged.attestation_digest =
      progression::compute_d4_completion_attestation_digest(forged);
  progression::D4ToD5CampaignCutover forged_campaign{};
  const auto valid_request = request_for(evidence, simulation);
  expect(forged_campaign.cut_over(completed, forged, valid_request) ==
                 progression::D4ToD5CutoverStatus::InvalidCompletion &&
             forged_campaign.phase() == progression::CampaignPhase::D4 &&
             forged_campaign.campaign_hash() == 0U,
         "re-digested forged completion cannot cross the D4 campaign boundary");
  auto request = request_for(evidence, simulation);
  request.expected_d4_canonical_hash++;
  expect(simulation.cut_over_to_d5(request) == progression::D4ToD5CutoverStatus::StaleCanonicalHash &&
             simulation.campaign_snapshot().campaign_hash == before.campaign_hash,
         "stale cutover receipt leaves D4 authority bytes unchanged");
  request = request_for(evidence, simulation);
  request.world_candidate = nullptr;
  expect(simulation.cut_over_to_d5(request) == progression::D4ToD5CutoverStatus::InvalidWorldgenLink &&
             simulation.campaign_phase() == progression::CampaignPhase::D4,
         "missing admitted worldgen link fails closed");
  auto altered = evidence;
  ++altered.candidate.candidate_digest;
  request = request_for(altered, simulation);
  expect(simulation.cut_over_to_d5(request) == progression::D4ToD5CutoverStatus::InvalidWorldgenLink &&
             simulation.campaign_phase() == progression::CampaignPhase::D4,
         "worldgen mismatch cannot publish a D5 candidate");
  request = request_for(evidence, simulation);
  request.projection.hidden_axis_mask = 0U;
  const auto ablation_status = simulation.cut_over_to_d5(request);
  expect(ablation_status == progression::D4ToD5CutoverStatus::SessionRejected &&
             simulation.campaign_phase() == progression::CampaignPhase::D4,
         "x5 disclosure ablation rejects atomically");
  request = request_for(evidence, simulation);
  request.cancellation_requested = true;
  expect(simulation.cut_over_to_d5(request) == progression::D4ToD5CutoverStatus::Cancelled &&
             simulation.campaign_phase() == progression::CampaignPhase::D4,
         "cancelled cutover retains D4 ownership");
}

} // namespace

int main() {
  test_atomic_single_handle_cutover_and_routes();
  test_rejections_are_atomic();
  if (failures != 0) {
    std::cerr << failures << " d4-to-d5 campaign cutover test(s) failed\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
