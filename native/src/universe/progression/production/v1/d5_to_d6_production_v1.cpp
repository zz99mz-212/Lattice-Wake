#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace latticewake::universe::progression::production::v1 {
namespace {

using high_dimensions::EscalationMechanic;
using high_dimensions::HighDimensionAdmission;
using high_dimensions::HighDimensionNode;
using high_dimensions::HighDimensionPolicy;
using high_dimensions::HighDimensionRouteMetrics;
using high_dimensions::HighDimensionTransition;
using high_dimensions::HighTransitionKind;
using high_dimensions::ProjectionCounterplay;
using worldgen::high_dimensions::v1::HighDimensionWorldManifestV1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kBridgeDomain = UINT64_C(0x4435423642525631);
constexpr std::uint64_t kPolicyDomain = UINT64_C(0x4436505052565631);

class ByteWriter final {
public:
  explicit ByteWriter(D6ProductionCanonicalBytesV1 &output) noexcept
      : output_(output) {}

  void u8(const std::uint8_t value) noexcept {
    if (output_.size >= output_.bytes.size()) {
      valid_ = false;
      return;
    }
    output_.bytes[output_.size++] = static_cast<std::byte>(value);
  }

  void i8(const std::int8_t value) noexcept {
    u8(static_cast<std::uint8_t>(value));
  }

