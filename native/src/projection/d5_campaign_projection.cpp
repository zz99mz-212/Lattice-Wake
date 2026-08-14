#include "projection/d5_campaign_projection.hpp"

#include <limits>

namespace latticewake::projection {
namespace {

[[nodiscard]] constexpr D5AccessibleCueIdentityV1 axis_cue(
    std::size_t axis) noexcept {
  return axis == 4U
             ? D5AccessibleCueIdentityV1{
                   .text = D5AccessibleTextCueV1::CounterfoldPursuitPhase,
                   .shape = D5AccessibleShapeCueV1::CounterfoldRibbon,
                   .tone = D5AccessibleToneCueV1::HiddenAxisStep,
                   .haptic = D5AccessibleHapticCueV1::HiddenAxisStep}
             : D5AccessibleCueIdentityV1{};
}

[[nodiscard]] constexpr D5AccessibleCueIdentityV1 route_cue(
    std::size_t route_index, bool selected) noexcept {
  if (selected) {
    return {.text = D5AccessibleTextCueV1::SelectedRoute,
            .shape = D5AccessibleShapeCueV1::SelectedRouteMarker,
            .tone = D5AccessibleToneCueV1::RouteSelected,
            .haptic = D5AccessibleHapticCueV1::RouteSelected};
  }
  return route_index == 0U
             ? D5AccessibleCueIdentityV1{
                   .text = D5AccessibleTextCueV1::RouteOne,
                   .shape = D5AccessibleShapeCueV1::RouteRibbonOne,
                   .tone = D5AccessibleToneCueV1::RouteOneAvailable,
                   .haptic = D5AccessibleHapticCueV1::RouteOneAvailable}
             : D5AccessibleCueIdentityV1{
                   .text = D5AccessibleTextCueV1::RouteTwo,
                   .shape = D5AccessibleShapeCueV1::RouteRibbonTwo,
                   .tone = D5AccessibleToneCueV1::RouteTwoAvailable,
                   .haptic = D5AccessibleHapticCueV1::RouteTwoAvailable};
}

[[nodiscard]] constexpr bool same_observation(
    const sim::progression::D5CampaignSnapshot& left,
    const sim::progression::D5CampaignSnapshot& right) noexcept {
  const auto& a = left.d5;
  const auto& b = right.d5;
  return left.phase == right.phase && left.campaign_hash == right.campaign_hash &&
         left.d4_anchor_digest == right.d4_anchor_digest &&
         left.d4_completion_digest == right.d4_completion_digest &&
         left.policy_digest == right.policy_digest &&
         left.worldgen_link == right.worldgen_link && a.active == b.active &&
         a.objective_complete == b.objective_complete && a.tick == b.tick &&
         a.canonical_head == b.canonical_head && a.node_id == b.node_id &&
         a.axes == b.axes && a.energy == b.energy &&
         a.selected_route_id == b.selected_route_id &&
         a.next_route_step == b.next_route_step &&
         a.transit_phase == b.transit_phase;
}

} // namespace

D5CampaignProjectionStatusV1 build_d5_campaign_projection_v1(
    const sim::Simulation& simulation, const D5CampaignProjectionRequestV1& request,
    D5CampaignProjectionSnapshotV1& output) noexcept {
  if (request.cancellation_requested) {
    return D5CampaignProjectionStatusV1::Cancelled;
  }
  if ((request.hidden_axis_mask & kD5CampaignHiddenAxisMaskV1) == 0U) {
    return D5CampaignProjectionStatusV1::HiddenAxisAblated;
  }
  if (request.route_preview_capacity < kD5CampaignRouteCapacityV1) {
    return D5CampaignProjectionStatusV1::RouteCapacityInsufficient;
  }
  if ((request.disclosure_flags & kD5CampaignRequiredDisclosuresV1) !=
      kD5CampaignRequiredDisclosuresV1) {
    return D5CampaignProjectionStatusV1::DisclosureInsufficient;
  }

  const auto before = simulation.campaign_snapshot();
  if (before.phase != sim::progression::CampaignPhase::D5 || !before.d5.active) {
    return D5CampaignProjectionStatusV1::NotInD5;
  }
  if (request.expected_campaign_hash != before.campaign_hash) {
    return D5CampaignProjectionStatusV1::StaleCampaignHead;
  }
  if (request.expected_d5_authority_head != before.d5.canonical_head) {
    return D5CampaignProjectionStatusV1::StaleD5AuthorityHead;
  }
  if (before.d5.tick == std::numeric_limits<std::uint64_t>::max()) {
    return D5CampaignProjectionStatusV1::SourceChanged;
  }

  const auto routes = simulation.d5_route_previews();
  const auto seam = before.d5.selected_route_id == 0U
                        ? sim::progression::D5SeamPreview{}
                        : simulation.preview_d5_seam(before.d5.selected_route_id);

  D5CampaignProjectionSnapshotV1 candidate{};
  candidate.structure_size = static_cast<std::uint32_t>(sizeof(candidate));
  candidate.source_generation = before.d5.tick + 1U;
  candidate.campaign_hash = before.campaign_hash;
  candidate.d5_authority_head = before.d5.canonical_head;
  candidate.tick = before.d5.tick;
  candidate.d4_anchor_digest = before.d4_anchor_digest;
  candidate.d4_completion_digest = before.d4_completion_digest;
  candidate.policy_digest = before.policy_digest;
  candidate.worldgen_evidence_head = before.worldgen_link.world_admission_evidence_head;
  candidate.disclosed_axis_mask =
      static_cast<std::uint16_t>((UINT16_C(1) << kD5CampaignAxisCountV1) - 1U);
  candidate.dimension_cue = {.text = D5AccessibleTextCueV1::DimensionFive,
                             .shape = D5AccessibleShapeCueV1::FiveAxisLattice,
                             .tone = D5AccessibleToneCueV1::DimensionEntered,
                             .haptic = D5AccessibleHapticCueV1::DimensionEntered};
  for (std::size_t axis = 0; axis < candidate.axes.size(); ++axis) {
    candidate.axes[axis] = {
        .axis_index = static_cast<std::uint8_t>(axis),
        .role = axis == 4U ? D5AxisRoleV1::CounterfoldPursuitPhase
                           : D5AxisRoleV1::InheritedSpatial,
        .hidden_in_3d_projection = axis == 4U,
        .coordinate = before.d5.axes[axis],
        .cue = axis_cue(axis),
    };
  }
  for (std::size_t index = 0; index < candidate.routes.size(); ++index) {
    const auto& source = routes[index];
    const bool selected = source.route_id != 0U &&
                          source.route_id == before.d5.selected_route_id;
    candidate.routes[index] = {.ready = source.ready,
                               .route_id = source.route_id,
                               .authority_head = source.authority_head,
                               .start_node_id = source.start_node_id,
                               .objective_node_id = source.objective_node_id,
                               .metrics = source.metrics,
                               .required_hidden_axis = source.required_hidden_axis,
                               .cue = route_cue(index, selected)};
  }
  candidate.transit = {
      .phase = before.d5.transit_phase,
      .in_transit = before.d5.transit_phase ==
                    universe::ActorTransitState::Phase::InTransit,
      .selected_route_id = before.d5.selected_route_id,
      .next_route_step = before.d5.next_route_step,
      .node_id = before.d5.node_id,
      .energy = before.d5.energy,
      .cue = before.d5.transit_phase == universe::ActorTransitState::Phase::InTransit
                 ? D5AccessibleCueIdentityV1{
                       .text = D5AccessibleTextCueV1::TransitPending,
                       .shape = D5AccessibleShapeCueV1::TransitPulse,
                       .tone = D5AccessibleToneCueV1::TransitInProgress,
                       .haptic = D5AccessibleHapticCueV1::TransitInProgress}
                 : route_cue(0U, before.d5.selected_route_id != 0U),
  };
  if (seam.ready) {
    candidate.seam_arrival = {.ready = true,
                              .route_id = seam.route_id,
                              .authority_head = seam.authority_head,
                              .seam_id = seam.plan.seam_id,
                              .departure_tick = seam.plan.departure_tick,
                              .arrival_tick = seam.plan.arrival_tick,
                              .expires_at_tick = seam.plan.expires_at_tick,
                              .remaining_energy = seam.plan.remaining_energy,
                              .destination = seam.plan.destination,
                              .cue = {.text = D5AccessibleTextCueV1::SeamArrival,
                                      .shape = D5AccessibleShapeCueV1::SeamGate,
                                      .tone = D5AccessibleToneCueV1::SeamArrivalReady,
                                      .haptic = D5AccessibleHapticCueV1::SeamArrivalReady}};
  }

  const auto after = simulation.campaign_snapshot();
  if (!same_observation(before, after)) {
    return D5CampaignProjectionStatusV1::SourceChanged;
  }
  output = candidate;
  return D5CampaignProjectionStatusV1::Published;
}

} // namespace latticewake::projection
