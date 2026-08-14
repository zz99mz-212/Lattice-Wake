#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string_view>

#include "interop/d5_projection_v1_internal.hpp"

namespace {

namespace projection = latticewake::projection;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

latticewake::projection::D5CampaignProjectionSnapshotV1 make_source() {
  projection::D5CampaignProjectionSnapshotV1 result{};
  result.structure_size = static_cast<std::uint32_t>(sizeof(result));
  result.source_generation = 71U;
  result.campaign_hash = UINT64_C(0xabc1);
  result.d5_authority_head = UINT64_C(0xabc2);
  result.tick = 70U;
  result.d4_anchor_digest = UINT64_C(0xabc3);
  result.d4_completion_digest = UINT64_C(0xabc4);
  result.policy_digest = UINT64_C(0xabc5);
  result.worldgen_evidence_head = UINT64_C(0xabc6);
  result.disclosed_axis_mask = UINT16_C(0x1f);
  result.dimension_cue = {.text = projection::D5AccessibleTextCueV1::DimensionFive,
                          .shape = projection::D5AccessibleShapeCueV1::FiveAxisLattice,
                          .tone = projection::D5AccessibleToneCueV1::DimensionEntered,
                          .haptic = projection::D5AccessibleHapticCueV1::DimensionEntered};
  for (std::size_t index = 0; index < result.axes.size(); ++index) {
    result.axes[index] = {
        .axis_index = static_cast<std::uint8_t>(index),
        .role = index == 4U ? projection::D5AxisRoleV1::CounterfoldPursuitPhase
                            : projection::D5AxisRoleV1::InheritedSpatial,
        .hidden_in_3d_projection = index == 4U,
        .coordinate = static_cast<std::int64_t>(index) - 2,
        .cue = index == 4U
                   ? projection::D5AccessibleCueIdentityV1{
                         .text = projection::D5AccessibleTextCueV1::CounterfoldPursuitPhase,
                         .shape = projection::D5AccessibleShapeCueV1::CounterfoldRibbon,
                         .tone = projection::D5AccessibleToneCueV1::HiddenAxisStep,
                         .haptic = projection::D5AccessibleHapticCueV1::HiddenAxisStep}
                   : projection::D5AccessibleCueIdentityV1{}};
  }
  for (std::size_t index = 0; index < result.routes.size(); ++index) {
    result.routes[index] = {
        .ready = true,
        .route_id = 101U + index,
        .authority_head = 201U + index,
        .start_node_id = 301U + index,
        .objective_node_id = 401U + index,
        .metrics = {.energy_cost = 501U + index,
                    .transit_ticks = 601U + index,
                    .cooldown_ticks = 701U + index,
                    .maximum_risk_basis_points = static_cast<std::uint32_t>(801U + index),
                    .ordinary_steps = static_cast<std::uint16_t>(2U + index),
                    .added_axis_steps = 1U},
        .required_hidden_axis = 4U,
        .cue = index == 0U
                   ? projection::D5AccessibleCueIdentityV1{
                         .text = projection::D5AccessibleTextCueV1::SelectedRoute,
                         .shape = projection::D5AccessibleShapeCueV1::SelectedRouteMarker,
                         .tone = projection::D5AccessibleToneCueV1::RouteSelected,
                         .haptic = projection::D5AccessibleHapticCueV1::RouteSelected}
                   : projection::D5AccessibleCueIdentityV1{
                         .text = projection::D5AccessibleTextCueV1::RouteTwo,
                         .shape = projection::D5AccessibleShapeCueV1::RouteRibbonTwo,
                         .tone = projection::D5AccessibleToneCueV1::RouteTwoAvailable,
                         .haptic = projection::D5AccessibleHapticCueV1::RouteTwoAvailable}};
  }
  result.transit = {.phase = latticewake::universe::ActorTransitState::Phase::AtNode,
                    .in_transit = false,
                    .selected_route_id = result.routes[0].route_id,
                    .next_route_step = 1U,
                    .node_id = 901U,
                    .energy = 902U,
                    .cue = {.text = projection::D5AccessibleTextCueV1::SelectedRoute,
                            .shape = projection::D5AccessibleShapeCueV1::SelectedRouteMarker,
                            .tone = projection::D5AccessibleToneCueV1::RouteSelected,
                            .haptic = projection::D5AccessibleHapticCueV1::RouteSelected}};
  result.seam_arrival = {
      .ready = true,
      .route_id = result.routes[0].route_id,
      .authority_head = result.routes[0].authority_head,
      .seam_id = 1001U,
      .departure_tick = 1002U,
      .arrival_tick = 1003U,
      .expires_at_tick = 1004U,
      .remaining_energy = 1005U,
      .destination = {.dimension = 5U, .axes = {11, 12, 13, 14, 15}},
      .cue = {.text = projection::D5AccessibleTextCueV1::SeamArrival,
              .shape = projection::D5AccessibleShapeCueV1::SeamGate,
              .tone = projection::D5AccessibleToneCueV1::SeamArrivalReady,
              .haptic = projection::D5AccessibleHapticCueV1::SeamArrivalReady}};
  return result;
}

void export_is_complete_and_atomic() {
  const auto source = make_source();
  arena_d5_projection_v1 output{};
  expect(latticewake::interop::d5_projection::v1::export_projection(source, output) ==
             ARENA_RESULT_OK,
         "a valid bounded source snapshot exports");
  expect(output.struct_size == sizeof(output) &&
             output.abi_version == ARENA_D5_PROJECTION_ABI_VERSION_V1 &&
             output.dimension == ARENA_D5_PROJECTION_DIMENSION_V1 &&
             output.source_generation == source.source_generation &&
             output.campaign_hash == source.campaign_hash &&
             output.d5_authority_head == source.d5_authority_head,
         "the C copy retains source stamps and declares D5");
  expect(output.axes[4].axis_index == 4U &&
             output.axes[4].role == ARENA_D5_AXIS_ROLE_COUNTERFOLD_PURSUIT_PHASE_V1 &&
             output.axes[4].hidden_in_3d_projection == 1U &&
             output.axes[4].coordinate == source.axes[4].coordinate,
         "the x5 counterfold cue and coordinate are copied faithfully");
  expect(output.dimension_cue.text == 1U && output.dimension_cue.shape == 1U &&
             output.routes[0].cue.text == 5U && output.routes[1].cue.text == 4U &&
             output.transit.cue.text == 5U && output.seam_arrival.cue.text == 6U,
         "dimension, route, transit, and seam accessibility identities copy exactly");
  expect(output.routes[0].energy_cost == source.routes[0].metrics.energy_cost &&
             output.routes[1].maximum_risk_basis_points ==
                 source.routes[1].metrics.maximum_risk_basis_points &&
             output.transit.selected_route_id == source.transit.selected_route_id &&
             output.seam_arrival.destination_dimension == 5U &&
             output.seam_arrival.destination_axes[4] == 15,
         "route risk/cost/timing, transit, and five-axis seam arrival are copied");
  expect(output.reserved_must_be_zero == 0U &&
             output.axes[0].reserved_must_be_zero == 0U &&
             output.transit.reserved_must_be_zero == 0U,
         "all exported reserved fields are zero");

  arena_d5_projection_v1 preserved{};
  std::memset(&preserved, 0x7b, sizeof(preserved));
  const auto before = preserved;
  auto malformed = source;
  malformed.structure_size = 0U;
  expect(latticewake::interop::d5_projection::v1::export_projection(malformed, preserved) ==
             ARENA_RESULT_INTERNAL_FAILURE &&
             std::memcmp(&preserved, &before, sizeof(preserved)) == 0,
         "a malformed source rejects without publishing a partial C image");

  const std::array<void (*)(latticewake::projection::D5CampaignProjectionSnapshotV1&), 45U>
      hostile_mutations = {{
          [](auto& value) { value.version = 0U; },
          [](auto& value) { value.structure_size = 0U; },
          [](auto& value) { value.source_generation = value.tick; },
          [](auto& value) { value.campaign_hash = 0U; },
          [](auto& value) { value.d5_authority_head = 0U; },
          [](auto& value) { value.d4_anchor_digest = 0U; },
          [](auto& value) { value.d4_completion_digest = 0U; },
          [](auto& value) { value.policy_digest = 0U; },
          [](auto& value) { value.worldgen_evidence_head = 0U; },
          [](auto& value) { value.disclosed_axis_mask = 0U; },
          [](auto& value) { value.dimension_cue.text = projection::D5AccessibleTextCueV1::None; },
          [](auto& value) { value.dimension_cue.shape = projection::D5AccessibleShapeCueV1::None; },
          [](auto& value) { value.dimension_cue.tone = projection::D5AccessibleToneCueV1::None; },
          [](auto& value) { value.dimension_cue.haptic = projection::D5AccessibleHapticCueV1::None; },
          [](auto& value) { value.axes[0].axis_index = 1U; },
          [](auto& value) { value.axes[0].role = projection::D5AxisRoleV1::CounterfoldPursuitPhase; },
          [](auto& value) { value.axes[4].hidden_in_3d_projection = false; },
          [](auto& value) { value.axes[0].cue.text = projection::D5AccessibleTextCueV1::DimensionFive; },
          [](auto& value) { value.axes[4].cue.shape = projection::D5AccessibleShapeCueV1::None; },
          [](auto& value) { value.routes[0].cue.text = projection::D5AccessibleTextCueV1::RouteOne; },
          [](auto& value) { value.routes[1].cue.tone = projection::D5AccessibleToneCueV1::RouteSelected; },
          [](auto& value) { value.routes[0].ready = false; },
          [](auto& value) { value.routes[0].required_hidden_axis = 3U; },
          [](auto& value) { value.routes[0].route_id = 0U; },
          [](auto& value) { value.routes[0].authority_head = 0U; },
          [](auto& value) { value.routes[0].metrics.energy_cost = 0U; },
          [](auto& value) { value.routes[0].metrics.transit_ticks = 0U; },
          [](auto& value) { value.routes[0].metrics.cooldown_ticks = 0U; },
          [](auto& value) { value.routes[0].metrics.ordinary_steps = 0U; },
          [](auto& value) { value.routes[0].metrics.added_axis_steps = 0U; },
          [](auto& value) { value.transit.cue.text = projection::D5AccessibleTextCueV1::TransitPending; },
          [](auto& value) { value.transit.phase = latticewake::universe::ActorTransitState::Phase::Queued; },
          [](auto& value) { value.transit.in_transit = true; },
          [](auto& value) { value.transit.selected_route_id = 999U; },
          [](auto& value) { value.transit.node_id = 0U; },
          [](auto& value) { value.transit.energy = 0U; },
          [](auto& value) { value.seam_arrival.destination.dimension = 4U; },
          [](auto& value) { value.seam_arrival.destination.axes[5] = 1; },
          [](auto& value) { value.seam_arrival.ready = false; },
          [](auto& value) { value.seam_arrival.route_id = 0U; },
          [](auto& value) { value.seam_arrival.authority_head = 0U; },
          [](auto& value) { value.seam_arrival.seam_id = 0U; },
          [](auto& value) { value.seam_arrival.remaining_energy = 0U; },
          [](auto& value) { value.seam_arrival.arrival_tick = value.seam_arrival.departure_tick - 1U; },
          [](auto& value) { value.seam_arrival.cue.text = projection::D5AccessibleTextCueV1::None; },
      }};
  for (const auto mutate : hostile_mutations) {
    auto hostile = source;
    mutate(hostile);
    preserved = before;
    expect(latticewake::interop::d5_projection::v1::export_projection(hostile, preserved) ==
               ARENA_RESULT_INTERNAL_FAILURE &&
               std::memcmp(&preserved, &before, sizeof(preserved)) == 0,
           "every hostile semantic mutation rejects atomically");
  }
}

}  // namespace

int main() {
  export_is_complete_and_atomic();
  if (failures != 0) {
    std::cerr << failures << " D5 projection ABI test(s) failed\n";
    return 1;
  }
  std::cout << "D5 projection ABI tests passed\n";
  return 0;
}
