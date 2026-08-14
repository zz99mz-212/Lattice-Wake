#include "projection/d6/v1/d6_projection_contract_v1.hpp"

// This executable is a test, not a diagnostic-only sample.  Keep checks live
// when a Release harness supplies -DNDEBUG.
#if defined(NDEBUG)
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <iostream>

namespace projection = latticewake::projection::d6::v1;
namespace high = latticewake::sim::progression::high_dimensions;
namespace campaign = latticewake::sim::progression;

namespace {

projection::D6ProjectionFactsV1 make_facts() {
  projection::D6ProjectionFactsV1 facts{};
  facts.source_generation = 901U;
  facts.campaign.phase = campaign::CampaignPhase::D6;
  facts.campaign.canonical_hash = 101U;
  auto& topology = facts.campaign.topology;
  topology.active = true;
  topology.dimension = 6U;
  topology.tick = 40U;
  topology.canonical_head = 102U;
  topology.node_id = 103U;
  topology.axes = {1, 2, 3, 4, 5, 6};
  topology.used_axis_mask = projection::kD6ProjectionAllAxisMaskV1;
  topology.selected_route_id = 501U;
  topology.next_route_step = 1U;
  topology.transit_pending = false;
  for (std::size_t index = 0U; index < facts.route_page.size(); ++index) {
    facts.route_page[index] = {
        .ready = true,
        .route_id = 501U + index,
        .authority_head = topology.canonical_head,
        .policy_digest = 201U + index,
        .projection_schema_id = 301U,
        .metrics = {.energy_cost = 20U + index,
                    .transit_ticks = 5U + index,
                    .cooldown_ticks = 7U + index,
                    .maximum_risk_basis_points =
                        static_cast<std::uint32_t>(2000U + index),
                    .fold_count = 2U,
                    .added_axis_steps = 1U,
                    .touched_axis_mask = projection::kD6ProjectionAllAxisMaskV1,
                    .distinct_cutset_count = 1U},
        .required_axis_mask = projection::kD6ProjectionAllAxisMaskV1,
        .expires_at_tick = 48U,
    };
  }
  facts.selected_transition = {
      .ready = true,
      .route_id = topology.selected_route_id,
      .transition_id = 601U,
      .authority_head = topology.canonical_head,
      .from_node_id = 103U,
      .to_node_id = 104U,
      .affected_axis_mask = static_cast<std::uint16_t>((UINT16_C(1) << 4U) |
                                                        (UINT16_C(1) << 5U)),
      .energy_cost = 20U,
      .arrival_tick = 45U,
      .cooldown_ticks = 7U,
      .risk_basis_points = 2000U,
  };
  return facts;
}

projection::D6ProjectionRequestV1 make_request(
    const projection::D6ProjectionFactsV1& facts) {
  return {.expected_campaign_hash = facts.campaign.canonical_hash,
          .expected_authority_head = facts.campaign.topology.canonical_head};
}

void proposal_has_literal_six_axis_semantics_and_all_preview_costs() {
  const auto facts = make_facts();
  const auto request = make_request(facts);
  projection::D6ProjectionSnapshotV1 output{};
  assert(projection::build_d6_projection_proposal_v1(facts, request, output) ==
         projection::D6ProjectionStatusV1::ProposalPublished);
  assert(output.proposal_only);
  assert(output.structure_size == sizeof(output));
  assert(output.source_generation == facts.source_generation);
  assert(output.campaign_hash == facts.campaign.canonical_hash);
  assert(output.authority_head == facts.campaign.topology.canonical_head);
  assert(output.dimension_cue.text == projection::D6TextCueV1::DimensionSix);
  assert(output.axes[0].semantic == projection::D6AxisSemanticV1::X1TraversalSpine);
  assert(output.axes[1].semantic == projection::D6AxisSemanticV1::X2LateralBypass);
  assert(output.axes[2].semantic == projection::D6AxisSemanticV1::X3Elevation);
  assert(output.axes[3].semantic == projection::D6AxisSemanticV1::X4FoldDepth);
  assert(output.axes[4].semantic ==
         projection::D6AxisSemanticV1::X5CounterfoldPursuitPhase);
  assert(output.axes[5].semantic ==
         projection::D6AxisSemanticV1::X6OrderedSeamComposition);
  assert(!output.axes[0].hidden_in_3d);
  assert(output.axes[3].hidden_in_3d);
  assert(output.axes[5].coordinate == 6);
  assert(output.axes[5].cue.shape_pattern ==
         projection::D6ShapePatternCueV1::OrderedSeamBraid);
  assert(output.axes[5].cue.audio == projection::D6AudioCueV1::AxisX6);
  assert(output.axes[5].cue.haptic == projection::D6HapticCueV1::AxisX6);
  assert(output.routes[0].ready && output.routes[0].selected);
  assert(output.routes[0].energy_cost == 20U);
  assert(output.routes[0].transit_ticks == 5U);
  assert(output.routes[0].cooldown_ticks == 7U);
  assert(output.routes[0].maximum_risk_basis_points == 2000U);
  assert(output.routes[0].cue.text == projection::D6TextCueV1::RouteSelected);
  assert(output.selected_plane.ready);
  assert(output.selected_plane.affected_axis_mask ==
         facts.selected_transition.affected_axis_mask);
  assert(output.selected_plane.arrival_tick == 45U);
  assert(output.selected_plane.energy_cost == 20U);
  assert(output.selected_plane.cooldown_ticks == 7U);
  assert(output.selected_plane.risk_basis_points == 2000U);
  assert(output.selected_plane.cue.shape_pattern ==
         projection::D6ShapePatternCueV1::ArrivalGate);
}

void proposal_is_deterministic_and_all_rejections_are_copy_commit_atomic() {
  const auto facts = make_facts();
  const auto request = make_request(facts);
  projection::D6ProjectionSnapshotV1 first{};
  projection::D6ProjectionSnapshotV1 second{};
  assert(projection::build_d6_projection_proposal_v1(facts, request, first) ==
         projection::D6ProjectionStatusV1::ProposalPublished);
  assert(projection::build_d6_projection_proposal_v1(facts, request, second) ==
         projection::D6ProjectionStatusV1::ProposalPublished);
  assert(first == second);

  auto output = first;
  auto stale = request;
  ++stale.expected_campaign_hash;
  assert(projection::build_d6_projection_proposal_v1(facts, stale, output) ==
         projection::D6ProjectionStatusV1::StaleCampaignHash);
  assert(output == first);

  auto cancelled = request;
  cancelled.cancellation_requested = true;
  assert(projection::build_d6_projection_proposal_v1(facts, cancelled, output) ==
         projection::D6ProjectionStatusV1::Cancelled);
  assert(output == first);

  auto malformed = facts;
  malformed.selected_transition.affected_axis_mask = UINT16_C(1) << 7U;
  assert(projection::build_d6_projection_proposal_v1(malformed, request, output) ==
         projection::D6ProjectionStatusV1::InvalidTransitionFacts);
  assert(output == first);

  auto duplicate_route = facts;
  duplicate_route.route_page[1].route_id = duplicate_route.route_page[0].route_id;
  assert(projection::build_d6_projection_proposal_v1(duplicate_route, request,
                                                      output) ==
         projection::D6ProjectionStatusV1::InvalidRouteFacts);
  assert(output == first);

  auto reduced_motion = request;
  reduced_motion.camera.mode = projection::D6CameraComfortModeV1::ReducedMotion;
  reduced_motion.camera.suppress_nonessential_motion = true;
  assert(projection::build_d6_projection_proposal_v1(facts, reduced_motion,
                                                      output) ==
         projection::D6ProjectionStatusV1::ProposalPublished);
  assert(output.camera.suppress_nonessential_motion);
}

void production_publication_fails_closed_without_an_issuer() {
  const auto facts = make_facts();
  const auto request = make_request(facts);
  projection::D6ProjectionSnapshotV1 output{};
  output.campaign_hash = 999U;
  assert(projection::publish_d6_projection_v1(facts, request, nullptr, output) ==
         projection::D6ProjectionStatusV1::MissingTrustedAdmission);
  assert(output.campaign_hash == 999U);

}

void bounds_are_working_page_budgets_not_route_or_content_ceilings() {
  const auto facts = make_facts();
  auto request = make_request(facts);
  projection::D6ProjectionSnapshotV1 output{};
  request.work_budget = projection::kD6ProjectionMinimumWorkUnitsV1 - 1U;
  assert(projection::build_d6_projection_proposal_v1(facts, request, output) ==
         projection::D6ProjectionStatusV1::BudgetExceeded);
  request.work_budget = projection::kD6ProjectionMaximumWorkUnitsV1;
  assert(projection::build_d6_projection_proposal_v1(facts, request, output) ==
         projection::D6ProjectionStatusV1::ProposalPublished);
  static_assert(projection::kD6ProjectionRoutePageCapacityV1 == 2U);
  static_assert(sizeof(projection::D6ProjectionSnapshotV1) <= 8U * 1024U);
}

}  // namespace

int main() {
  proposal_has_literal_six_axis_semantics_and_all_preview_costs();
  proposal_is_deterministic_and_all_rejections_are_copy_commit_atomic();
  production_publication_fails_closed_without_an_issuer();
  bounds_are_working_page_budgets_not_route_or_content_ceilings();
  std::cout << "D6 projection/readability contract tests passed\n";
  return 0;
}
