#include "projection/mixedseven/v1/mixedseven_projection_v1.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>

namespace projection = latticewake::projection::mixedseven::v1;
namespace resident = latticewake::sim::state::mixed_resident;

namespace {

resident::MixedResidentStateV1 make_state() {
  resident::MixedResidentStateV1 state{};
  state.heads = {.configuration_head = 11U,
                 .content_catalog_head = 12U,
                 .faction_catalog_head = 13U,
                 .doctrine_catalog_head = 14U,
                 .embodiment_catalog_head = 15U,
                 .status_catalog_head = 16U};
  state.universe_id = 17U;
  state.world_id = 18U;
  state.axis_schema_digest = 19U;
  state.state_tick = 40U;
  state.dimension = resident::kMixedResidentDimensionV1;
  state.active_lane_count = resident::kMixedResidentActiveCountV1;
  for (std::size_t lane = 0U; lane < resident::kMixedResidentActiveCountV1;
       ++lane) {
    auto& value = state.lanes[lane];
    value.stable_identity = 100U + lane;
    value.faction_binding_identity = 200U + lane;
    value.content_binding_head = state.heads.content_catalog_head;
    value.faction_binding_head = state.heads.faction_catalog_head;
    value.doctrine_binding_head = state.heads.doctrine_catalog_head;
    value.embodiment_binding_head = state.heads.embodiment_catalog_head;
    value.issuer_sequence = lane;
    value.issuer_sequence_head = 300U + lane;
    value.coordinate.coordinate_head = 400U + lane;
    value.coordinate.reference_frame_id = 500U;
    value.coordinate.axes = {static_cast<std::int64_t>(lane),
                             static_cast<std::int64_t>(lane + 1U), 0, 0};
    value.health_status = {.current_health = lane == 0U ? 80U : 100U,
                           .maximum_health = 100U,
                           .status_mask = 0U,
                           .reserved0 = 0U,
                           .status_head = state.heads.status_catalog_head};
    value.role = static_cast<resident::ResidentRoleV1>(lane);
    value.team = lane == 0U
                     ? resident::ResidentTeamV1::Wayfarer
                     : lane == 1U
                           ? resident::ResidentTeamV1::Allied
                           : lane < 5U ? resident::ResidentTeamV1::Hostile
                                       : resident::ResidentTeamV1::Boss;
    value.lane = static_cast<std::uint8_t>(lane);
  }
  for (std::size_t lane = 5U; lane < 7U; ++lane) {
    state.lanes[lane].boss = {.parent_identity = 900U,
                              .phase_head = 901U,
                              .phase_generation = 1U,
                              .component_ordinal =
                                  static_cast<std::uint8_t>(lane - 5U),
                              .active = 1U,
                              .retired = 0U,
                              .reserved0 = 0U};
  }
  resident::seal_mixed_resident_state_v1(state);
  return state;
}

projection::MixedSevenProjectionConfigPinsV1 make_config(
    const resident::MixedResidentStateV1& state) {
  projection::MixedSevenProjectionConfigPinsV1 config{};
  config.state_context = {.expected_heads = state.heads,
                          .universe_id = state.universe_id,
                          .world_id = state.world_id,
                          .axis_schema_digest = state.axis_schema_digest};
  config.configuration_head = state.heads.configuration_head;
  config.coordinate_plane_head = 700U;
  config.portal_catalog_head = 800U;
  config.portal_topology_head = 801U;
  config.tell_catalog_head = 900U;
  config.reduced_motion_policy_id = 910U;
  config.audio_first_policy_id = 911U;
  for (std::size_t lane = 0U; lane < projection::kMixedSevenRoleCountV1;
       ++lane) {
    config.roles[lane] = {
        .stable_identity = state.lanes[lane].stable_identity,
        .source_head = state.heads.embodiment_catalog_head,
        .visual = {.silhouette_id = 100U + static_cast<std::uint32_t>(lane),
                   .accessibility_pattern_id =
                       200U + static_cast<std::uint32_t>(lane),
                   .audio_id = 300U + static_cast<std::uint32_t>(lane),
                   .text_id = 400U + static_cast<std::uint32_t>(lane),
                   .haptic_id = 500U + static_cast<std::uint32_t>(lane),
                   .reduced_motion_id =
                       600U + static_cast<std::uint32_t>(lane),
                   .audio_first_id =
                       700U + static_cast<std::uint32_t>(lane)}};
  }
  for (std::size_t axis = 0U;
       axis < projection::kMixedSevenCoordinatePlaneCountV1; ++axis) {
    config.coordinate_planes[axis] = {
        .stable_identity = 1000U + axis,
        .source_head = config.coordinate_plane_head,
        .axis_id = 2000U + axis,
        .axis_index = static_cast<std::uint8_t>(axis),
        .reserved = {},
        .visual = {.silhouette_id = 500U + static_cast<std::uint32_t>(axis),
                   .accessibility_pattern_id =
                       600U + static_cast<std::uint32_t>(axis),
                   .audio_id = 700U + static_cast<std::uint32_t>(axis),
                   .text_id = 800U + static_cast<std::uint32_t>(axis),
                   .haptic_id = 900U + static_cast<std::uint32_t>(axis),
                   .reduced_motion_id =
                       1000U + static_cast<std::uint32_t>(axis),
                   .audio_first_id =
                       1100U + static_cast<std::uint32_t>(axis)}};
  }
  config.portals[0] = {
      .stable_identity = 3000U,
      .source_head = config.portal_catalog_head,
      .topology_head = config.portal_topology_head,
      .source_coordinate_head = 400U,
      .destination_coordinate_head = 401U,
      .source_reference_frame_id = 500U,
      .destination_reference_frame_id = 500U,
      .destination_head = 3001U,
      .source_node_id = 3002U,
      .destination_node_id = 3003U,
      .return_node_id = 3002U,
      .return_coordinate_head = 400U,
      .return_reference_frame_id = 500U,
      .expires_at_tick = state.state_tick + 4U,
      .risk_basis_points = 4200U,
      .traversal_cost_units = 50U,
      .return_cost_units = 30U,
      .uncertainty_basis_points = 100U,
      .enabled = 1U,
      .return_policy =
          projection::MixedSevenPortalPinV1::ReturnPolicyV1::ReturnToSource,
      .reserved = {},
      .source_axes = {0, 1, 0, 0},
      .destination_axes = {1, 2, 0, 0},
      .return_axes = {0, 1, 0, 0},
      .visual = {.silhouette_id = 900U,
                 .accessibility_pattern_id = 901U,
                 .audio_id = 902U,
                 .text_id = 903U,
                 .haptic_id = 904U,
                 .reduced_motion_id = 905U,
                 .audio_first_id = 906U}};
  for (std::size_t lane = 0U; lane < projection::kMixedSevenTellCountV1;
       ++lane) {
    config.tells[lane] = {
        .stable_identity = 4000U + lane,
        .source_head = config.tell_catalog_head,
        .target_lane = static_cast<std::uint8_t>(lane),
        .enabled = 1U,
        .severity_basis_points = static_cast<std::uint16_t>(1000U + lane),
        .lead_ticks = static_cast<std::uint32_t>(2U + lane),
        .reserved = {},
        .visual = {.silhouette_id = 1000U + static_cast<std::uint32_t>(lane),
                   .accessibility_pattern_id =
                       1100U + static_cast<std::uint32_t>(lane),
                   .audio_id = 1200U + static_cast<std::uint32_t>(lane),
                   .text_id = 1300U + static_cast<std::uint32_t>(lane),
                   .haptic_id = 1400U + static_cast<std::uint32_t>(lane),
                   .reduced_motion_id =
                       1500U + static_cast<std::uint32_t>(lane),
                   .audio_first_id =
                       1600U + static_cast<std::uint32_t>(lane)}};
  }
  return config;
}

resident::MixedResidentValidationReceiptV1 receipt_for(
    const resident::MixedResidentStateV1& state,
    const projection::MixedSevenProjectionConfigPinsV1& config) {
  return resident::validate_mixed_resident_state_v1(
      state, config.state_context,
      resident::kMixedResidentValidationWorkCeilingV1);
}

projection::MixedSevenPresentationCatalogReceiptV1 catalog_receipt_for(
    const projection::MixedSevenProjectionConfigPinsV1& config) {
  projection::MixedSevenPresentationCatalogReceiptV1 receipt{};
  projection::seal_mixed_seven_presentation_catalog_receipt_v1(config, receipt);
  return receipt;
}

projection::MixedSevenProjectionRequestV1 make_request(
    const resident::MixedResidentStateV1& state,
    const resident::MixedResidentValidationReceiptV1& receipt,
    const projection::MixedSevenPresentationCatalogReceiptV1& catalog_receipt,
    const projection::MixedSevenProjectionConfigPinsV1& config) {
  return {.state = &state,
          .state_receipt = &receipt,
          .catalog_receipt = &catalog_receipt,
          .config = config,
          .work_ceiling = projection::kMixedSevenProjectionMinimumWorkV1,
          .cancellation_requested = 0U,
          .reserved = {}};
}

void publishes_all_semantics_and_is_deterministic() {
  const auto state = make_state();
  const auto config = make_config(state);
  const auto receipt = receipt_for(state, config);
  const auto catalog_receipt = catalog_receipt_for(config);
  assert(receipt.status == resident::MixedResidentStateStatusV1::Ready);
  assert(projection::verify_mixed_seven_presentation_catalog_receipt_v1(
      config, catalog_receipt));
  auto request = make_request(state, receipt, catalog_receipt, config);
  projection::MixedSevenProjectionSnapshotV1 first{};
  assert(projection::build_mixed_seven_projection_v1(request, first) ==
         projection::MixedSevenProjectionStatusV1::Published);
  assert(first.source_generation == state.state_tick + 1U);
  assert(first.simulation_tick == state.state_tick);
  assert(first.canonical_state_digest == state.canonical_digest);
  assert(first.state_receipt_digest == receipt.canonical_digest);
  assert(first.configuration_digest ==
         projection::mixed_seven_projection_config_digest_v1(config));
  assert(first.presentation_receipt_digest == catalog_receipt.receipt_digest);
  assert(first.projection_digest != 0U);
  assert(first.descriptor_count ==
         projection::kMixedSevenDescriptorCapacityV1);

  for (std::size_t lane = 0U; lane < projection::kMixedSevenRoleCountV1;
       ++lane) {
    const auto& descriptor = first.descriptors[lane];
    assert(descriptor.kind == projection::MixedSevenDescriptorKindV1::Resident);
    assert(descriptor.role == static_cast<resident::ResidentRoleV1>(lane));
    assert(descriptor.stable_identity == state.lanes[lane].stable_identity);
    assert(descriptor.coordinate_head ==
           state.lanes[lane].coordinate.coordinate_head);
    assert(descriptor.visual.silhouette_id == 100U + lane);
    assert((descriptor.flags & projection::MixedSevenDescriptorVisibleV1) !=
           0U);
  }
  for (std::size_t axis = 0U;
       axis < projection::kMixedSevenCoordinatePlaneCountV1; ++axis) {
    const auto& descriptor =
        first.descriptors[projection::kMixedSevenRoleCountV1 + axis];
    assert(descriptor.kind ==
           projection::MixedSevenDescriptorKindV1::CoordinatePlane);
    assert(descriptor.axis_index == axis);
    assert(descriptor.stable_identity == 1000U + axis);
  }
  assert(first.descriptors[11].kind ==
         projection::MixedSevenDescriptorKindV1::Portal);
  assert(first.descriptors[11].destination_head == 3001U);
  assert(first.descriptors[11].expires_at_tick == state.state_tick + 4U);
  assert(first.descriptors[11].enabled == 1U);
  assert((first.descriptors[11].destination_axes ==
          std::array<std::int64_t, 4>{1, 2, 0, 0}));
  assert(first.descriptors[11].traversal_cost_units == 50U);
  assert(first.descriptors[11].return_cost_units == 30U);
  assert(first.descriptors[11].uncertainty_basis_points == 100U);
  assert(first.descriptors[11].return_policy ==
         projection::MixedSevenPortalPinV1::ReturnPolicyV1::ReturnToSource);
  assert((first.descriptors[11].flags &
          projection::MixedSevenDescriptorDestinationKnownV1) != 0U);
  assert((first.descriptors[11].flags &
          projection::MixedSevenDescriptorReturnPolicyV1) != 0U);
  assert((first.descriptors[11].flags &
          projection::MixedSevenDescriptorUncertainV1) != 0U);
  assert(first.descriptors[11].severity_basis_points == 4200U);
  for (std::size_t lane = 0U; lane < projection::kMixedSevenTellCountV1;
       ++lane) {
    const auto& descriptor = first.descriptors[12U + lane];
    assert(descriptor.kind == projection::MixedSevenDescriptorKindV1::Tell);
    assert(descriptor.role == static_cast<resident::ResidentRoleV1>(lane));
    assert(descriptor.lead_ticks == 2U + lane);
    assert((descriptor.flags & projection::MixedSevenDescriptorReadableTellV1) !=
           0U);
  }

  projection::MixedSevenProjectionSnapshotV1 second{};
  assert(projection::build_mixed_seven_projection_v1(request, second) ==
         projection::MixedSevenProjectionStatusV1::Published);
  assert(first == second);
}

void accessibility_and_negative_controls_are_atomic() {
  const auto state = make_state();
  auto config = make_config(state);
  const auto receipt = receipt_for(state, config);
  auto catalog_receipt = catalog_receipt_for(config);
  auto request = make_request(state, receipt, catalog_receipt, config);
  projection::MixedSevenProjectionSnapshotV1 output{};
  output.projection_digest = 77U;
  assert(projection::build_mixed_seven_projection_v1(request, output) ==
         projection::MixedSevenProjectionStatusV1::Published);
  const auto published = output;

  auto high_contrast = request;
  high_contrast.config.accessibility_mode =
      projection::MixedSevenAccessibilityModeV1::HighContrast;
  projection::seal_mixed_seven_presentation_catalog_receipt_v1(
      high_contrast.config, catalog_receipt);
  assert(projection::build_mixed_seven_projection_v1(high_contrast, output) ==
         projection::MixedSevenProjectionStatusV1::Published);
  assert(output.projection_digest != published.projection_digest);
  assert(output.descriptors[0].visual == published.descriptors[0].visual);
  assert(output.descriptors[0].visual.haptic_id != 0U);
  assert((output.descriptors[0].flags &
          projection::MixedSevenDescriptorHighContrastV1) != 0U);

  auto reduced_motion = request;
  reduced_motion.config.accessibility_mode =
      projection::MixedSevenAccessibilityModeV1::ReducedMotion;
  projection::seal_mixed_seven_presentation_catalog_receipt_v1(
      reduced_motion.config, catalog_receipt);
  assert(projection::build_mixed_seven_projection_v1(reduced_motion, output) ==
         projection::MixedSevenProjectionStatusV1::Published);
  assert(output.reduced_motion_policy_id == 910U);
  assert((output.descriptors[0].flags &
          projection::MixedSevenDescriptorReducedMotionV1) != 0U);
  assert(output.descriptors[0].visual.reduced_motion_id != 0U);

  auto audio_first = request;
  audio_first.config.accessibility_mode =
      projection::MixedSevenAccessibilityModeV1::AudioFirst;
  projection::seal_mixed_seven_presentation_catalog_receipt_v1(
      audio_first.config, catalog_receipt);
  assert(projection::build_mixed_seven_projection_v1(audio_first, output) ==
         projection::MixedSevenProjectionStatusV1::Published);
  assert(output.audio_first_policy_id == 911U);
  assert((output.descriptors[0].flags &
          projection::MixedSevenDescriptorAudioFirstV1) != 0U);
  assert(output.descriptors[0].visual.audio_first_id != 0U);

  projection::seal_mixed_seven_presentation_catalog_receipt_v1(
      config, catalog_receipt);
  request.catalog_receipt = &catalog_receipt;

  output = published;
  auto cancelled = request;
  cancelled.cancellation_requested = 1U;
  assert(projection::build_mixed_seven_projection_v1(cancelled, output) ==
         projection::MixedSevenProjectionStatusV1::Cancelled);
  assert(output == published);

  auto bad_catalog_receipt = catalog_receipt;
  ++bad_catalog_receipt.receipt_digest;
  auto forged_catalog_receipt = request;
  forged_catalog_receipt.catalog_receipt = &bad_catalog_receipt;
  assert(projection::build_mixed_seven_projection_v1(
             forged_catalog_receipt, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedReceipt);
  assert(output == published);

  auto bad_receipt = receipt;
  ++bad_receipt.canonical_digest;
  auto forged_receipt = request;
  forged_receipt.state_receipt = &bad_receipt;
  assert(projection::build_mixed_seven_projection_v1(forged_receipt, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedReceipt);
  assert(output == published);

  auto forged_portal = request;
  forged_portal.config.portals[0].destination_axes = {2, 3, 0, 0};
  forged_portal.config.portals[0].destination_coordinate_head = 402U;
  assert(projection::build_mixed_seven_projection_v1(forged_portal, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedReceipt);
  assert(output == published);

  auto forged_tell = request;
  forged_tell.config.tells[2].visual.audio_id++;
  assert(projection::build_mixed_seven_projection_v1(forged_tell, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedReceipt);
  assert(output == published);

  auto forged_visual = request;
  forged_visual.config.roles[3].visual.haptic_id++;
  assert(projection::build_mixed_seven_projection_v1(forged_visual, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedReceipt);
  assert(output == published);

  auto bad_state = state;
  ++bad_state.canonical_digest;
  auto forged_state = request;
  forged_state.state = &bad_state;
  assert(projection::build_mixed_seven_projection_v1(forged_state, output) ==
         projection::MixedSevenProjectionStatusV1::StaleOrForgedState);
  assert(output == published);

  auto bad_config = request;
  ++bad_config.config.coordinate_plane_head;
  assert(projection::build_mixed_seven_projection_v1(bad_config, output) ==
         projection::MixedSevenProjectionStatusV1::InvalidConfiguration);
  assert(output == published);

  auto low_budget = request;
  low_budget.work_ceiling = 127U;
  assert(projection::build_mixed_seven_projection_v1(low_budget, output) ==
         projection::MixedSevenProjectionStatusV1::InvalidBudget);
  assert(output == published);

  auto duplicate = request;
  duplicate.config.tells[0].stable_identity =
      duplicate.config.tells[1].stable_identity;
  assert(projection::build_mixed_seven_projection_v1(duplicate, output) ==
         projection::MixedSevenProjectionStatusV1::InvalidConfiguration);
  assert(output == published);

  auto cross_category = request;
  cross_category.config.portals[0].stable_identity =
      cross_category.config.roles[0].stable_identity;
  auto cross_category_receipt = catalog_receipt_for(cross_category.config);
  cross_category.catalog_receipt = &cross_category_receipt;
  assert(projection::build_mixed_seven_projection_v1(cross_category, output) ==
         projection::MixedSevenProjectionStatusV1::InvalidConfiguration);
  assert(output == published);

  auto invalid_topology = request;
  invalid_topology.config.portals[0].topology_head++;
  assert(projection::build_mixed_seven_projection_v1(invalid_topology, output) ==
         projection::MixedSevenProjectionStatusV1::InvalidConfiguration);
  assert(output == published);
}

}  // namespace

int main() {
  publishes_all_semantics_and_is_deterministic();
  accessibility_and_negative_controls_are_atomic();
  std::cout << "MixedSeven projection v1 host contracts passed\n";
  return 0;
}
