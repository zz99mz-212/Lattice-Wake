#include "interop/d5_projection_v1_internal.hpp"

#include <cstddef>
#include <limits>

namespace latticewake::interop::d5_projection::v1 {
namespace {

[[nodiscard]] constexpr arena_d5_accessible_cue_v1 copy_cue(
    const projection::D5AccessibleCueIdentityV1& source) noexcept {
  return {.text = static_cast<std::uint16_t>(source.text),
          .shape = static_cast<std::uint16_t>(source.shape),
          .tone = static_cast<std::uint16_t>(source.tone),
          .haptic = static_cast<std::uint16_t>(source.haptic)};
}

[[nodiscard]] constexpr bool same_cue(
    const projection::D5AccessibleCueIdentityV1& actual,
    projection::D5AccessibleTextCueV1 text,
    projection::D5AccessibleShapeCueV1 shape,
    projection::D5AccessibleToneCueV1 tone,
    projection::D5AccessibleHapticCueV1 haptic) noexcept {
  return actual.text == text && actual.shape == shape && actual.tone == tone &&
         actual.haptic == haptic;
}

[[nodiscard]] constexpr bool no_cue(
    const projection::D5AccessibleCueIdentityV1& actual) noexcept {
  return same_cue(actual, projection::D5AccessibleTextCueV1::None,
                  projection::D5AccessibleShapeCueV1::None,
                  projection::D5AccessibleToneCueV1::None,
                  projection::D5AccessibleHapticCueV1::None);
}

[[nodiscard]] constexpr bool route_cue(
    const projection::D5AccessibleCueIdentityV1& actual, std::size_t index,
    bool selected) noexcept {
  if (selected) {
    return same_cue(actual, projection::D5AccessibleTextCueV1::SelectedRoute,
                    projection::D5AccessibleShapeCueV1::SelectedRouteMarker,
                    projection::D5AccessibleToneCueV1::RouteSelected,
                    projection::D5AccessibleHapticCueV1::RouteSelected);
  }
  return index == 0U
             ? same_cue(actual, projection::D5AccessibleTextCueV1::RouteOne,
                        projection::D5AccessibleShapeCueV1::RouteRibbonOne,
                        projection::D5AccessibleToneCueV1::RouteOneAvailable,
                        projection::D5AccessibleHapticCueV1::RouteOneAvailable)
             : same_cue(actual, projection::D5AccessibleTextCueV1::RouteTwo,
                        projection::D5AccessibleShapeCueV1::RouteRibbonTwo,
                        projection::D5AccessibleToneCueV1::RouteTwoAvailable,
                        projection::D5AccessibleHapticCueV1::RouteTwoAvailable);
}

[[nodiscard]] constexpr bool valid_axis(const projection::D5AxisDisclosureV1& axis,
                                        std::size_t index) noexcept {
  if (axis.axis_index != static_cast<std::uint8_t>(index)) return false;
  if (index == 4U) {
    return axis.role == projection::D5AxisRoleV1::CounterfoldPursuitPhase &&
           axis.hidden_in_3d_projection &&
           same_cue(axis.cue,
                    projection::D5AccessibleTextCueV1::CounterfoldPursuitPhase,
                    projection::D5AccessibleShapeCueV1::CounterfoldRibbon,
                    projection::D5AccessibleToneCueV1::HiddenAxisStep,
                    projection::D5AccessibleHapticCueV1::HiddenAxisStep);
  }
  return axis.role == projection::D5AxisRoleV1::InheritedSpatial &&
         !axis.hidden_in_3d_projection && no_cue(axis.cue);
}

[[nodiscard]] constexpr bool valid_route(
    const projection::D5RouteDisclosureV1& route, std::size_t index,
    std::uint64_t selected_route_id) noexcept {
  const bool selected = route.route_id != 0U && route.route_id == selected_route_id;
  if (!route_cue(route.cue, index, selected)) return false;
  if (!route.ready) {
    return route.route_id == 0U && route.authority_head == 0U &&
           route.start_node_id == 0U && route.objective_node_id == 0U &&
           route.required_hidden_axis == 0U &&
           route.metrics == universe::progression::RouteMetrics{};
  }
  return route.route_id != 0U && route.authority_head != 0U &&
         route.start_node_id != 0U && route.objective_node_id != 0U &&
         route.required_hidden_axis == 4U && route.metrics.energy_cost != 0U &&
         route.metrics.transit_ticks != 0U && route.metrics.cooldown_ticks != 0U &&
         route.metrics.ordinary_steps != 0U && route.metrics.added_axis_steps != 0U;
}

[[nodiscard]] constexpr bool contains_ready_route(
    const projection::D5CampaignProjectionSnapshotV1& source,
    std::uint64_t route_id) noexcept {
  for (const auto& route : source.routes) {
    if (route.ready && route.route_id == route_id) return true;
  }
  return false;
}

[[nodiscard]] constexpr bool valid_transit(
    const projection::D5CampaignProjectionSnapshotV1& source) noexcept {
  const auto& transit = source.transit;
  const bool is_in_transit =
      transit.phase == universe::ActorTransitState::Phase::InTransit;
  if ((transit.phase != universe::ActorTransitState::Phase::AtNode && !is_in_transit) ||
      transit.in_transit != is_in_transit || transit.node_id == 0U ||
      transit.energy == 0U) {
    return false;
  }
  if (transit.selected_route_id == 0U) {
    return transit.next_route_step == 0U && route_cue(transit.cue, 0U, false);
  }
  if (!contains_ready_route(source, transit.selected_route_id)) return false;
  return is_in_transit
             ? same_cue(transit.cue,
                        projection::D5AccessibleTextCueV1::TransitPending,
                        projection::D5AccessibleShapeCueV1::TransitPulse,
                        projection::D5AccessibleToneCueV1::TransitInProgress,
                        projection::D5AccessibleHapticCueV1::TransitInProgress)
             : route_cue(transit.cue, 0U, true);
}

[[nodiscard]] constexpr bool valid_seam_arrival(
    const projection::D5CampaignProjectionSnapshotV1& source) noexcept {
  const auto& seam = source.seam_arrival;
  if (!seam.ready) {
    return seam.route_id == 0U && seam.authority_head == 0U && seam.seam_id == 0U &&
           seam.departure_tick == 0U && seam.arrival_tick == 0U &&
           seam.expires_at_tick == 0U && seam.remaining_energy == 0U &&
           seam.destination == universe::Coordinate{} && no_cue(seam.cue);
  }
  if (seam.route_id == 0U || seam.authority_head == 0U || seam.seam_id == 0U ||
      seam.remaining_energy == 0U || seam.destination.dimension != 5U ||
      seam.departure_tick > seam.arrival_tick || seam.arrival_tick > seam.expires_at_tick ||
      seam.route_id != source.transit.selected_route_id ||
      !contains_ready_route(source, seam.route_id)) {
    return false;
  }
  for (std::size_t index = 5U; index < seam.destination.axes.size(); ++index) {
    if (seam.destination.axes[index] != 0) return false;
  }
  return same_cue(seam.cue, projection::D5AccessibleTextCueV1::SeamArrival,
                  projection::D5AccessibleShapeCueV1::SeamGate,
                  projection::D5AccessibleToneCueV1::SeamArrivalReady,
                  projection::D5AccessibleHapticCueV1::SeamArrivalReady);
}

[[nodiscard]] constexpr bool valid_source(
    const projection::D5CampaignProjectionSnapshotV1& source) noexcept {
  if (source.version != projection::kD5CampaignProjectionVersionV1 ||
      source.structure_size != static_cast<std::uint32_t>(sizeof(source)) ||
      source.tick == std::numeric_limits<std::uint64_t>::max() ||
      source.source_generation != source.tick + 1U ||
      source.campaign_hash == 0U || source.d5_authority_head == 0U ||
      source.d4_anchor_digest == 0U || source.d4_completion_digest == 0U ||
      source.policy_digest == 0U || source.worldgen_evidence_head == 0U ||
      source.disclosed_axis_mask != UINT16_C(0x1f)) {
    return false;
  }
  if (!same_cue(source.dimension_cue,
                projection::D5AccessibleTextCueV1::DimensionFive,
                projection::D5AccessibleShapeCueV1::FiveAxisLattice,
                projection::D5AccessibleToneCueV1::DimensionEntered,
                projection::D5AccessibleHapticCueV1::DimensionEntered)) {
    return false;
  }
  for (std::size_t index = 0; index < source.axes.size(); ++index) {
    if (!valid_axis(source.axes[index], index)) return false;
  }
  for (std::size_t index = 0; index < source.routes.size(); ++index) {
    if (!valid_route(source.routes[index], index, source.transit.selected_route_id)) {
      return false;
    }
  }
  return valid_transit(source) && valid_seam_arrival(source);
}

}  // namespace

arena_result export_projection(const projection::D5CampaignProjectionSnapshotV1& source,
                               arena_d5_projection_v1& output) noexcept {
  if (!valid_source(source)) return ARENA_RESULT_INTERNAL_FAILURE;

  arena_d5_projection_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_D5_PROJECTION_ABI_VERSION_V1;
  candidate.source_generation = source.source_generation;
  candidate.campaign_hash = source.campaign_hash;
  candidate.d5_authority_head = source.d5_authority_head;
  candidate.tick = source.tick;
  candidate.d4_anchor_digest = source.d4_anchor_digest;
  candidate.d4_completion_digest = source.d4_completion_digest;
  candidate.policy_digest = source.policy_digest;
  candidate.worldgen_evidence_head = source.worldgen_evidence_head;
  candidate.dimension = ARENA_D5_PROJECTION_DIMENSION_V1;
  candidate.disclosed_axis_mask = source.disclosed_axis_mask;
  candidate.dimension_cue = copy_cue(source.dimension_cue);

  for (std::size_t index = 0; index < source.axes.size(); ++index) {
    const auto& axis = source.axes[index];
    candidate.axes[index] = {.axis_index = axis.axis_index,
                              .role = static_cast<std::uint8_t>(axis.role),
                              .hidden_in_3d_projection = static_cast<std::uint8_t>(
                                  axis.hidden_in_3d_projection ? 1U : 0U),
                              .reserved_must_be_zero = 0U,
                              .coordinate = axis.coordinate,
                              .cue = copy_cue(axis.cue)};
  }
  for (std::size_t index = 0; index < source.routes.size(); ++index) {
    const auto& route = source.routes[index];
    candidate.routes[index] = {
        .ready = route.ready ? UINT32_C(1) : UINT32_C(0),
        .required_hidden_axis = static_cast<std::uint32_t>(route.required_hidden_axis),
        .route_id = route.route_id,
        .authority_head = route.authority_head,
        .start_node_id = route.start_node_id,
        .objective_node_id = route.objective_node_id,
        .energy_cost = route.metrics.energy_cost,
        .transit_ticks = route.metrics.transit_ticks,
        .cooldown_ticks = route.metrics.cooldown_ticks,
        .maximum_risk_basis_points = route.metrics.maximum_risk_basis_points,
        .ordinary_steps = route.metrics.ordinary_steps,
        .added_axis_steps = route.metrics.added_axis_steps,
        .cue = copy_cue(route.cue)};
  }
  candidate.transit = {
      .phase = static_cast<std::uint32_t>(source.transit.phase),
      .in_transit = source.transit.in_transit ? UINT32_C(1) : UINT32_C(0),
      .selected_route_id = source.transit.selected_route_id,
      .next_route_step = source.transit.next_route_step,
      .reserved_must_be_zero = 0U,
      .node_id = source.transit.node_id,
      .energy = source.transit.energy,
      .cue = copy_cue(source.transit.cue)};
  candidate.seam_arrival = {
      .ready = source.seam_arrival.ready ? UINT32_C(1) : UINT32_C(0),
      .destination_dimension = source.seam_arrival.ready
                                   ? static_cast<std::uint32_t>(source.seam_arrival.destination.dimension)
                                   : UINT32_C(0),
      .route_id = source.seam_arrival.route_id,
      .authority_head = source.seam_arrival.authority_head,
      .seam_id = source.seam_arrival.seam_id,
      .departure_tick = source.seam_arrival.departure_tick,
      .arrival_tick = source.seam_arrival.arrival_tick,
      .expires_at_tick = source.seam_arrival.expires_at_tick,
      .remaining_energy = source.seam_arrival.remaining_energy,
      .destination_axes = {},
      .cue = copy_cue(source.seam_arrival.cue)};
  for (std::size_t index = 0; index < source.seam_arrival.destination.axes.size() &&
                              index < static_cast<std::size_t>(ARENA_D5_PROJECTION_AXIS_COUNT_V1);
       ++index) {
    candidate.seam_arrival.destination_axes[index] =
        source.seam_arrival.destination.axes[index];
  }

  // Single publication preserves the caller buffer on every failure path.
  output = candidate;
  return ARENA_RESULT_OK;
}

}  // namespace latticewake::interop::d5_projection::v1
