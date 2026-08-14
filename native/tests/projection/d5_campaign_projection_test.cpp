#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "content/catalog/d4_fixture.hpp"
#include "projection/d5_campaign_projection.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/worldgen/world_generator.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace progression = latticewake::sim::progression;
namespace projection = latticewake::projection;
namespace sim = latticewake::sim;
namespace universe_progression = latticewake::universe::progression;
namespace worldgen = latticewake::universe::worldgen;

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
         "D4 catalog admits");
  return result;
}

sim::D4ContentSetup content_setup(const catalog::Catalog& source) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(source, bytes) == catalog::AdmissionStatus::Valid,
         "D4 catalog canonicalizes");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = source.header.content_generation,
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

WorldgenEvidence worldgen_evidence(const catalog::Catalog& source) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto contract = universe_progression::d5_live_product_contract();
  WorldgenEvidence result{};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = contract.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                 .maximum_placements = static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  expect(worldgen::generate_world_candidate(request, source, proof, result.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, source, proof,
                                              result.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "D5 worldgen evidence admits");
  return result;
}

sim::Command objective_command(std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind action,
                               const sim::checkpoint::CanonicalBaseState& state) {
  sim::Command command{.session_id = 9001U,
                       .target_tick = tick,
                       .issuer_id = actor,
                       .issuer_sequence = sequence,
                       .kind = action,
                       .actor_id = actor,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  sim::encode_action_payload(command, {.objective_id = state.d4.encounter.objective_id,
                                       .objective_head = state.d4.encounter.objective_head});
  return command;
}

void complete_d4(sim::Simulation& simulation) {
  sim::checkpoint::CanonicalBaseState state{};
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
         "D4 seam ingress commits");
  auto return_vow = [&](std::uint64_t tick, std::uint64_t sequence) {
    sim::Command transition{.session_id = 9001U,
                            .target_tick = tick,
                            .issuer_id = 0U,
                            .issuer_sequence = sequence,
                            .kind = sim::ActionKind::MovePositiveAxis0,
                            .actor_id = 0U,
                            .ruleset_generation = 1U,
                            .content_compatibility_generation = 1U,
                            .tick_pipeline_version = sim::kTickPipelineVersion};
    expect(sim::integration::write_transition_payload(simulation.preview_d4_transition(),
                                                       transition),
           "Return Vow preview encodes");
    expect(simulation.advance_one_tick(std::span(&transition, 1U)).committed &&
               simulation.advance_one_tick({}).committed,
           "Return Vow commits and settles");
  };
  return_vow(2U, 2U);
  return_vow(4U, 3U);
  sim::Command ingress{.session_id = 9001U,
                       .target_tick = 6U,
                       .issuer_id = 0U,
                       .issuer_sequence = 4U,
                       .kind = sim::ActionKind::MoveNegativeAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&ingress, 1U)).committed &&
             simulation.export_base_state(state),
         "D5 ingress is reached");
  auto telegraph = objective_command(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike, state);
  expect(simulation.advance_one_tick(std::span(&telegraph, 1U)).committed &&
             simulation.export_base_state(state),
         "objective telegraph commits");
  auto guard = objective_command(8U, 0U, 5U, sim::ActionKind::GuardObjective, state);
  expect(simulation.advance_one_tick(std::span(&guard, 1U)).committed &&
             simulation.export_base_state(state),
         "objective guard commits");
  auto strike = objective_command(9U, 1U, 2U, sim::ActionKind::CommitBossStrike, state);
  expect(simulation.advance_one_tick(std::span(&strike, 1U)).committed,
         "guarded objective strike completes D4");
}

progression::D5CutoverRequest cutover_request(const WorldgenEvidence& evidence,
                                              const sim::Simulation& simulation) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  return {.expected_d4_canonical_hash = simulation.canonical_hash(),
          .world_candidate = &evidence.candidate,
          .world_admission = &evidence.admission,
          .projection = {.schema_id = policy.projection.schema_id,
                         .hidden_axis_mask = policy.projection.hidden_axis_mask,
                         .route_preview_capacity = policy.projection.required_route_previews,
                         .disclosure_flags = policy.projection.disclosure_flags}};
}

projection::D5CampaignProjectionRequestV1 projection_request(
    const sim::Simulation& simulation) {
  const auto snapshot = simulation.campaign_snapshot();
  return {.expected_campaign_hash = snapshot.campaign_hash,
          .expected_d5_authority_head = snapshot.d5.canonical_head};
}