  void u16(const std::uint16_t value) noexcept {
    for (unsigned shift = 0U; shift < 16U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u32(const std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u64(const std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void i64(const std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }

  void bytes(const std::byte *data, const std::size_t size) noexcept {
    for (std::size_t index = 0U; index < size; ++index)
      u8(static_cast<std::uint8_t>(data[index]));
  }

  [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
  D6ProductionCanonicalBytesV1 &output_;
  bool valid_ = true;
};

void axis_schema(ByteWriter &writer, const AxisSchema &schema) noexcept {
  writer.u8(schema.dimension);
  writer.u64(schema.universe_id);
  writer.u64(schema.world_id);
  writer.u64(schema.topology_epoch);
  writer.u64(schema.spatial_unit_id);
  writer.u64(schema.reference_frame_id);
  for (const auto id : schema.axis_ids)
    writer.u64(id);
  for (const auto bounds : schema.bounds) {
    writer.i64(bounds.minimum);
    writer.i64(bounds.maximum);
  }
  writer.u64(schema.schema_digest);
}

void heads(ByteWriter &writer, const AuthorityHeads &value) noexcept {
  writer.u64(value.universe_head);
  writer.u64(value.topology_head);
  writer.u64(value.law_head);
  writer.u64(value.content_head);
}

void heads(ByteWriter &writer,
           const high_dimensions::HighDimensionAuthorityHeads &value) noexcept {
  writer.u64(value.universe_head);
  writer.u64(value.topology_head);
  writer.u64(value.law_head);
  writer.u64(value.content_head);
}

void route_metrics(ByteWriter &writer,
                   const HighDimensionRouteMetrics &value) noexcept {
  writer.u64(value.energy_cost);
  writer.u64(value.transit_ticks);
  writer.u64(value.cooldown_ticks);
  writer.u32(value.maximum_risk_basis_points);
  writer.u8(value.fold_count);
  writer.u8(value.added_axis_steps);
  writer.u16(value.touched_axis_mask);
  writer.u8(value.distinct_cutset_count);
}

void hash_u8(std::uint64_t &hash, const std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

void hash_bytes(std::uint64_t &hash, const std::byte *data,
                const std::size_t size) noexcept {
  for (std::size_t index = 0U; index < size; ++index)
    hash_u8(hash, static_cast<std::uint8_t>(data[index]));
}

[[nodiscard]] std::uint64_t hash_canonical(
    const D6ProductionCanonicalBytesV1 &bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_bytes(hash, bytes.bytes.data(), bytes.size);
  return hash == 0U ? 1U : hash;
}

void bridge_canonical_fields(ByteWriter &writer,
                             const D5ToD6SchemaBridgeV1 &bridge) noexcept {
  writer.u64(kBridgeDomain);
  writer.u32(bridge.version);
  writer.u8(bridge.predecessor_dimension);
  writer.u8(bridge.successor_dimension);
  axis_schema(writer, bridge.predecessor_schema);
  axis_schema(writer, bridge.successor_schema);
  writer.u64(bridge.predecessor_policy_digest);
  heads(writer, bridge.predecessor_heads);
  heads(writer, bridge.successor_heads);
  writer.u64(bridge.successor_policy_digest);
  writer.u64(bridge.successor_policy_evidence_head);
  writer.u8(bridge.added_axis_index);
  writer.u64(bridge.added_axis_id);
  writer.i64(bridge.added_axis_bounds.minimum);
  writer.i64(bridge.added_axis_bounds.maximum);
  writer.i64(bridge.added_axis_spawn_coordinate);
  writer.i64(bridge.added_axis_objective_coordinate);
  writer.u64(bridge.start_node_id);
  writer.u64(bridge.objective_node_id);
  writer.u64(bridge.completion_event_identity);
  writer.u32(bridge.completion_event_version);
  writer.u8(static_cast<std::uint8_t>(bridge.mechanic));
  writer.u8(static_cast<std::uint8_t>(bridge.counterplay));
  writer.u64(bridge.projection_schema_id);
  writer.u16(bridge.hidden_axis_mask);
  writer.u64(bridge.world_manifest_digest);
  writer.u64(bridge.world_generator_identity);
  writer.u32(bridge.world_generator_version);
  writer.u64(0U); // bridge_digest is a masked cached field.
}

void substrate_pins(ByteWriter &writer,
                    const D6WorldSubstratePinsV1 &pins) noexcept {
  writer.u32(pins.version);
  writer.u32(pins.manifest_version);
  writer.u8(pins.dimension);
  writer.u8(pins.axis_count);
  writer.u8(pins.plane_count);
  writer.u16(pins.required_objective_axis_mask);
  writer.u64(pins.manifest_digest);
  writer.u64(pins.generator_identity);
  writer.u32(pins.generator_version);
  writer.u64(pins.session_entry_schema_digest);
  writer.u64(pins.policy_digest);
  writer.u64(pins.policy_evidence_head);
  writer.u64(pins.universe_head);
  writer.u64(pins.topology_head);
  writer.u64(pins.law_head);
  writer.u64(pins.content_head);
  writer.u64(pins.habitat_catalog_head);
  writer.u64(pins.resource_catalog_head);
  writer.u64(pins.event_catalog_head);
  writer.u16(pins.maximum_nodes_per_transaction);
  writer.u16(pins.maximum_edges_per_transaction);
  writer.u16(pins.maximum_seams_per_transaction);
  writer.u32(pins.maximum_logical_resident_bytes);
  writer.u8(pins.publish_only_after_admission ? 1U : 0U);
  writer.u8(pins.cancellation_before_publish_is_atomic ? 1U : 0U);
  writer.u8(pins.cpu_reference_is_authoritative ? 1U : 0U);
  writer.u8(pins.lower_fidelity_projection_supported ? 1U : 0U);
  writer.u8(pins.addresses_without_global_enumeration ? 1U : 0U);
}

[[nodiscard]] bool checkpoint(const D6ProductionBuildRequestV1 &request,
                              std::uint64_t &work,
                              D6ProductionStatusV1 &status) noexcept {
  if (request.cancel_requested != nullptr &&
      request.cancel_requested->load(std::memory_order_relaxed)) {
    status = D6ProductionStatusV1::Cancelled;
    return false;
  }
  if (request.cancel_after_work_units != 0U &&
      work >= request.cancel_after_work_units) {
    status = D6ProductionStatusV1::WorkBudgetExceeded;
    return false;
  }
  ++work;
  return true;
}

[[nodiscard]] AxisSchema make_d6_schema(const AxisSchema &d5_schema,
                                        bool &valid) noexcept {
  std::array<std::uint64_t, kAxisCapacity> ids = d5_schema.axis_ids;
  std::array<AxisBounds, kAxisCapacity> bounds = d5_schema.bounds;
  ids[kD6ProductionDimensionV1 - 1U] = D6ProductionIdentityV1::kAddedAxisId;
  bounds[kD6ProductionDimensionV1 - 1U] = {-9, 9};
  SchemaStatus status{};
  const auto schema = make_axis_schema(
      kD6ProductionDimensionV1, D6ProductionIdentityV1::kUniverseId,
      D6ProductionIdentityV1::kWorldId,
      D6ProductionIdentityV1::kTopologyEpoch, d5_schema.spatial_unit_id,
      d5_schema.reference_frame_id, ids, bounds, status);
  valid = valid && status == SchemaStatus::Valid;
  return schema;
}

[[nodiscard]] Coordinate make_coordinate(
    const AxisSchema &schema,
    const std::array<std::int64_t, kAxisCapacity> &axes,
    bool &valid) noexcept {
  CoordinateStatus status{};
  const auto coordinate = universe::make_coordinate(schema, axes, status);
  valid = valid && status == CoordinateStatus::Valid;
  return coordinate;
}

struct TransitionSpec final {
  std::uint8_t route = 0;
  std::uint8_t step = 0;
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  std::int8_t delta_a = 0;
  std::int8_t delta_b = 0;
};

[[nodiscard]] HighDimensionPolicy make_d6_policy(
    const MandatoryAxisPolicy &d5_policy, bool &valid) noexcept {
  HighDimensionPolicy policy{};
  policy.predecessor_schema = d5_policy.successor_schema;
  policy.successor_schema = make_d6_schema(d5_policy.successor_schema, valid);
  policy.heads = {
      .universe_head = D6ProductionIdentityV1::kUniverseHead,
      .topology_head = D6ProductionIdentityV1::kTopologyHead,
      .law_head = D6ProductionIdentityV1::kLawHead,
      .content_head = D6ProductionIdentityV1::kContentHead,
  };
  policy.mechanic = EscalationMechanic::OrderedSeamComposition;
  const auto added = static_cast<std::uint8_t>(kD6ProductionDimensionV1 - 1U);
  policy.added_axis = {
      .dimension = kD6ProductionDimensionV1,
      .axis_index = added,
      .axis_id = policy.successor_schema.axis_ids[added],
      .meaning = high_dimensions::AxisGameplayMeaning::OrderedCompositionOffset,
      .spatial_unit_id = policy.successor_schema.spatial_unit_id,
      .reference_frame_id = policy.successor_schema.reference_frame_id,
      .bounds = policy.successor_schema.bounds[added],
      .spawn_coordinate = 0,
      .objective_coordinate = 1,
      .required_route_axis_mask = static_cast<std::uint16_t>(UINT16_C(1) << added),
      .active_coordinate_bytes_per_node =
          static_cast<std::uint32_t>(kD6ProductionDimensionV1) * 8U,
      .reserved_coordinate_bytes_per_node =
          static_cast<std::uint32_t>(kAxisCapacity) * 8U,
  };
  policy.start_node_id = D6ProductionIdentityV1::kNodeBase + 1U;
  policy.objective_node_id = D6ProductionIdentityV1::kNodeBase + 0x900U;
  policy.completion_event_identity =
      D6ProductionIdentityV1::kCompletionEventIdentity;
  policy.completion_event_version =
      D6ProductionIdentityV1::kCompletionEventVersion;

  const std::array<std::uint64_t, 8U> node_ids{
      policy.start_node_id,
      D6ProductionIdentityV1::kNodeBase + 0x10U,
      D6ProductionIdentityV1::kNodeBase + 0x11U,
      D6ProductionIdentityV1::kNodeBase + 0x12U,
      D6ProductionIdentityV1::kNodeBase + 0x20U,
      D6ProductionIdentityV1::kNodeBase + 0x21U,
      D6ProductionIdentityV1::kNodeBase + 0x22U,
      policy.objective_node_id,
  };
  const TopologyNode *d5_objective = nullptr;
  for (std::size_t index = 0U; index < d5_policy.node_count; ++index) {
    if (d5_policy.nodes[index].id == d5_policy.objective_node_id) {
      d5_objective = &d5_policy.nodes[index];
      break;
    }
  }
  if (d5_objective == nullptr) {
    valid = false;
    return policy;
  }

  // A dimensional handoff is an embedding, not a teleport.  Every D6 node is
  // expressed relative to the completed live-D5 objective coordinate.  The
  // start therefore preserves x1-x5 exactly and introduces only x6 at the
  // admitted spawn coordinate.
  std::array<std::array<std::int64_t, kAxisCapacity>, 8U> node_axes{};
  for (auto &axes : node_axes)
    axes = d5_objective->coordinate.axes;
  node_axes[0][5] = policy.added_axis.spawn_coordinate;
  node_axes[1][0] += 1;
  node_axes[1][5] += 1;
  node_axes[2][0] += 1;
  node_axes[2][1] += 1;
  node_axes[2][5] += 2;
  node_axes[3][1] += 1;
  node_axes[3][5] += 1;
  node_axes[4][1] += 2;
  node_axes[4][5] += 1;
  node_axes[5][0] += 2;
  node_axes[5][1] += 2;
  node_axes[6][0] += 2;
  node_axes[6][5] += 1;
  node_axes[7][5] = policy.added_axis.objective_coordinate;
  policy.node_count = static_cast<std::uint8_t>(node_ids.size());
  for (std::size_t index = 0U; index < node_ids.size(); ++index) {
    policy.nodes[index] = {
        .id = node_ids[index],
        .coordinate = make_coordinate(policy.successor_schema, node_axes[index],
                                       valid),
    };
  }

  constexpr std::array<TransitionSpec, 8U> transitions{
      TransitionSpec{0U, 0U, 0U, 5U, 1, 1},
      TransitionSpec{0U, 1U, 1U, 5U, 1, 1},
      TransitionSpec{0U, 2U, 0U, 5U, -1, -1},
      TransitionSpec{0U, 3U, 1U, 5U, -1, 0},
      TransitionSpec{1U, 0U, 1U, 5U, 2, 1},
      TransitionSpec{1U, 1U, 0U, 5U, 2, -1},
      TransitionSpec{1U, 2U, 1U, 5U, -2, 1},
      TransitionSpec{1U, 3U, 0U, 5U, -2, 0},
  };
  const auto projection_schema_id = D6ProductionIdentityV1::kProjectionSchemaId;
  for (std::size_t index = 0U; index < transitions.size(); ++index) {
    const auto &spec = transitions[index];
    const auto route_offset = spec.route == 0U ? 0x10U : 0x20U;
    const auto source_node_index = static_cast<std::size_t>(
        spec.step == 0U ? 0U : (spec.route == 0U ? spec.step : spec.step + 3U));
    const auto destination_node_index = static_cast<std::size_t>(
        spec.step == 3U ? 7U
                        : (spec.route == 0U ? spec.step + 1U
                                            : spec.step + 4U));
    policy.transitions[index] = {
        .id = D6ProductionIdentityV1::kTransitionBase + route_offset + spec.step,
        .kind = HighTransitionKind::PlaneSeam,
        .from_node_id = node_ids[source_node_index],
        .to_node_id = node_ids[destination_node_index],
        .plane_axis_a = spec.axis_a,
        .plane_axis_b = spec.axis_b,
        .cutset_id = 0U,
        .occupancy_policy = OccupancyPolicy::Reject,
        .ai_affordance = AiAffordance::PreviewAndUse,
        .allowed_actor_mask = UINT64_C(0x0000000000000003),
        .preview_schema_id = projection_schema_id,
        .preview_lifetime_ticks = 8U,
        .energy_cost = spec.route == 0U ? 10U : 3U,
        .transit_ticks = spec.route == 0U ? 1U : 3U,
        .cooldown_ticks = spec.route == 0U ? 2U : 1U,
        .risk_basis_points = spec.route == 0U ? 7000U : 1500U,
    };
  }
  policy.transition_count = static_cast<std::uint8_t>(transitions.size());

  policy.routes[0].route_id =
      D6ProductionIdentityV1::kTransitionBase + 0x100U;
  policy.routes[0].step_count = 4U;
  policy.routes[0].transition_ids = {
      policy.transitions[0].id, policy.transitions[1].id,
      policy.transitions[2].id, policy.transitions[3].id, 0U, 0U, 0U, 0U};
  policy.routes[0].expected_metrics = {
      .energy_cost = 40U,
      .transit_ticks = 4U,
      .cooldown_ticks = 8U,
      .maximum_risk_basis_points = 7000U,
      .fold_count = 4U,
      .added_axis_steps = 3U,
      .touched_axis_mask = static_cast<std::uint16_t>(UINT16_C(1) | UINT16_C(2) |
                                                      (UINT16_C(1) << 5U)),
      .distinct_cutset_count = 0U,
  };
  policy.routes[1].route_id =
      D6ProductionIdentityV1::kTransitionBase + 0x200U;
  policy.routes[1].step_count = 4U;
  policy.routes[1].transition_ids = {
      policy.transitions[4].id, policy.transitions[5].id,
      policy.transitions[6].id, policy.transitions[7].id, 0U, 0U, 0U, 0U};
  policy.routes[1].expected_metrics = {
      .energy_cost = 12U,
      .transit_ticks = 12U,
      .cooldown_ticks = 4U,
      .maximum_risk_basis_points = 1500U,
      .fold_count = 4U,
      .added_axis_steps = 3U,
      .touched_axis_mask = static_cast<std::uint16_t>(UINT16_C(1) | UINT16_C(2) |
                                                      (UINT16_C(1) << 5U)),
      .distinct_cutset_count = 0U,
  };
  policy.feasibility = {
      .deadline_transit_ticks = 4U,
      .constrained_energy_budget = 12U,
      .constrained_risk_budget_basis_points = 1500U,
  };
  policy.projection = {
      .version = 1U,
      .schema_id = projection_schema_id,
      .view_axes = {0U, 1U, 2U},
      .view_signs = {1, 1, 1},
      .hidden_axis_mask = static_cast<std::uint16_t>(
          (UINT16_C(1) << 3U) | (UINT16_C(1) << 4U) | (UINT16_C(1) << 5U)),
      .required_route_previews = 2U,
      .maximum_simultaneous_choices = 2U,
      .counterplay = ProjectionCounterplay::InspectThenCommit,
      .counterplay_window_ticks = 18U,
      .disclosure_flags = high_dimensions::HighProjectionCoordinateLabels |
                          high_dimensions::HighProjectionHiddenAxisContours |
                          high_dimensions::HighProjectionRouteRibbons |
                          high_dimensions::HighProjectionPlaneSequence |
                          high_dimensions::HighProjectionCostTimeThreat |
                          high_dimensions::HighProjectionCounterplayWindow |
                          high_dimensions::HighProjectionLowFidelityTable,
  };
  policy.storage = {
      .resident_coordinate_bytes =
          static_cast<std::uint32_t>(policy.node_count) * 6U * 8U,
      .reserved_coordinate_bytes =
          static_cast<std::uint32_t>(policy.node_count) *
          static_cast<std::uint32_t>(kAxisCapacity) * 8U,
      .resident_topology_bytes =
          static_cast<std::uint32_t>(policy.node_count) * 8U +
          static_cast<std::uint32_t>(policy.transition_count) * 82U,
      .resident_route_bytes =
          static_cast<std::uint32_t>(high_dimensions::kHighDimensionRouteCount) *
              42U +
          static_cast<std::uint32_t>(8U) * 8U,
      .maximum_resident_bytes = high_dimensions::kMaximumHighDimensionResidentBytes,
      .maximum_canonical_policy_bytes =
          high_dimensions::kMaximumHighDimensionCanonicalBytes,
      .plane_count = 15U,
      .resident_node_count = policy.node_count,
      .resident_transition_count = policy.transition_count,
  };
  policy.policy_digest =
      high_dimensions::compute_high_dimension_policy_digest(policy);
  return policy;
}

[[nodiscard]] D5ToD6SchemaBridgeV1 make_bridge_base(
    const MandatoryAxisPolicy &d5, const HighDimensionPolicy &d6) noexcept {
  D5ToD6SchemaBridgeV1 bridge{};
  bridge.predecessor_schema = d5.successor_schema;
  bridge.successor_schema = d6.successor_schema;
  bridge.predecessor_policy_digest = d5.policy_digest;
  bridge.predecessor_heads = d5.heads;
  bridge.successor_heads = d6.heads;
  bridge.added_axis_index = d6.added_axis.axis_index;
  bridge.added_axis_id = d6.added_axis.axis_id;
  bridge.added_axis_bounds = d6.added_axis.bounds;
  bridge.added_axis_spawn_coordinate = d6.added_axis.spawn_coordinate;
  bridge.added_axis_objective_coordinate = d6.added_axis.objective_coordinate;
  bridge.start_node_id = d6.start_node_id;
  bridge.objective_node_id = d6.objective_node_id;
  bridge.completion_event_identity = d6.completion_event_identity;
  bridge.completion_event_version = d6.completion_event_version;
  bridge.mechanic = d6.mechanic;
  bridge.counterplay = d6.projection.counterplay;
  bridge.projection_schema_id = d6.projection.schema_id;
  bridge.hidden_axis_mask = d6.projection.hidden_axis_mask;
  return bridge;
}

[[nodiscard]] D6WorldSubstratePinsV1 make_substrate_pins(
    const HighDimensionWorldManifestV1 &manifest,
    const HighDimensionAdmission &admission) noexcept {
  return {
      .version = 1U,
      .manifest_version = manifest.version,
      .dimension = manifest.dimension,
      .axis_count = manifest.axis_count,
      .plane_count = manifest.plane_count,
      .required_objective_axis_mask = manifest.required_objective_axis_mask,
      .manifest_digest = manifest.manifest_digest,
      .generator_identity = manifest.generator_identity,
      .generator_version = manifest.generator_version,
      .session_entry_schema_digest = manifest.session_entry_schema.schema_digest,
      .policy_digest = admission.policy_digest,
      .policy_evidence_head = admission.evidence_head,
      .universe_head = manifest.laws.universe_head,
      .topology_head = manifest.laws.topology_head,
      .law_head = manifest.laws.law_head,
      .content_head = manifest.laws.content_head,
      .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
      .resource_catalog_head = manifest.catalogs.resource_catalog_head,
      .event_catalog_head = manifest.catalogs.event_catalog_head,
      .maximum_nodes_per_transaction =
          manifest.streaming.maximum_nodes_per_transaction,
      .maximum_edges_per_transaction =
          manifest.streaming.maximum_edges_per_transaction,
      .maximum_seams_per_transaction =
          manifest.streaming.maximum_seams_per_transaction,
      .maximum_logical_resident_bytes =
          manifest.streaming.maximum_logical_resident_bytes,
      .publish_only_after_admission = manifest.streaming.publish_only_after_admission,
      .cancellation_before_publish_is_atomic =
          manifest.streaming.cancellation_before_publish_is_atomic,
      .cpu_reference_is_authoritative =
          manifest.streaming.cpu_reference_is_authoritative,
      .lower_fidelity_projection_supported =
          manifest.streaming.lower_fidelity_projection_supported,
      .addresses_without_global_enumeration =
          manifest.streaming.addresses_are_generated_without_global_enumeration,
  };
}

[[nodiscard]] bool substrate_pins_match(
    const D6WorldSubstratePinsV1 &pins,
    const HighDimensionWorldManifestV1 &manifest,
    const HighDimensionAdmission &admission) noexcept {
  return pins == make_substrate_pins(manifest, admission);
}

} // namespace

bool encode_d5_to_d6_schema_bridge_v1(
    const D5ToD6SchemaBridgeV1 &bridge,
    D6ProductionCanonicalBytesV1 &output) noexcept {
  D6ProductionCanonicalBytesV1 candidate{};
  ByteWriter writer(candidate);
  bridge_canonical_fields(writer, bridge);
  if (!writer.valid())
    return false;
  output = candidate;
  return true;
}

std::uint64_t compute_d5_to_d6_schema_bridge_v1_digest(
    const D5ToD6SchemaBridgeV1 &bridge) noexcept {
  D6ProductionCanonicalBytesV1 bytes{};
  return encode_d5_to_d6_schema_bridge_v1(bridge, bytes) ? hash_canonical(bytes)
                                                         : 0U;
}

bool encode_d6_production_policy_v1(
    const D6ProductionPolicyV1 &policy,
    D6ProductionCanonicalBytesV1 &output) noexcept {
  D6ProductionCanonicalBytesV1 bridge_bytes{};
  if (!encode_d5_to_d6_schema_bridge_v1(policy.bridge, bridge_bytes))
    return false;
  high_dimensions::HighDimensionCanonicalBytes high_bytes{};
  if (!high_dimensions::encode_high_dimension_policy(policy.policy,
                                                      high_bytes))
    return false;

  D6ProductionCanonicalBytesV1 candidate{};
  ByteWriter writer(candidate);
  writer.u64(kPolicyDomain);
  writer.u32(policy.version);
  writer.u64(static_cast<std::uint64_t>(bridge_bytes.size));
  writer.bytes(bridge_bytes.bytes.data(), bridge_bytes.size);
  writer.u64(static_cast<std::uint64_t>(high_bytes.size));
  writer.bytes(high_bytes.bytes.data(), high_bytes.size);
  writer.u32(policy.admission.version);
  writer.u8(static_cast<std::uint8_t>(policy.admission.status));
  writer.u8(policy.admission.dimension);
  writer.u64(policy.admission.policy_digest);
  writer.u64(policy.admission.evidence_head);
  heads(writer, policy.admission.heads);
  for (const auto &metrics : policy.admission.route_metrics)
    route_metrics(writer, metrics);
  writer.u8(policy.admission.objective_reachable ? 1U : 0U);
  writer.u8(policy.admission.fixed_slice_unreachable ? 1U : 0U);
  writer.u8(policy.admission.quotient_collision ? 1U : 0U);
  writer.u16(policy.admission.visited_nodes);
  writer.u16(policy.admission.examined_transitions);
  writer.u32(policy.admission.resident_bytes);
  writer.u64(static_cast<std::uint64_t>(policy.admission.canonical_policy.size));
  writer.bytes(policy.admission.canonical_policy.bytes.data(),
               policy.admission.canonical_policy.size);
  substrate_pins(writer, policy.substrate_pins);
  writer.u64(policy.substrate.manifest_digest);
  writer.u64(worldgen::high_dimensions::v1::compute_manifest_digest(
      policy.substrate));
  writer.u64(0U); // policy_digest is a masked cached field.
  if (!writer.valid())
    return false;
  output = candidate;
  return true;
}

std::uint64_t compute_d6_production_policy_v1_digest(
    const D6ProductionPolicyV1 &policy) noexcept {
  D6ProductionCanonicalBytesV1 bytes{};
  return encode_d6_production_policy_v1(policy, bytes) ? hash_canonical(bytes)
                                                       : 0U;
}

bool operator==(const D6ProductionPolicyV1 &left,
                const D6ProductionPolicyV1 &right) noexcept {
  return left.version == right.version && left.bridge == right.bridge &&
         high_dimensions::high_dimension_policy_equal(left.policy,
                                                      right.policy) &&
         left.admission == right.admission &&
         left.substrate_pins == right.substrate_pins &&
         left.substrate == right.substrate &&
         left.policy_digest == right.policy_digest;
}

D6ProductionStatusV1 admit_d6_production_policy_v1(
    const D6ProductionPolicyV1 &policy) noexcept {
  if (policy.version != kD6ProductionPolicyVersionV1 ||
      policy.bridge.version != kD5ToD6SchemaBridgeVersionV1 ||
      policy.bridge.predecessor_dimension != kD5ProductionDimensionV1 ||
      policy.bridge.successor_dimension != kD6ProductionDimensionV1) {
    return D6ProductionStatusV1::InvalidSuccessorPolicy;
  }
  const auto d5 = make_d5_live_product_fixture();
  MandatoryAxisAdmission d5_admission{};
  if (admit_mandatory_axis_policy(d5, d5_admission) !=
      MandatoryAxisStatus::Valid)
    return D6ProductionStatusV1::InvalidLiveD5Admission;
  if (policy.bridge.predecessor_schema != d5.successor_schema ||
      policy.policy.predecessor_schema != d5.successor_schema ||
      policy.bridge.predecessor_policy_digest != d5.policy_digest ||
      policy.bridge.predecessor_heads != d5.heads) {
    return D6ProductionStatusV1::InvalidLiveD5Policy;
  }
  if (validate_axis_schema(policy.bridge.successor_schema) !=
          SchemaStatus::Valid ||
      policy.policy.successor_schema != policy.bridge.successor_schema ||
      policy.policy.predecessor_schema.dimension + 1U !=
          policy.policy.successor_schema.dimension) {
    return D6ProductionStatusV1::InvalidSuccessorSchema;
  }
  HighDimensionAdmission admission{};
  if (high_dimensions::admit_high_dimension_policy(policy.policy, admission) !=
          high_dimensions::HighDimensionStatus::Valid ||
      admission != policy.admission) {
    return D6ProductionStatusV1::InvalidSuccessorAdmission;
  }
  if (policy.bridge.successor_heads != policy.policy.heads ||
      policy.bridge.successor_policy_digest != admission.policy_digest ||
      policy.bridge.successor_policy_evidence_head != admission.evidence_head ||
      policy.bridge.added_axis_index != policy.policy.added_axis.axis_index ||
      policy.bridge.added_axis_id != policy.policy.added_axis.axis_id ||
      policy.bridge.added_axis_bounds != policy.policy.added_axis.bounds ||
      policy.bridge.added_axis_spawn_coordinate !=
          policy.policy.added_axis.spawn_coordinate ||
      policy.bridge.added_axis_objective_coordinate !=
          policy.policy.added_axis.objective_coordinate ||
      policy.bridge.start_node_id != policy.policy.start_node_id ||
      policy.bridge.objective_node_id != policy.policy.objective_node_id ||
      policy.bridge.completion_event_identity !=
          policy.policy.completion_event_identity ||
      policy.bridge.completion_event_version !=
          policy.policy.completion_event_version ||
      policy.bridge.mechanic != policy.policy.mechanic ||
      policy.bridge.counterplay != policy.policy.projection.counterplay ||
      policy.bridge.projection_schema_id != policy.policy.projection.schema_id ||
      policy.bridge.hidden_axis_mask !=
          policy.policy.projection.hidden_axis_mask) {
    return D6ProductionStatusV1::InvalidSuccessorPolicy;
  }
  const TopologyNode *d5_objective = nullptr;
  const HighDimensionNode *d6_start = nullptr;
  for (std::size_t index = 0U; index < d5.node_count; ++index) {
    if (d5.nodes[index].id == d5.objective_node_id) {
      d5_objective = &d5.nodes[index];
      break;
    }
  }
  for (std::size_t index = 0U; index < policy.policy.node_count; ++index) {
    if (policy.policy.nodes[index].id == policy.policy.start_node_id) {
      d6_start = &policy.policy.nodes[index];
      break;
    }
  }
  if (d5_objective == nullptr || d6_start == nullptr ||
      d6_start->coordinate.axes[policy.policy.added_axis.axis_index] !=
          policy.policy.added_axis.spawn_coordinate)
    return D6ProductionStatusV1::InvalidSuccessorPolicy;
  for (std::uint8_t axis = 0U; axis < kD5ProductionDimensionV1; ++axis) {
    if (d6_start->coordinate.axes[axis] !=
        d5_objective->coordinate.axes[axis])
      return D6ProductionStatusV1::InvalidSuccessorPolicy;
  }
  HighDimensionWorldManifestV1 substrate{};
  if (worldgen::high_dimensions::v1::admit_world_manifest(
          policy.policy, admission, substrate) !=
          worldgen::high_dimensions::v1::SubstrateStatusV1::Valid ||
      substrate != policy.substrate ||
      !substrate_pins_match(policy.substrate_pins, substrate, admission)) {
    return D6ProductionStatusV1::InvalidWorldSubstrate;
  }
  if (policy.bridge.world_manifest_digest != substrate.manifest_digest ||
      policy.bridge.world_generator_identity != substrate.generator_identity ||
      policy.bridge.world_generator_version != substrate.generator_version ||
      policy.bridge.bridge_digest !=
          compute_d5_to_d6_schema_bridge_v1_digest(policy.bridge)) {
    return D6ProductionStatusV1::DigestMismatch;
  }
  if (policy.policy_digest !=
      compute_d6_production_policy_v1_digest(policy)) {
    return D6ProductionStatusV1::DigestMismatch;
  }
  return D6ProductionStatusV1::Valid;
}

D6ProductionStatusV1 build_d6_production_policy_v1(
    const D6ProductionBuildRequestV1 &request,
    D6ProductionPolicyV1 &output) noexcept {
  std::uint64_t work = 0U;
  D6ProductionStatusV1 status = D6ProductionStatusV1::Valid;
  if (!checkpoint(request, work, status))
    return status;

  const auto d5 = make_d5_live_product_fixture();
  MandatoryAxisAdmission d5_admission{};
  if (admit_mandatory_axis_policy(d5, d5_admission) !=
      MandatoryAxisStatus::Valid)
    return D6ProductionStatusV1::InvalidLiveD5Admission;
  if (!checkpoint(request, work, status))
    return status;

  bool valid = true;
  auto candidate_policy = make_d6_policy(d5, valid);
  if (!valid || validate_axis_schema(candidate_policy.predecessor_schema) !=
                    SchemaStatus::Valid ||
      validate_axis_schema(candidate_policy.successor_schema) !=
          SchemaStatus::Valid)
    return D6ProductionStatusV1::InvalidSuccessorSchema;
  if (!checkpoint(request, work, status))
    return status;

  HighDimensionAdmission candidate_admission{};
  const auto high_status = high_dimensions::admit_high_dimension_policy(
      candidate_policy, candidate_admission);
  if (high_status != high_dimensions::HighDimensionStatus::Valid) {
    return D6ProductionStatusV1::InvalidSuccessorPolicy;
  }
  if (!checkpoint(request, work, status))
    return status;

  HighDimensionWorldManifestV1 candidate_substrate{};
  if (worldgen::high_dimensions::v1::admit_world_manifest(
          candidate_policy, candidate_admission, candidate_substrate) !=
      worldgen::high_dimensions::v1::SubstrateStatusV1::Valid)
    return D6ProductionStatusV1::InvalidWorldSubstrate;
  if (!checkpoint(request, work, status))
    return status;

  D6ProductionPolicyV1 candidate{};
  candidate.policy = candidate_policy;
  candidate.admission = candidate_admission;
  candidate.substrate = candidate_substrate;
  candidate.substrate_pins =
      make_substrate_pins(candidate.substrate, candidate.admission);
  candidate.bridge = make_bridge_base(d5, candidate.policy);
  candidate.bridge.successor_policy_digest = candidate.admission.policy_digest;
  candidate.bridge.successor_policy_evidence_head =
      candidate.admission.evidence_head;
  candidate.bridge.world_manifest_digest = candidate.substrate.manifest_digest;
  candidate.bridge.world_generator_identity = candidate.substrate.generator_identity;
  candidate.bridge.world_generator_version = candidate.substrate.generator_version;
  candidate.bridge.bridge_digest =
      compute_d5_to_d6_schema_bridge_v1_digest(candidate.bridge);
  if (candidate.bridge.bridge_digest == 0U)
    return D6ProductionStatusV1::CanonicalEncodingOverflow;
  candidate.policy_digest = compute_d6_production_policy_v1_digest(candidate);
  if (candidate.policy_digest == 0U)
    return D6ProductionStatusV1::CanonicalEncodingOverflow;
  const auto admitted = admit_d6_production_policy_v1(candidate);
  if (admitted != D6ProductionStatusV1::Valid)
    return admitted;
  // The final checkpoint is immediately before copy-commit.  A caller that
  // cancels while the bounded candidate is being assembled therefore cannot
  // observe a partially published successor.
  if (!checkpoint(request, work, status))
    return status;
  output = candidate;
  return D6ProductionStatusV1::Valid;
}

D5ToD6SchemaBridgeV1 make_d5_to_d6_schema_bridge_v1() noexcept {
  D6ProductionPolicyV1 policy{};
  return build_d6_production_policy_v1({}, policy) ==
                 D6ProductionStatusV1::Valid
             ? policy.bridge
             : D5ToD6SchemaBridgeV1{};
}

D6ProductionPolicyV1 make_d6_production_policy_v1() noexcept {
  D6ProductionPolicyV1 policy{};
  (void)build_d6_production_policy_v1({}, policy);
  return policy;
}

} // namespace latticewake::universe::progression::production::v1
