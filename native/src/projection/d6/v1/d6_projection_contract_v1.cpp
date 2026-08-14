#include "projection/d6/v1/d6_projection_contract_v1.hpp"

#include <limits>

namespace latticewake::projection::d6::v1 {
namespace {

[[nodiscard]] constexpr D6AccessibleCueIdentityV1 axis_cue(
    std::size_t axis) noexcept {
  switch (axis) {
    case 0U:
      return {.text = D6TextCueV1::X1TraversalSpine,
              .shape_pattern = D6ShapePatternCueV1::SpineLine,
              .audio = D6AudioCueV1::AxisX1,
              .haptic = D6HapticCueV1::AxisX1};
    case 1U:
      return {.text = D6TextCueV1::X2LateralBypass,
              .shape_pattern = D6ShapePatternCueV1::BypassChevron,
              .audio = D6AudioCueV1::AxisX2,
              .haptic = D6HapticCueV1::AxisX2};
    case 2U:
      return {.text = D6TextCueV1::X3Elevation,
              .shape_pattern = D6ShapePatternCueV1::ElevationRung,
              .audio = D6AudioCueV1::AxisX3,
              .haptic = D6HapticCueV1::AxisX3};
    case 3U:
      return {.text = D6TextCueV1::X4FoldDepth,
              .shape_pattern = D6ShapePatternCueV1::FoldDepthContour,
              .audio = D6AudioCueV1::AxisX4,
              .haptic = D6HapticCueV1::AxisX4};
    case 4U:
      return {.text = D6TextCueV1::X5CounterfoldPursuitPhase,
              .shape_pattern = D6ShapePatternCueV1::CounterfoldRibbon,
              .audio = D6AudioCueV1::AxisX5,
              .haptic = D6HapticCueV1::AxisX5};
    case 5U:
      return {.text = D6TextCueV1::X6OrderedSeamComposition,
              .shape_pattern = D6ShapePatternCueV1::OrderedSeamBraid,
              .audio = D6AudioCueV1::AxisX6,
              .haptic = D6HapticCueV1::AxisX6};
    default:
      return {};
  }
}

[[nodiscard]] constexpr D6AccessibleCueIdentityV1 route_cue(
    bool selected) noexcept {
  return selected
             ? D6AccessibleCueIdentityV1{
                   .text = D6TextCueV1::RouteSelected,
                   .shape_pattern = D6ShapePatternCueV1::SelectedRouteMarker,
                   .audio = D6AudioCueV1::RouteSelected,
                   .haptic = D6HapticCueV1::RouteSelected}
             : D6AccessibleCueIdentityV1{
                   .text = D6TextCueV1::RouteAvailable,
                   .shape_pattern = D6ShapePatternCueV1::RouteRibbon,
                   .audio = D6AudioCueV1::RouteAvailable,
                   .haptic = D6HapticCueV1::RouteAvailable};
}

[[nodiscard]] constexpr D6AccessibleCueIdentityV1 plane_cue(
    bool transit_pending) noexcept {
  return transit_pending
             ? D6AccessibleCueIdentityV1{
                   .text = D6TextCueV1::TransitPending,
                   .shape_pattern = D6ShapePatternCueV1::TransitPulse,
                   .audio = D6AudioCueV1::TransitPending,
                   .haptic = D6HapticCueV1::TransitPending}
             : D6AccessibleCueIdentityV1{
                   .text = D6TextCueV1::ArrivalPreview,
                   .shape_pattern = D6ShapePatternCueV1::ArrivalGate,
                   .audio = D6AudioCueV1::ArrivalPreview,
                   .haptic = D6HapticCueV1::ArrivalPreview};
}

[[nodiscard]] constexpr bool valid_camera(
    const D6CameraComfortV1& camera) noexcept {
  for (std::size_t left = 0U; left < camera.visible_axes.size(); ++left) {
    if (camera.visible_axes[left] >= kD6ProjectionAxisCountV1) return false;
    for (std::size_t right = left + 1U; right < camera.visible_axes.size();
         ++right) {
      if (camera.visible_axes[left] == camera.visible_axes[right]) return false;
    }
  }
  if (!camera.lock_horizon || !camera.require_textual_plane_summary ||
      !camera.require_audio_haptic_mirror) {
    return false;
  }
  switch (camera.mode) {
    case D6CameraComfortModeV1::Anchored:
    case D6CameraComfortModeV1::AudioFirst:
      return !camera.suppress_nonessential_motion;
    case D6CameraComfortModeV1::ReducedMotion:
      return camera.suppress_nonessential_motion;
  }
  return false;
}

[[nodiscard]] constexpr bool route_is_empty(
    const sim::progression::high_dimensions::HighDimensionRoutePreview& route)
    noexcept {
  return !route.ready && route.route_id == 0U && route.authority_head == 0U &&
         route.policy_digest == 0U && route.projection_schema_id == 0U &&
         route.required_axis_mask == 0U && route.expires_at_tick == 0U &&
         route.metrics == universe::progression::high_dimensions::
                              HighDimensionRouteMetrics{};
}

[[nodiscard]] constexpr bool transition_is_empty(
    const sim::progression::high_dimensions::HighDimensionTransitionPreview&
        transition) noexcept {
  return !transition.ready && transition.route_id == 0U &&
         transition.transition_id == 0U && transition.authority_head == 0U &&
         transition.from_node_id == 0U && transition.to_node_id == 0U &&
         transition.affected_axis_mask == 0U && transition.energy_cost == 0U &&
         transition.arrival_tick == 0U && transition.cooldown_ticks == 0U &&
         transition.risk_basis_points == 0U;
}

[[nodiscard]] D6ProjectionStatusV1 validate(
    const D6ProjectionFactsV1& facts, const D6ProjectionRequestV1& request)
    noexcept {
  if (request.version != kD6ProjectionContractVersionV1 ||
      !valid_camera(request.camera)) {
    return D6ProjectionStatusV1::InvalidRequest;
  }
  if (request.work_budget < kD6ProjectionMinimumWorkUnitsV1 ||
      request.work_budget > kD6ProjectionMaximumWorkUnitsV1) {
    return D6ProjectionStatusV1::BudgetExceeded;
  }
  if (request.disclosed_axis_mask != kD6ProjectionAllAxisMaskV1) {
    return D6ProjectionStatusV1::InvalidAxisDisclosure;
  }

  const auto& campaign = facts.campaign;
  const auto& topology = campaign.topology;
  if (campaign.phase != sim::progression::CampaignPhase::D6 ||
      !topology.active || topology.dimension != kD6ProjectionAxisCountV1 ||
      campaign.canonical_hash == 0U || topology.canonical_head == 0U ||
      topology.used_axis_mask != kD6ProjectionAllAxisMaskV1 ||
      facts.source_generation == 0U) {
    return D6ProjectionStatusV1::NotActiveD6;
  }
  if (request.expected_campaign_hash != campaign.canonical_hash) {
    return D6ProjectionStatusV1::StaleCampaignHash;
  }
  if (request.expected_authority_head != topology.canonical_head) {
    return D6ProjectionStatusV1::StaleAuthorityHead;
  }
  if (topology.tick == std::numeric_limits<std::uint64_t>::max()) {
    return D6ProjectionStatusV1::ArithmeticOverflow;
  }

  // The admitted high-dimension policy exposes exactly two simultaneous route
  // choices.  Keep duplicate detection O(1) rather than turning a future
  // enlarged working page into an accidental O(N^2) scan; a larger page needs
  // a versioned uniqueness index as part of its continuation contract.
  static_assert(kD6ProjectionRoutePageCapacityV1 == 2U);
  if (facts.route_page[0].ready && facts.route_page[1].ready &&
      facts.route_page[0].route_id == facts.route_page[1].route_id) {
    return D6ProjectionStatusV1::InvalidRouteFacts;
  }

  bool selected_route_found = topology.selected_route_id == 0U;
  for (std::size_t index = 0U; index < facts.route_page.size(); ++index) {
    const auto& route = facts.route_page[index];
    if (!route.ready) {
      if (!route_is_empty(route)) return D6ProjectionStatusV1::InvalidRouteFacts;
      continue;
    }
    if (route.route_id == 0U || route.authority_head != topology.canonical_head ||
        route.policy_digest == 0U || route.projection_schema_id == 0U ||
        route.required_axis_mask == 0U ||
        (route.required_axis_mask & ~kD6ProjectionAllAxisMaskV1) != 0U ||
        route.metrics.maximum_risk_basis_points > 10000U ||
        route.expires_at_tick < topology.tick) {
      return D6ProjectionStatusV1::InvalidRouteFacts;
    }
    selected_route_found = selected_route_found ||
                           route.route_id == topology.selected_route_id;
  }
  if (!selected_route_found) return D6ProjectionStatusV1::InvalidRouteFacts;

  const auto& transition = facts.selected_transition;
  if (!transition.ready) {
    return transition_is_empty(transition) ? D6ProjectionStatusV1::ProposalPublished
                                           : D6ProjectionStatusV1::InvalidTransitionFacts;
  }
  if (topology.selected_route_id == 0U ||
      transition.route_id != topology.selected_route_id ||
      transition.transition_id == 0U ||
      transition.authority_head != topology.canonical_head ||
      transition.from_node_id == 0U || transition.to_node_id == 0U ||
      transition.affected_axis_mask == 0U ||
      (transition.affected_axis_mask & ~kD6ProjectionAllAxisMaskV1) != 0U ||
      transition.arrival_tick < topology.tick ||
      transition.risk_basis_points > 10000U) {
    return D6ProjectionStatusV1::InvalidTransitionFacts;
  }
  return D6ProjectionStatusV1::ProposalPublished;
}

}  // namespace

D6ProjectionStatusV1 build_d6_projection_proposal_v1(
    D6ProjectionFactsV1 facts, const D6ProjectionRequestV1& request,
    D6ProjectionSnapshotV1& output) noexcept {
  if (request.cancellation_requested) return D6ProjectionStatusV1::Cancelled;
  const auto validation = validate(facts, request);
  if (validation != D6ProjectionStatusV1::ProposalPublished) return validation;
  if (request.cancellation_requested) return D6ProjectionStatusV1::Cancelled;

  const auto& topology = facts.campaign.topology;
  D6ProjectionSnapshotV1 candidate{};
  candidate.structure_size = static_cast<std::uint32_t>(sizeof(candidate));
  candidate.proposal_only = true;
  candidate.source_generation = facts.source_generation;
  candidate.campaign_hash = facts.campaign.canonical_hash;
  candidate.authority_head = topology.canonical_head;
  candidate.tick = topology.tick;
  candidate.selected_route_id = topology.selected_route_id;
  candidate.next_route_step = topology.next_route_step;
  candidate.transit_pending = topology.transit_pending;
  candidate.camera = request.camera;
  candidate.dimension_cue = {.text = D6TextCueV1::DimensionSix,
                             .shape_pattern = D6ShapePatternCueV1::SixAxisLattice,
                             .audio = D6AudioCueV1::DimensionEntered,
                             .haptic = D6HapticCueV1::DimensionEntered};
  for (std::size_t axis = 0U; axis < candidate.axes.size(); ++axis) {
    candidate.axes[axis] = {
        .axis_index = static_cast<std::uint8_t>(axis),
        .semantic = static_cast<D6AxisSemanticV1>(axis + 1U),
        .hidden_in_3d = axis >= 3U,
        .coordinate = topology.axes[axis],
        .cue = axis_cue(axis),
    };
  }
  for (std::size_t index = 0U; index < candidate.routes.size(); ++index) {
    const auto& route = facts.route_page[index];
    const bool selected = route.ready && route.route_id == topology.selected_route_id;
    candidate.routes[index] = {
        .ready = route.ready,
        .selected = selected,
        .route_id = route.route_id,
        .authority_head = route.authority_head,
        .required_axis_mask = route.required_axis_mask,
        .energy_cost = route.metrics.energy_cost,
        .transit_ticks = route.metrics.transit_ticks,
        .cooldown_ticks = route.metrics.cooldown_ticks,
        .maximum_risk_basis_points = route.metrics.maximum_risk_basis_points,
        .cue = route.ready ? route_cue(selected) : D6AccessibleCueIdentityV1{},
    };
  }
  if (facts.selected_transition.ready) {
    const auto& transition = facts.selected_transition;
    candidate.selected_plane = {
        .ready = true,
        .route_id = transition.route_id,
        .transition_id = transition.transition_id,
        .authority_head = transition.authority_head,
        .affected_axis_mask = transition.affected_axis_mask,
        .from_node_id = transition.from_node_id,
        .to_node_id = transition.to_node_id,
        .energy_cost = transition.energy_cost,
        .arrival_tick = transition.arrival_tick,
        .cooldown_ticks = transition.cooldown_ticks,
        .risk_basis_points = transition.risk_basis_points,
        .cue = plane_cue(topology.transit_pending),
    };
  }

  if (request.cancellation_requested) return D6ProjectionStatusV1::Cancelled;
  output = candidate;
  return D6ProjectionStatusV1::ProposalPublished;
}

D6ProjectionStatusV1 publish_d6_projection_v1(
    const D6ProjectionFactsV1& facts, const D6ProjectionRequestV1& request,
    const D6ProjectionTrustedAdmissionV1* admission,
    D6ProjectionSnapshotV1& output) noexcept {
  (void)facts;
  (void)output;
  if (request.cancellation_requested) return D6ProjectionStatusV1::Cancelled;
  (void)admission;
  // D6-PROJ-READ-001 has no trusted admission owner.  The pointer is present
  // only to reserve the future integration seam; it is neither dereferenced
  // nor trusted, so a caller cannot manufacture a publication capability.
  return D6ProjectionStatusV1::MissingTrustedAdmission;
}

}  // namespace latticewake::projection::d6::v1