void test_atomic_disclosure_and_negative_controls() {
  const auto source = admitted_catalog();
  const auto evidence = worldgen_evidence(source);
  sim::Simulation simulation({.session_id = 9001U,
                              .master_seed = 9002U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U,
                              .content_setup = content_setup(source)});
  projection::D5CampaignProjectionSnapshotV1 output{};
  output.campaign_hash = UINT64_C(0xfeed);
  const auto unchanged = output;
  expect(projection::build_d5_campaign_projection_v1(simulation, {}, output) ==
                 projection::D5CampaignProjectionStatusV1::NotInD5 &&
             output == unchanged,
         "D4 cannot publish or overwrite a D5 semantic view");

  complete_d4(simulation);
  expect(simulation.cut_over_to_d5(cutover_request(evidence, simulation)) ==
             progression::D4ToD5CutoverStatus::CutOver,
         "campaign cuts over to D5");
  auto consequence = simulation.campaign_snapshot();
  expect(simulation.confront_d5_deception(
             consequence.campaign_hash, consequence.d5_evidence_chain_head) ==
             progression::D5DeceptionStatus::Confronted,
         "campaign commits the harmed faction confrontation before choice");
  consequence = simulation.campaign_snapshot();
  expect(simulation.choose_d5_aftermath(
             progression::D5AftermathChoice::BindWitness,
             consequence.campaign_hash, consequence.d5_consequence_head) ==
             progression::D5ConsequenceStatus::Selected,
         "campaign records the witness aftermath before route disclosure");
  const auto request = projection_request(simulation);
  const auto before_hash = simulation.campaign_hash();
  expect(projection::build_d5_campaign_projection_v1(simulation, request, output) ==
                 projection::D5CampaignProjectionStatusV1::Published &&
             output.campaign_hash == before_hash && output.d5_authority_head == request.expected_d5_authority_head &&
             output.disclosed_axis_mask == UINT16_C(0x1f) &&
             output.axes[4].role == projection::D5AxisRoleV1::CounterfoldPursuitPhase &&
             output.axes[4].hidden_in_3d_projection &&
             output.axes[4].cue.text == projection::D5AccessibleTextCueV1::CounterfoldPursuitPhase &&
             output.routes[0].ready && !output.routes[1].ready &&
             simulation.campaign_hash() == before_hash,
         "copied D5 view discloses axes and distinct route cost/risk/timing without mutation");

  const auto preserved = output;
  auto cancelled = request;
  cancelled.cancellation_requested = true;
  expect(projection::build_d5_campaign_projection_v1(simulation, cancelled, output) ==
                 projection::D5CampaignProjectionStatusV1::Cancelled && output == preserved,
         "cancel is atomic and reserves no campaign state");
  auto ablated = request;
  ablated.hidden_axis_mask = 0U;
  expect(projection::build_d5_campaign_projection_v1(simulation, ablated, output) ==
                 projection::D5CampaignProjectionStatusV1::HiddenAxisAblated && output == preserved,
         "x5 ablation fails closed");
  auto insufficient = request;
  insufficient.route_preview_capacity = 1U;
  expect(projection::build_d5_campaign_projection_v1(simulation, insufficient, output) ==
                 projection::D5CampaignProjectionStatusV1::RouteCapacityInsufficient && output == preserved,
         "route capacity ablation fails closed");
  auto incomplete = request;
  incomplete.disclosure_flags = 0U;
  expect(projection::build_d5_campaign_projection_v1(simulation, incomplete, output) ==
                 projection::D5CampaignProjectionStatusV1::DisclosureInsufficient && output == preserved,
         "accessibility disclosure ablation fails closed");

  const auto route = simulation.d5_route_previews()[0];
  expect(simulation.submit_d5_intent({.kind = progression::D5IntentKind::SelectRoute,
                                     .route_id = route.route_id,
                                     .authority_head = route.authority_head}).status ==
                 progression::D5IntentStatus::Committed,
         "route selection changes only native campaign authority");
  expect(projection::build_d5_campaign_projection_v1(simulation, request, output) ==
                 projection::D5CampaignProjectionStatusV1::StaleCampaignHead && output == preserved,
         "old campaign view is rejected after a selected route changes its campaign head");
  auto route_head_stale = request;
  route_head_stale.expected_campaign_hash = simulation.campaign_hash();
  expect(projection::build_d5_campaign_projection_v1(simulation, route_head_stale, output) ==
                 projection::D5CampaignProjectionStatusV1::StaleD5AuthorityHead && output == preserved,
         "old route authority head is rejected even with a refreshed campaign hash");
  const auto selected_request = projection_request(simulation);
  expect(projection::build_d5_campaign_projection_v1(simulation, selected_request, output) ==
                 projection::D5CampaignProjectionStatusV1::Published &&
             output.transit.selected_route_id == route.route_id &&
             output.transit.next_route_step == 0U && !output.seam_arrival.ready,
         "selected route and next step disclose before the ordinary edge");
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto selected = simulation.campaign_snapshot().d5;
  expect(simulation.submit_d5_intent({.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                                     .route_id = route.route_id,
                                     .transition_id = policy.routes[0].steps[0].transition_id,
                                     .authority_head = selected.canonical_head}).status ==
                 progression::D5IntentStatus::Committed,
         "ordinary step reaches a previewable seam");
  expect(projection::build_d5_campaign_projection_v1(simulation, projection_request(simulation), output) ==
                 projection::D5CampaignProjectionStatusV1::Published &&
             output.seam_arrival.ready && output.seam_arrival.route_id == route.route_id &&
             output.seam_arrival.arrival_tick > output.tick &&
             output.seam_arrival.destination.axes[4] == 1 &&
             output.seam_arrival.cue.shape == projection::D5AccessibleShapeCueV1::SeamGate,
         "seam preview discloses copied arrival and accessible cue identities");
}

} // namespace

int main() {
  test_atomic_disclosure_and_negative_controls();
  if (failures != 0) {
    std::cerr << failures << " D5 campaign projection test(s) failed\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
