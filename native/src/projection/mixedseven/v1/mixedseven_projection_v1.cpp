#include "projection/mixedseven/v1/mixedseven_projection_v1.hpp"

#include <limits>

namespace latticewake::projection::mixedseven::v1 {
namespace {

namespace resident = sim::state::mixed_resident;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint8_t kAxisSentinel = 0xffU;
constexpr std::uint16_t kResidentValidationWork =
    resident::kMixedResidentValidationWorkCeilingV1;
constexpr std::uint16_t kRequiredWork =
    kResidentValidationWork +
    static_cast<std::uint16_t>(kMixedSevenDescriptorCapacityV1);

struct Encoder final {
  std::uint64_t hash = kFnvOffset;

  void byte(const std::uint8_t value) noexcept {
    hash = (hash ^ value) * kFnvPrime;
  }

  void u16(const std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }

  void u32(const std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
      byte(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void u64(const std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      byte(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void i64(const std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }

  void visual(const MixedSevenVisualPinV1& value) noexcept {
    u32(value.silhouette_id);
    u32(value.accessibility_pattern_id);
    u32(value.audio_id);
    u32(value.text_id);
    u32(value.haptic_id);
    u32(value.reduced_motion_id);
    u32(value.audio_first_id);
  }

  void context(const resident::MixedResidentImportContextV1& value) noexcept {
    u64(value.expected_heads.configuration_head);
    u64(value.expected_heads.content_catalog_head);
    u64(value.expected_heads.faction_catalog_head);
    u64(value.expected_heads.doctrine_catalog_head);
    u64(value.expected_heads.embodiment_catalog_head);
    u64(value.expected_heads.status_catalog_head);
    u64(value.universe_id);
    u64(value.world_id);
    u64(value.axis_schema_digest);
  }

  void role_pin(const MixedSevenRoleVisualPinV1& value) noexcept {
    u64(value.stable_identity);
    u64(value.source_head);
    visual(value.visual);
  }

  void plane_pin(const MixedSevenCoordinatePlanePinV1& value) noexcept {
    u64(value.stable_identity);
    u64(value.source_head);
    u64(value.axis_id);
    byte(value.axis_index);
    for (const auto reserved : value.reserved) byte(reserved);
    visual(value.visual);
  }

  void portal_pin(const MixedSevenPortalPinV1& value) noexcept {
    u64(value.stable_identity);
    u64(value.source_head);
    u64(value.topology_head);
    u64(value.source_coordinate_head);
    u64(value.destination_coordinate_head);
    u64(value.source_reference_frame_id);
    u64(value.destination_reference_frame_id);
    u64(value.destination_head);
    u64(value.source_node_id);
    u64(value.destination_node_id);
    u64(value.return_node_id);
    u64(value.return_coordinate_head);
    u64(value.return_reference_frame_id);
    u64(value.expires_at_tick);
    u32(value.risk_basis_points);
    u32(value.traversal_cost_units);
    u32(value.return_cost_units);
    u16(value.uncertainty_basis_points);
    byte(value.enabled);
    byte(static_cast<std::uint8_t>(value.return_policy));
    for (const auto reserved : value.reserved) byte(reserved);
    for (const auto axis : value.source_axes) i64(axis);
    for (const auto axis : value.destination_axes) i64(axis);
    for (const auto axis : value.return_axes) i64(axis);
    visual(value.visual);
  }

  void tell_pin(const MixedSevenTellPinV1& value) noexcept {
    u64(value.stable_identity);
    u64(value.source_head);
    byte(value.target_lane);
    byte(value.enabled);
    u16(value.severity_basis_points);
    u32(value.lead_ticks);
    for (const auto reserved : value.reserved) byte(reserved);
    visual(value.visual);
  }

  void descriptor(const MixedSevenSceneDescriptorV1& value) noexcept {
    u64(value.stable_identity);
    u64(value.source_head);
    u64(value.coordinate_head);
    u64(value.reference_frame_id);
    byte(static_cast<std::uint8_t>(value.kind));
    byte(static_cast<std::uint8_t>(value.role));
    byte(static_cast<std::uint8_t>(value.team));
    byte(value.ordinal);
    byte(value.axis_index);
    u16(value.flags);
    for (const auto axis : value.axes) i64(axis);
    for (const auto axis : value.destination_axes) i64(axis);
    for (const auto axis : value.return_axes) i64(axis);
    u32(value.current_health);
    u32(value.maximum_health);
    u32(value.status_mask);
    u32(value.severity_basis_points);
    u32(value.lead_ticks);
    u32(value.traversal_cost_units);
    u32(value.return_cost_units);
    u16(value.uncertainty_basis_points);
    byte(static_cast<std::uint8_t>(value.return_policy));
    byte(value.reserved0);
    u64(value.destination_head);
    u64(value.topology_head);
    u64(value.source_coordinate_head);
    u64(value.destination_coordinate_head);
    u64(value.source_reference_frame_id);
    u64(value.destination_reference_frame_id);
    u64(value.expires_at_tick);
    u64(value.return_node_id);
    u64(value.return_coordinate_head);
    u64(value.return_reference_frame_id);
    u64(value.source_node_id);
    u64(value.destination_node_id);
    u64(value.source_identity);
    byte(value.enabled);
    for (const auto reserved : value.reserved1) byte(reserved);
    visual(value.visual);
  }
};

template <typename Value, std::size_t Count>
[[nodiscard]] bool all_zero(const std::array<Value, Count>& values) noexcept {
  for (const auto value : values) {
    if (value != Value{}) return false;
  }
  return true;
}

[[nodiscard]] bool visual_valid(const MixedSevenVisualPinV1& value) noexcept {
  return value.silhouette_id != 0U && value.accessibility_pattern_id != 0U &&
         value.audio_id != 0U && value.text_id != 0U &&
         value.haptic_id != 0U && value.reduced_motion_id != 0U &&
         value.audio_first_id != 0U;
}

[[nodiscard]] bool valid_mode(
    const MixedSevenAccessibilityModeV1 value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(MixedSevenAccessibilityModeV1::AudioFirst);
}

[[nodiscard]] bool equal_heads(
    const resident::MixedResidentCatalogHeadsV1& left,
    const resident::MixedResidentCatalogHeadsV1& right) noexcept {
  return left.configuration_head == right.configuration_head &&
         left.content_catalog_head == right.content_catalog_head &&
         left.faction_catalog_head == right.faction_catalog_head &&
         left.doctrine_catalog_head == right.doctrine_catalog_head &&
         left.embodiment_catalog_head == right.embodiment_catalog_head &&
         left.status_catalog_head == right.status_catalog_head;
}

[[nodiscard]] bool equal_receipt(
    const resident::MixedResidentValidationReceiptV1& left,
    const resident::MixedResidentValidationReceiptV1& right) noexcept {
  return left.contract_version == right.contract_version &&
         left.canonical_size == right.canonical_size &&
         left.canonical_digest == right.canonical_digest &&
         left.status == right.status && left.reserved == right.reserved &&
         left.state_digest == right.state_digest &&
         left.context_digest == right.context_digest &&
         left.work_units == right.work_units &&
         left.reserved1 == right.reserved1;
}

[[nodiscard]] bool known_descriptor_identity(
    const std::array<MixedSevenSceneDescriptorV1,
                     kMixedSevenDescriptorCapacityV1>& descriptors,
    const std::size_t count, const std::uint64_t candidate) noexcept {
  if (candidate == 0U) return true;
  for (std::size_t index = 0U; index < count; ++index) {
    if (descriptors[index].stable_identity == candidate) return false;
  }
  return true;
}

[[nodiscard]] std::uint16_t mode_flags(
    const MixedSevenAccessibilityModeV1 mode) noexcept {
  switch (mode) {
    case MixedSevenAccessibilityModeV1::Standard:
      return 0U;
    case MixedSevenAccessibilityModeV1::HighContrast:
      return MixedSevenDescriptorHighContrastV1;
    case MixedSevenAccessibilityModeV1::ReducedMotion:
      return MixedSevenDescriptorReducedMotionV1;
    case MixedSevenAccessibilityModeV1::AudioFirst:
      return MixedSevenDescriptorAudioFirstV1;
  }
  return 0U;
}

[[nodiscard]] bool retired(const resident::MixedResidentLaneV1& lane) noexcept {
  return (lane.health_status.status_mask & resident::kStatusRetiredBitV1) != 0U;
}

[[nodiscard]] bool active(const resident::MixedResidentLaneV1& lane) noexcept {
  return !retired(lane) && lane.health_status.current_health != 0U;
}

[[nodiscard]] bool axes_equal(
    const std::array<std::int64_t, kMixedSevenProjectionDimensionV1>& left,
    const std::array<std::int64_t, kMixedSevenProjectionDimensionV1>& right) noexcept {
  return left == right;
}

[[nodiscard]] bool known_coordinate(
    const resident::MixedResidentStateV1& state,
    const std::array<std::int64_t, kMixedSevenProjectionDimensionV1>& axes,
    const std::uint64_t coordinate_head,
    const std::uint64_t reference_frame_id) noexcept {
  for (std::size_t lane = 0U; lane < kMixedSevenRoleCountV1; ++lane) {
    const auto& coordinate = state.lanes[lane].coordinate;
    if (coordinate.coordinate_head == coordinate_head &&
        coordinate.reference_frame_id == reference_frame_id &&
        axes_equal(coordinate.axes, axes)) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] bool valid_return_policy(
    const MixedSevenPortalPinV1::ReturnPolicyV1 value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(
             MixedSevenPortalPinV1::ReturnPolicyV1::Bidirectional);
}

[[nodiscard]] std::uint16_t resident_flags(
    const resident::MixedResidentLaneV1& lane,
    const MixedSevenAccessibilityModeV1 mode) noexcept {
  std::uint16_t result = MixedSevenDescriptorVisibleV1 | mode_flags(mode);
  if (active(lane)) result |= MixedSevenDescriptorActiveV1;
  if (retired(lane)) result |= MixedSevenDescriptorRetiredV1;
  if (lane.role == resident::ResidentRoleV1::BossComponentA ||
      lane.role == resident::ResidentRoleV1::BossComponentB) {
    result |= MixedSevenDescriptorBossV1;
  }
  return result;
}

[[nodiscard]] bool pins_valid(
    const MixedSevenProjectionConfigPinsV1& config,
    const resident::MixedResidentStateV1& state) noexcept {
  if (config.contract_version != kMixedSevenProjectionContractVersionV1 ||
      config.structure_size != sizeof(MixedSevenProjectionConfigPinsV1) ||
      !all_zero(config.reserved) || !valid_mode(config.accessibility_mode) ||
      config.coordinate_plane_count != kMixedSevenCoordinatePlaneCountV1 ||
      config.portal_count != kMixedSevenPortalCountV1 ||
      config.tell_count != kMixedSevenTellCountV1 ||
      config.configuration_head == 0U || config.coordinate_plane_head == 0U ||
      config.portal_catalog_head == 0U || config.portal_topology_head == 0U ||
      config.tell_catalog_head == 0U || config.reduced_motion_policy_id == 0U ||
      config.audio_first_policy_id == 0U ||
      config.configuration_head != state.heads.configuration_head ||
      !equal_heads(config.state_context.expected_heads, state.heads) ||
      config.state_context.universe_id != state.universe_id ||
      config.state_context.world_id != state.world_id ||
      config.state_context.axis_schema_digest != state.axis_schema_digest) {
    return false;
  }

  for (std::size_t lane = 0U; lane < kMixedSevenRoleCountV1; ++lane) {
    const auto& pin = config.roles[lane];
    if (pin.stable_identity == 0U || pin.stable_identity != state.lanes[lane].stable_identity ||
        pin.source_head != state.heads.embodiment_catalog_head ||
        !visual_valid(pin.visual)) {
      return false;
    }
  }

  for (std::size_t axis = 0U; axis < kMixedSevenCoordinatePlaneCountV1; ++axis) {
    const auto& pin = config.coordinate_planes[axis];
    if (pin.stable_identity == 0U || pin.source_head != config.coordinate_plane_head ||
        pin.axis_id == 0U || pin.axis_index != axis || !all_zero(pin.reserved) ||
        !visual_valid(pin.visual)) {
      return false;
    }
    for (std::size_t previous = 0U; previous < axis; ++previous) {
      if (config.coordinate_planes[previous].stable_identity == pin.stable_identity ||
          config.coordinate_planes[previous].axis_id == pin.axis_id) {
        return false;
      }
    }
  }

  const auto& portal = config.portals[0];
  if (portal.stable_identity == 0U || portal.source_head != config.portal_catalog_head ||
      portal.topology_head != config.portal_topology_head ||
      portal.source_coordinate_head == 0U ||
      portal.destination_coordinate_head == 0U ||
      portal.source_reference_frame_id == 0U ||
      portal.destination_reference_frame_id == 0U ||
      portal.destination_head == 0U || portal.source_node_id == 0U ||
      portal.destination_node_id == 0U ||
      portal.source_node_id == portal.destination_node_id ||
      portal.risk_basis_points > kMixedSevenMaximumUncertaintyBasisPointsV1 ||
      portal.traversal_cost_units == 0U ||
      portal.traversal_cost_units > kMixedSevenMaximumPortalCostUnitsV1 ||
      portal.return_cost_units > kMixedSevenMaximumPortalCostUnitsV1 ||
      portal.uncertainty_basis_points > kMixedSevenMaximumUncertaintyBasisPointsV1 ||
      (portal.enabled != 0U && portal.enabled != 1U) ||
      !valid_return_policy(portal.return_policy) || !all_zero(portal.reserved) ||
      !visual_valid(portal.visual) ||
      axes_equal(portal.source_axes, portal.destination_axes) ||
      !known_coordinate(state, portal.source_axes, portal.source_coordinate_head,
                        portal.source_reference_frame_id) ||
      !known_coordinate(state, portal.destination_axes,
                        portal.destination_coordinate_head,
                        portal.destination_reference_frame_id)) {
    return false;
  }
  if (portal.enabled != 0U &&
      (portal.expires_at_tick == 0U ||
       portal.return_policy == MixedSevenPortalPinV1::ReturnPolicyV1::None)) {
    return false;
  }
  switch (portal.return_policy) {
    case MixedSevenPortalPinV1::ReturnPolicyV1::None:
    case MixedSevenPortalPinV1::ReturnPolicyV1::OneWay:
      if (portal.return_node_id != 0U || portal.return_coordinate_head != 0U ||
          portal.return_reference_frame_id != 0U || portal.return_cost_units != 0U ||
          !all_zero(portal.return_axes)) {
        return false;
      }
      break;
    case MixedSevenPortalPinV1::ReturnPolicyV1::ReturnToSource:
    case MixedSevenPortalPinV1::ReturnPolicyV1::Bidirectional:
      if (portal.return_node_id != portal.source_node_id ||
          portal.return_coordinate_head != portal.source_coordinate_head ||
          portal.return_reference_frame_id != portal.source_reference_frame_id ||
          portal.return_cost_units == 0U ||
          !axes_equal(portal.return_axes, portal.source_axes)) {
        return false;
      }
      break;
    case MixedSevenPortalPinV1::ReturnPolicyV1::ReturnToAnchor:
      if (portal.return_node_id == 0U || portal.return_coordinate_head == 0U ||
          portal.return_reference_frame_id == 0U || portal.return_cost_units == 0U ||
          !known_coordinate(state, portal.return_axes,
                            portal.return_coordinate_head,
                            portal.return_reference_frame_id)) {
        return false;
      }
      break;
  }

  std::array<std::uint64_t, kMixedSevenDescriptorCapacityV1> identities{};
  std::size_t identity_count = 0U;
  for (const auto& pin : config.roles) identities[identity_count++] = pin.stable_identity;
  for (const auto& pin : config.coordinate_planes) identities[identity_count++] = pin.stable_identity;
  identities[identity_count++] = portal.stable_identity;
  for (const auto& pin : config.tells) identities[identity_count++] = pin.stable_identity;
  for (std::size_t left = 0U; left < identity_count; ++left) {
    for (std::size_t right = left + 1U; right < identity_count; ++right) {
      if (identities[left] == identities[right]) return false;
    }
  }

  for (std::size_t tell = 0U; tell < kMixedSevenTellCountV1; ++tell) {
    const auto& pin = config.tells[tell];
    if (pin.stable_identity == 0U || pin.source_head != config.tell_catalog_head ||
        pin.target_lane != tell || (pin.enabled != 0U && pin.enabled != 1U) ||
        pin.severity_basis_points > 10000U || !all_zero(pin.reserved) ||
        !visual_valid(pin.visual)) {
      return false;
    }
    for (std::size_t previous = 0U; previous < tell; ++previous) {
      if (config.tells[previous].stable_identity == pin.stable_identity) return false;
    }
  }
  return true;
}

void encode_catalog_receipt_body(
    Encoder& encoder,
    const MixedSevenPresentationCatalogReceiptV1& receipt) noexcept {
  encoder.u32(receipt.contract_version);
  encoder.u32(receipt.canonical_size);
  encoder.u64(receipt.canonical_digest);
  encoder.u64(receipt.configuration_head);
  encoder.u64(receipt.coordinate_plane_head);
  encoder.u64(receipt.portal_catalog_head);
  encoder.u64(receipt.portal_topology_head);
  encoder.u64(receipt.tell_catalog_head);
  encoder.u32(receipt.reduced_motion_policy_id);
  encoder.u32(receipt.audio_first_policy_id);
  encoder.byte(receipt.role_count);
  encoder.byte(receipt.coordinate_plane_count);
  encoder.byte(receipt.portal_count);
  encoder.byte(receipt.tell_count);
  encoder.u16(receipt.work_units);
  for (const auto reserved : receipt.reserved) encoder.byte(reserved);
}

[[nodiscard]] std::uint64_t catalog_receipt_digest(
    const MixedSevenPresentationCatalogReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encode_catalog_receipt_body(encoder, receipt);
  return encoder.hash;
}

[[nodiscard]] bool append_unique(
    std::array<MixedSevenSceneDescriptorV1, kMixedSevenDescriptorCapacityV1>&
        descriptors,
    std::size_t& count, MixedSevenSceneDescriptorV1 candidate) noexcept {
  if (count >= descriptors.size() || candidate.stable_identity == 0U ||
      !known_descriptor_identity(descriptors, count, candidate.stable_identity)) {
    return false;
  }
  descriptors[count++] = candidate;
  return true;
}

}  // namespace

std::uint64_t mixed_seven_projection_config_digest_v1(
    const MixedSevenProjectionConfigPinsV1& config) noexcept {
  Encoder encoder{};
  encoder.u32(config.contract_version);
  encoder.u32(config.structure_size);
  encoder.context(config.state_context);
  encoder.u64(config.configuration_head);
  encoder.u64(config.coordinate_plane_head);
  encoder.u64(config.portal_catalog_head);
  encoder.u64(config.portal_topology_head);
  encoder.u64(config.tell_catalog_head);
  encoder.u32(config.reduced_motion_policy_id);
  encoder.u32(config.audio_first_policy_id);
  encoder.byte(static_cast<std::uint8_t>(config.accessibility_mode));
  encoder.byte(config.coordinate_plane_count);
  encoder.byte(config.portal_count);
  encoder.byte(config.tell_count);
  for (const auto& value : config.roles) encoder.role_pin(value);
  for (const auto& value : config.coordinate_planes) encoder.plane_pin(value);
  for (const auto& value : config.portals) encoder.portal_pin(value);
  for (const auto& value : config.tells) encoder.tell_pin(value);
  for (const auto value : config.reserved) encoder.byte(value);
  return encoder.hash;
}

void seal_mixed_seven_presentation_catalog_receipt_v1(
    const MixedSevenProjectionConfigPinsV1& config,
    MixedSevenPresentationCatalogReceiptV1& receipt) noexcept {
  MixedSevenPresentationCatalogReceiptV1 candidate{};
  candidate.contract_version = kMixedSevenProjectionContractVersionV1;
  candidate.canonical_size = sizeof(MixedSevenProjectionConfigPinsV1);
  candidate.canonical_digest =
      mixed_seven_projection_config_digest_v1(config);
  candidate.configuration_head = config.configuration_head;
  candidate.coordinate_plane_head = config.coordinate_plane_head;
  candidate.portal_catalog_head = config.portal_catalog_head;
  candidate.portal_topology_head = config.portal_topology_head;
  candidate.tell_catalog_head = config.tell_catalog_head;
  candidate.reduced_motion_policy_id = config.reduced_motion_policy_id;
  candidate.audio_first_policy_id = config.audio_first_policy_id;
  candidate.role_count = static_cast<std::uint8_t>(config.roles.size());
  candidate.coordinate_plane_count =
      static_cast<std::uint8_t>(config.coordinate_planes.size());
  candidate.portal_count = static_cast<std::uint8_t>(config.portals.size());
  candidate.tell_count = static_cast<std::uint8_t>(config.tells.size());
  candidate.work_units = kMixedSevenPresentationCatalogReceiptWorkV1;
  candidate.receipt_digest = catalog_receipt_digest(candidate);
  receipt = candidate;
}

bool verify_mixed_seven_presentation_catalog_receipt_v1(
    const MixedSevenProjectionConfigPinsV1& config,
    const MixedSevenPresentationCatalogReceiptV1& receipt) noexcept {
  MixedSevenPresentationCatalogReceiptV1 expected{};
  seal_mixed_seven_presentation_catalog_receipt_v1(config, expected);
  return receipt == expected;
}

std::uint64_t mixed_seven_projection_digest_v1(
    const MixedSevenProjectionSnapshotV1& snapshot) noexcept {
  Encoder encoder{};
  encoder.u32(snapshot.contract_version);
  encoder.u32(snapshot.structure_size);
  encoder.u64(snapshot.source_generation);
  encoder.u64(snapshot.simulation_tick);
  encoder.u64(snapshot.canonical_state_digest);
  encoder.u64(snapshot.state_receipt_digest);
  encoder.u64(snapshot.configuration_digest);
  encoder.u64(snapshot.presentation_receipt_digest);
  encoder.u64(snapshot.universe_id);
  encoder.u64(snapshot.world_id);
  encoder.u64(snapshot.axis_schema_digest);
  encoder.byte(snapshot.dimension);
  encoder.byte(snapshot.descriptor_count);
  encoder.byte(static_cast<std::uint8_t>(snapshot.accessibility_mode));
  encoder.u32(snapshot.reduced_motion_policy_id);
  encoder.u32(snapshot.audio_first_policy_id);
  for (const auto value : snapshot.reserved) encoder.byte(value);
  for (const auto& descriptor : snapshot.descriptors) encoder.descriptor(descriptor);
  return encoder.hash;
}

MixedSevenProjectionStatusV1 build_mixed_seven_projection_v1(
    const MixedSevenProjectionRequestV1& request,
    MixedSevenProjectionSnapshotV1& output) noexcept {
  if (request.cancellation_requested == 1U) {
    return MixedSevenProjectionStatusV1::Cancelled;
  }
  if (request.cancellation_requested != 0U || !all_zero(request.reserved) ||
      request.state == nullptr || request.state_receipt == nullptr ||
      request.catalog_receipt == nullptr) {
    return MixedSevenProjectionStatusV1::InvalidRequest;
  }
  if (request.work_ceiling < kMixedSevenProjectionMinimumWorkV1 ||
      request.work_ceiling > kMixedSevenProjectionMaximumWorkV1 ||
      request.work_ceiling < kRequiredWork) {
    return MixedSevenProjectionStatusV1::InvalidBudget;
  }

  const auto& state = *request.state;
  if (state.contract_version != resident::kMixedResidentStateContractVersionV1) {
    return MixedSevenProjectionStatusV1::UnsupportedContractVersion;
  }
  if (!pins_valid(request.config, state)) {
    return MixedSevenProjectionStatusV1::InvalidConfiguration;
  }
  if (!verify_mixed_seven_presentation_catalog_receipt_v1(
          request.config, *request.catalog_receipt)) {
    return MixedSevenProjectionStatusV1::StaleOrForgedReceipt;
  }

  const auto expected_receipt = resident::validate_mixed_resident_state_v1(
      state, request.config.state_context, kResidentValidationWork);
  if (expected_receipt.status != resident::MixedResidentStateStatusV1::Ready) {
    return MixedSevenProjectionStatusV1::StaleOrForgedState;
  }
  if (!equal_receipt(expected_receipt, *request.state_receipt)) {
    return MixedSevenProjectionStatusV1::StaleOrForgedReceipt;
  }
  if (state.state_tick == std::numeric_limits<std::uint64_t>::max()) {
    return MixedSevenProjectionStatusV1::ArithmeticOverflow;
  }

  MixedSevenProjectionSnapshotV1 candidate{};
  candidate.source_generation = state.state_tick + 1U;
  candidate.simulation_tick = state.state_tick;
  candidate.canonical_state_digest = state.canonical_digest;
  candidate.state_receipt_digest = request.state_receipt->canonical_digest;
  candidate.configuration_digest =
      mixed_seven_projection_config_digest_v1(request.config);
  candidate.presentation_receipt_digest =
      request.catalog_receipt->receipt_digest;
  candidate.universe_id = state.universe_id;
  candidate.world_id = state.world_id;
  candidate.axis_schema_digest = state.axis_schema_digest;
  candidate.dimension = state.dimension;
  candidate.descriptor_count =
      static_cast<std::uint8_t>(kMixedSevenDescriptorCapacityV1);
  candidate.accessibility_mode = request.config.accessibility_mode;
  candidate.reduced_motion_policy_id = request.config.reduced_motion_policy_id;
  candidate.audio_first_policy_id = request.config.audio_first_policy_id;

  std::size_t count = 0U;
  for (std::size_t lane = 0U; lane < kMixedSevenRoleCountV1; ++lane) {
    const auto& source = state.lanes[lane];
    const auto& pin = request.config.roles[lane];
    MixedSevenSceneDescriptorV1 descriptor{};
    descriptor.stable_identity = source.stable_identity;
    descriptor.source_head = pin.source_head;
    descriptor.coordinate_head = source.coordinate.coordinate_head;
    descriptor.reference_frame_id = source.coordinate.reference_frame_id;
    descriptor.kind = MixedSevenDescriptorKindV1::Resident;
    descriptor.role = source.role;
    descriptor.team = source.team;
    descriptor.ordinal = static_cast<std::uint8_t>(lane);
    descriptor.axis_index = kAxisSentinel;
    descriptor.flags = resident_flags(source, request.config.accessibility_mode);
    descriptor.axes = source.coordinate.axes;
    descriptor.current_health = source.health_status.current_health;
    descriptor.maximum_health = source.health_status.maximum_health;
    descriptor.status_mask = source.health_status.status_mask;
    descriptor.source_identity = source.stable_identity;
    descriptor.visual = pin.visual;
    if (!append_unique(candidate.descriptors, count, descriptor)) {
      return MixedSevenProjectionStatusV1::DuplicateIdentity;
    }
  }

  const auto& anchor = state.lanes[0];
  for (std::size_t axis = 0U; axis < kMixedSevenCoordinatePlaneCountV1; ++axis) {
    const auto& pin = request.config.coordinate_planes[axis];
    MixedSevenSceneDescriptorV1 descriptor{};
    descriptor.stable_identity = pin.stable_identity;
    descriptor.source_head = pin.source_head;
    descriptor.coordinate_head = anchor.coordinate.coordinate_head;
    descriptor.reference_frame_id = anchor.coordinate.reference_frame_id;
    descriptor.kind = MixedSevenDescriptorKindV1::CoordinatePlane;
    descriptor.ordinal = static_cast<std::uint8_t>(axis);
    descriptor.axis_index = pin.axis_index;
    descriptor.flags = MixedSevenDescriptorActiveV1 |
                       MixedSevenDescriptorVisibleV1 |
                       mode_flags(request.config.accessibility_mode);
    descriptor.axes = anchor.coordinate.axes;
    descriptor.source_identity = anchor.stable_identity;
    descriptor.visual = pin.visual;
    if (!append_unique(candidate.descriptors, count, descriptor)) {
      return MixedSevenProjectionStatusV1::DuplicateIdentity;
    }
  }

  const auto& portal = request.config.portals[0];
  MixedSevenSceneDescriptorV1 portal_descriptor{};
  portal_descriptor.stable_identity = portal.stable_identity;
  portal_descriptor.source_head = portal.source_head;
  portal_descriptor.coordinate_head = anchor.coordinate.coordinate_head;
  portal_descriptor.reference_frame_id = anchor.coordinate.reference_frame_id;
  portal_descriptor.kind = MixedSevenDescriptorKindV1::Portal;
  portal_descriptor.ordinal = 0U;
  portal_descriptor.axis_index = kAxisSentinel;
  portal_descriptor.flags = MixedSevenDescriptorVisibleV1 |
                            MixedSevenDescriptorPreviewV1 |
                            MixedSevenDescriptorDestinationKnownV1 |
                            mode_flags(request.config.accessibility_mode);
  const bool portal_active = portal.enabled != 0U &&
                             portal.expires_at_tick >= state.state_tick;
  if (portal_active) portal_descriptor.flags |= MixedSevenDescriptorActiveV1;
  if (portal.return_policy != MixedSevenPortalPinV1::ReturnPolicyV1::None) {
    portal_descriptor.flags |= MixedSevenDescriptorReturnPolicyV1;
  }
  if (portal.uncertainty_basis_points != 0U) {
    portal_descriptor.flags |= MixedSevenDescriptorUncertainV1;
  }
  portal_descriptor.axes = portal.source_axes;
  portal_descriptor.destination_axes = portal.destination_axes;
  portal_descriptor.return_axes = portal.return_axes;
  portal_descriptor.traversal_cost_units = portal.traversal_cost_units;
  portal_descriptor.return_cost_units = portal.return_cost_units;
  portal_descriptor.uncertainty_basis_points = portal.uncertainty_basis_points;
  portal_descriptor.return_policy = portal.return_policy;
  portal_descriptor.destination_head = portal.destination_head;
  portal_descriptor.topology_head = portal.topology_head;
  portal_descriptor.source_coordinate_head = portal.source_coordinate_head;
  portal_descriptor.destination_coordinate_head =
      portal.destination_coordinate_head;
  portal_descriptor.source_reference_frame_id =
      portal.source_reference_frame_id;
  portal_descriptor.destination_reference_frame_id =
      portal.destination_reference_frame_id;
  portal_descriptor.expires_at_tick = portal.expires_at_tick;
  portal_descriptor.return_node_id = portal.return_node_id;
  portal_descriptor.return_coordinate_head = portal.return_coordinate_head;
  portal_descriptor.return_reference_frame_id =
      portal.return_reference_frame_id;
  portal_descriptor.source_node_id = portal.source_node_id;
  portal_descriptor.destination_node_id = portal.destination_node_id;
  portal_descriptor.severity_basis_points = portal.risk_basis_points;
  portal_descriptor.source_identity = portal.source_node_id;
  portal_descriptor.enabled = portal.enabled;
  portal_descriptor.visual = portal.visual;
  if (!append_unique(candidate.descriptors, count, portal_descriptor)) {
    return MixedSevenProjectionStatusV1::DuplicateIdentity;
  }

  for (std::size_t lane = 0U; lane < kMixedSevenTellCountV1; ++lane) {
    const auto& source = state.lanes[lane];
    const auto& pin = request.config.tells[lane];
    MixedSevenSceneDescriptorV1 descriptor{};
    descriptor.stable_identity = pin.stable_identity;
    descriptor.source_head = pin.source_head;
    descriptor.coordinate_head = source.coordinate.coordinate_head;
    descriptor.reference_frame_id = source.coordinate.reference_frame_id;
    descriptor.kind = MixedSevenDescriptorKindV1::Tell;
    descriptor.role = source.role;
    descriptor.team = source.team;
    descriptor.ordinal = static_cast<std::uint8_t>(lane);
    descriptor.axis_index = kAxisSentinel;
    descriptor.flags = MixedSevenDescriptorVisibleV1 |
                       MixedSevenDescriptorReadableTellV1 |
                       mode_flags(request.config.accessibility_mode);
    if (active(source) && pin.enabled != 0U) {
      descriptor.flags |= MixedSevenDescriptorActiveV1;
    }
    if (retired(source)) descriptor.flags |= MixedSevenDescriptorRetiredV1;
    descriptor.axes = source.coordinate.axes;
    descriptor.severity_basis_points = pin.severity_basis_points;
    descriptor.lead_ticks = pin.lead_ticks;
    descriptor.source_identity = source.stable_identity;
    descriptor.visual = pin.visual;
    if (!append_unique(candidate.descriptors, count, descriptor)) {
      return MixedSevenProjectionStatusV1::DuplicateIdentity;
    }
  }

  if (count != kMixedSevenDescriptorCapacityV1) {
    return MixedSevenProjectionStatusV1::CapacityExceeded;
  }
  candidate.projection_digest = mixed_seven_projection_digest_v1(candidate);
  if (candidate.projection_digest == 0U) {
    return MixedSevenProjectionStatusV1::StaleOrForgedState;
  }
  output = candidate;
  return MixedSevenProjectionStatusV1::Published;
}

}  // namespace latticewake::projection::mixedseven::v1
