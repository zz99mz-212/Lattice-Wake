#include "projection/projection_frame.hpp"

#include <array>
#include <limits>
#include <type_traits>

namespace latticewake::projection {
namespace {

constexpr std::uint64_t kBuildingStamp = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kKnownKnowledgeFlags =
    knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
    knowledge_bit(KnowledgeFlagV1::PositionKnown) |
    knowledge_bit(KnowledgeFlagV1::DestinationKnown) |
    knowledge_bit(KnowledgeFlagV1::RiskKnown) |
    knowledge_bit(KnowledgeFlagV1::TopologyKnown);

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Unsigned = std::make_unsigned_t<T>;
  const auto bits = static_cast<Unsigned>(value);
  for (std::size_t byte = 0; byte < sizeof(T); ++byte) {
    hash ^= static_cast<std::uint8_t>(bits >> (byte * 8U));
    hash *= kFnvPrime;
  }
}

void hash_point(std::uint64_t& hash, const ProjectedPointV1& point) noexcept {
  for (const auto& value : point.visible) {
    hash_integer(hash, value.whole);
    hash_integer(hash, value.fraction_units);
    hash_integer(hash, value.fraction_sign);
  }
  for (const auto value : point.disclosed_axes) {
    hash_integer(hash, value);
  }
  hash_integer(hash, point.known_axis_mask);
  hash_integer(hash, point.hidden_axis_mask);
  hash_integer(hash, point.known_hidden_axis_mask);
  hash_integer(hash, point.edge_axis_plus_one);
  hash_integer(hash, point.source_edge_id);
  hash_integer(hash, point.source_edge_units);
  hash_integer(hash, point.known_hidden_signature);
}

[[nodiscard]] bool checked_subtract(std::int64_t left, std::int64_t right,
                                    std::int64_t& result) noexcept {
  if ((right > 0 && left < std::numeric_limits<std::int64_t>::min() + right) ||
      (right < 0 && left > std::numeric_limits<std::int64_t>::max() + right)) {
    return false;
  }
  result = left - right;
  return true;
}

[[nodiscard]] bool checked_signed_offset(std::int64_t value, std::int64_t origin,
                                         std::int8_t sign,
                                         std::int64_t& result) noexcept {
  std::int64_t offset = 0;
  if (!checked_subtract(value, origin, offset)) {
    return false;
  }
  if (sign == 1) {
    result = offset;
    return true;
  }
  if (offset == std::numeric_limits<std::int64_t>::min()) {
    return false;
  }
  result = -offset;
  return true;
}

[[nodiscard]] std::uint16_t active_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - UINT32_C(1));
}

[[nodiscard]] ProjectionStatusV1 validate_frame(
    const universe::AxisSchema& schema, const OrderedFrame3V1& frame) noexcept {
  if (frame.camera_id == 0) {
    return ProjectionStatusV1::MissingFrameIdentity;
  }
  std::uint16_t used = 0;
  for (const auto& axis : frame.axes) {
    if (axis.schema_axis >= schema.dimension) {
      return ProjectionStatusV1::AxisOutOfRange;
    }
    const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis.schema_axis);
    if ((used & bit) != 0) {
      return ProjectionStatusV1::RepeatedAxis;
    }
    used = static_cast<std::uint16_t>(used | bit);
    if (axis.axis_id != schema.axis_ids[axis.schema_axis]) {
      return ProjectionStatusV1::AxisIdentityMismatch;
    }
    if (axis.sign != -1 && axis.sign != 1) {
      return ProjectionStatusV1::InvalidAxisSign;
    }
  }
  return ProjectionStatusV1::Valid;
}

template <typename T, std::size_t N>
[[nodiscard]] bool tail_is_clean(const std::array<T, N>& entries,
                                 std::size_t count) noexcept {
  for (std::size_t index = count; index < N; ++index) {
    if (entries[index] != T{}) {
      return false;
    }
  }
  return true;
}

template <typename T, std::size_t N, typename IdFn>
[[nodiscard]] ProjectionStatusV1 validate_unique_ids(
    const std::array<T, N>& entries, std::size_t count, IdFn id_of) noexcept {
  static_assert((N & (N - 1U)) == 0U);
  std::array<std::uint64_t, 2U * N> table{};
  constexpr std::size_t mask = table.size() - 1U;
  for (std::size_t item = 0; item < count; ++item) {
    const auto id = id_of(entries[item]);
    if (id == 0) {
      return ProjectionStatusV1::MissingRecordIdentity;
    }
    auto slot = static_cast<std::size_t>((id * UINT64_C(11400714819323198485)) & mask);
    while (table[slot] != 0) {
      if (table[slot] == id) {
        return ProjectionStatusV1::DuplicateRecordIdentity;
      }
      slot = (slot + 1U) & mask;
    }
    table[slot] = id;
  }
  return ProjectionStatusV1::Valid;
}

[[nodiscard]] ProjectionStatusV1 validate_knowledge(
    std::uint32_t flags, std::uint32_t required_context) noexcept {
  if ((flags & ~kKnownKnowledgeFlags) != 0) {
    return ProjectionStatusV1::InvalidKnowledgeFlags;
  }
  if ((flags & knowledge_bit(KnowledgeFlagV1::RecordDisclosed)) == 0) {
    return ProjectionStatusV1::UndisclosedRecord;
  }
  if ((flags & knowledge_bit(KnowledgeFlagV1::PositionKnown)) == 0 ||
      (flags & required_context) != required_context) {
    return ProjectionStatusV1::PositionNotKnown;
  }
  return ProjectionStatusV1::Valid;
}

[[nodiscard]] ProjectionStatusV1 project_point(
    const universe::AxisSchema& schema, const OrderedFrame3V1& frame,
    const PointSourceV1& source, ProjectedPointV1& output) noexcept {
  if (universe::validate_coordinate(schema, source.coordinate) !=
      universe::CoordinateStatus::Valid) {
    return ProjectionStatusV1::InvalidCoordinate;
  }
  const auto active_mask = active_axis_mask(schema.dimension);
  if ((source.known_axis_mask & static_cast<std::uint16_t>(~active_mask)) != 0) {
    return ProjectionStatusV1::InvalidKnowledgeFlags;
  }
  std::uint16_t visible_mask = 0;
  for (const auto& selected : frame.axes) {
    visible_mask = static_cast<std::uint16_t>(
        visible_mask | static_cast<std::uint16_t>(UINT16_C(1) << selected.schema_axis));
  }
  if ((source.known_axis_mask & visible_mask) != visible_mask) {
    return ProjectionStatusV1::PositionNotKnown;
  }

  const bool interior = source.coordinate.edge_progress.edge_id != 0;
  std::uint8_t edge_axis = 0;
  if (!interior) {
    if (source.edge_axis_plus_one != 0) {
      return ProjectionStatusV1::InvalidEdgeAxis;
    }
  } else {
    if (source.edge_axis_plus_one == 0 ||
        source.edge_axis_plus_one > schema.dimension) {
      return ProjectionStatusV1::InvalidEdgeAxis;
    }
    edge_axis = static_cast<std::uint8_t>(source.edge_axis_plus_one - 1U);
    const auto edge_bit = static_cast<std::uint16_t>(UINT16_C(1) << edge_axis);
    if ((source.known_axis_mask & edge_bit) == 0) {
      return ProjectionStatusV1::PositionNotKnown;
    }
  }

  ProjectedPointV1 candidate{};
  candidate.known_axis_mask = source.known_axis_mask;
  candidate.hidden_axis_mask = static_cast<std::uint16_t>(active_mask & ~visible_mask);
  candidate.known_hidden_axis_mask =
      static_cast<std::uint16_t>(candidate.hidden_axis_mask & source.known_axis_mask);
  candidate.edge_axis_plus_one = source.edge_axis_plus_one;
  candidate.source_edge_id = source.coordinate.edge_progress.edge_id;
  candidate.source_edge_units = source.coordinate.edge_progress.units;
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
    if ((source.known_axis_mask & bit) != 0) {
      candidate.disclosed_axes[axis] = source.coordinate.axes[axis];
    }
  }

  std::uint64_t hidden_hash = kFnvOffset;
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    const auto bit = static_cast<std::uint16_t>(UINT16_C(1) << axis);
    if ((candidate.known_hidden_axis_mask & bit) != 0) {
      hash_integer(hidden_hash, schema.axis_ids[axis]);
      hash_integer(hidden_hash, source.coordinate.axes[axis]);
      if (interior && axis == edge_axis) {
        hash_integer(hidden_hash, source.coordinate.edge_progress.edge_id);
        hash_integer(hidden_hash, source.coordinate.edge_progress.units);
      }
    }
  }
  candidate.known_hidden_signature =
      candidate.known_hidden_axis_mask == 0 ? 0 : hidden_hash;

  for (std::size_t view_axis = 0; view_axis < frame.axes.size(); ++view_axis) {
    const auto& selected = frame.axes[view_axis];
    auto& projected = candidate.visible[view_axis];
    if (!checked_signed_offset(source.coordinate.axes[selected.schema_axis],
                               selected.origin, selected.sign, projected.whole)) {
      return ProjectionStatusV1::ArithmeticOverflow;
    }
    if (interior && edge_axis == selected.schema_axis) {
      projected.fraction_units = source.coordinate.edge_progress.units;
      projected.fraction_sign = selected.sign;
    }
  }
  output = candidate;
  return ProjectionStatusV1::Valid;
}

[[nodiscard]] std::uint64_t compute_projection_hash(
    const ProjectionPayloadV1& payload) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, payload.version);
  hash_integer(hash, payload.source_generation);
  hash_integer(hash, payload.simulation_tick);
  hash_integer(hash, payload.schema.schema_digest);
  hash_integer(hash, payload.selected_frame.camera_id);
  hash_integer(hash, payload.selected_frame.camera_revision);
  for (const auto& axis : payload.selected_frame.axes) {
    hash_integer(hash, axis.schema_axis);
    hash_integer(hash, axis.sign);
    hash_integer(hash, axis.axis_id);
    hash_integer(hash, axis.origin);
  }
  hash_integer(hash, payload.segment_count);
  hash_integer(hash, payload.actor_count);
  hash_integer(hash, payload.cue_count);
  hash_integer(hash, payload.portal_preview_count);
  for (std::size_t index = 0; index < payload.segment_count; ++index) {
    const auto& record = payload.segments[index];
    hash_integer(hash, record.segment_id);
    hash_integer(hash, record.endpoint_a_node_id);
    hash_integer(hash, record.endpoint_b_node_id);
    hash_integer(hash, record.knowledge_flags);
    hash_point(hash, record.endpoint_a);
    hash_point(hash, record.endpoint_b);
  }
  for (std::size_t index = 0; index < payload.actor_count; ++index) {
    const auto& record = payload.actors[index];
    hash_integer(hash, record.actor_id);
    hash_integer(hash, record.actor_type_id);
    hash_integer(hash, record.canonical_collision_group_id);
    hash_integer(hash, static_cast<std::uint8_t>(record.collision_basis));
    hash_integer(hash, record.knowledge_flags);
    hash_point(hash, record.position);
  }
  for (std::size_t index = 0; index < payload.cue_count; ++index) {
    const auto& record = payload.cues[index];
    hash_integer(hash, record.cue_id);
    hash_integer(hash, record.cue_type_id);
    hash_integer(hash, record.knowledge_flags);
    hash_integer(hash, record.severity_basis_points);
    hash_point(hash, record.position);
  }
  for (std::size_t index = 0; index < payload.portal_preview_count; ++index) {
    const auto& record = payload.portal_previews[index];
    hash_integer(hash, record.preview_id);
    hash_integer(hash, record.seam_id);
    hash_integer(hash, record.source_node_id);
    hash_integer(hash, record.destination_node_id);
    hash_integer(hash, record.topology_head);
    hash_integer(hash, record.destination_head);
    hash_integer(hash, record.law_head);
    hash_integer(hash, record.expires_at_tick);
    hash_integer(hash, record.risk_basis_points);
    hash_integer(hash, record.knowledge_flags);
    hash_point(hash, record.source);
    hash_point(hash, record.destination);
  }
  return hash == 0 ? 1 : hash;
}

[[nodiscard]] ProjectionStatusV1 validate_common_input(
    const ProjectionBuildInputV1& input) noexcept {
  if (input.schema == nullptr || input.source == nullptr) {
    return ProjectionStatusV1::MissingInput;
  }
  if (universe::validate_axis_schema(*input.schema) != universe::SchemaStatus::Valid) {
    return ProjectionStatusV1::InvalidSchema;
  }
  if (input.source_generation == 0) {
    return ProjectionStatusV1::MissingGeneration;
  }
  if (input.source_generation == kBuildingStamp) {
    return ProjectionStatusV1::ReservedGeneration;
  }
  if (input.canonical_state_hash == 0) {
    return ProjectionStatusV1::MissingCanonicalHash;
  }
  return validate_frame(*input.schema, input.selected_frame);
}

}  // namespace

ProjectionStatusV1 build_projection_frame_v1(
    const ProjectionBuildInputV1& input, ProjectionFrameV1& output) noexcept {
  auto status = validate_common_input(input);
  if (status != ProjectionStatusV1::Valid) {
    return status;
  }
  const auto& schema = *input.schema;
  const auto& source = *input.source;
  if (source.segment_count > source.segments.size() ||
      source.actor_count > source.actors.size() ||
      source.cue_count > source.cues.size() ||
      source.portal_preview_count > source.portal_previews.size()) {
    return ProjectionStatusV1::CapacityExceeded;
  }
  if (!tail_is_clean(source.segments, source.segment_count) ||
      !tail_is_clean(source.actors, source.actor_count) ||
      !tail_is_clean(source.cues, source.cue_count) ||
      !tail_is_clean(source.portal_previews, source.portal_preview_count)) {
    return ProjectionStatusV1::DirtyTail;
  }

  status = validate_unique_ids(source.segments, source.segment_count,
                               [](const auto& value) { return value.segment_id; });
  if (status == ProjectionStatusV1::Valid) {
    status = validate_unique_ids(source.actors, source.actor_count,
                                 [](const auto& value) { return value.actor_id; });
  }
  if (status == ProjectionStatusV1::Valid) {
    status = validate_unique_ids(source.cues, source.cue_count,
                                 [](const auto& value) { return value.cue_id; });
  }
  if (status == ProjectionStatusV1::Valid) {
    status = validate_unique_ids(source.portal_previews, source.portal_preview_count,
                                 [](const auto& value) { return value.preview_id; });
  }
  if (status != ProjectionStatusV1::Valid) {
    return status;
  }

  // Validate the entire admitted prefix before reserving the one-shot output.
  // This keeps rejection atomic without zero-building a capacity-sized payload
  // on every publication. Point projection uses only a small record scratch.
  for (std::size_t index = 0; index < source.segment_count; ++index) {
    const auto& record = source.segments[index];
    if (record.source_generation != input.source_generation) {
      return ProjectionStatusV1::StaleGeneration;
    }
    if (record.endpoint_a_node_id == 0 || record.endpoint_b_node_id == 0 ||
        record.endpoint_a_node_id == record.endpoint_b_node_id) {
      return ProjectionStatusV1::MissingRecordIdentity;
    }
    status = validate_knowledge(
        record.knowledge_flags, knowledge_bit(KnowledgeFlagV1::TopologyKnown));
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
    ProjectedPointV1 first{};
    ProjectedPointV1 second{};
    status = project_point(schema, input.selected_frame, record.endpoint_a,
                           first);
    if (status == ProjectionStatusV1::Valid) {
      status = project_point(schema, input.selected_frame, record.endpoint_b,
                             second);
    }
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
  }

  for (std::size_t index = 0; index < source.actor_count; ++index) {
    const auto& record = source.actors[index];
    if (record.source_generation != input.source_generation) {
      return ProjectionStatusV1::StaleGeneration;
    }
    if (record.actor_type_id == 0) {
      return ProjectionStatusV1::MissingRecordIdentity;
    }
    status = validate_knowledge(record.knowledge_flags, 0);
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
    if (record.collision_basis == CollisionBasisV1::ProjectedOverlap) {
      return ProjectionStatusV1::ProjectedOverlapIsNotCollision;
    }
    if ((record.collision_basis == CollisionBasisV1::None &&
         (record.canonical_collision_group_id != 0 ||
          record.collision_authority_generation != 0)) ||
        (record.collision_basis == CollisionBasisV1::CanonicalSimulation &&
         (record.canonical_collision_group_id == 0 ||
          record.collision_authority_generation != input.source_generation)) ||
        (record.collision_basis != CollisionBasisV1::None &&
         record.collision_basis != CollisionBasisV1::CanonicalSimulation)) {
      return ProjectionStatusV1::InvalidCollisionProvenance;
    }
    ProjectedPointV1 point{};
    status = project_point(schema, input.selected_frame, record.position,
                           point);
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
  }

  for (std::size_t index = 0; index < source.cue_count; ++index) {
    const auto& record = source.cues[index];
    if (record.source_generation != input.source_generation) {
      return ProjectionStatusV1::StaleGeneration;
    }
    if (record.cue_type_id == 0) {
      return ProjectionStatusV1::MissingRecordIdentity;
    }
    status = validate_knowledge(record.knowledge_flags, 0);
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
    ProjectedPointV1 point{};
    status = project_point(schema, input.selected_frame, record.position,
                           point);
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
  }

  for (std::size_t index = 0; index < source.portal_preview_count; ++index) {
    const auto& record = source.portal_previews[index];
    if (record.source_generation != input.source_generation) {
      return ProjectionStatusV1::StaleGeneration;
    }
    if (record.seam_id == 0 || record.source_node_id == 0 ||
        record.destination_node_id == 0 || record.topology_head == 0 ||
        record.destination_head == 0 || record.law_head == 0) {
      return ProjectionStatusV1::MissingRecordIdentity;
    }
    if (record.expires_at_tick < input.simulation_tick) {
      return ProjectionStatusV1::ExpiredPortalPreview;
    }
    status = validate_knowledge(
        record.knowledge_flags,
        knowledge_bit(KnowledgeFlagV1::DestinationKnown) |
            knowledge_bit(KnowledgeFlagV1::TopologyKnown));
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
    ProjectedPointV1 first{};
    ProjectedPointV1 second{};
    status = project_point(schema, input.selected_frame, record.source,
                           first);
    if (status == ProjectionStatusV1::Valid) {
      status = project_point(schema, input.selected_frame, record.destination,
                             second);
    }
    if (status != ProjectionStatusV1::Valid) {
      return status;
    }
  }

  std::uint64_t expected = 0;
  if (!output.publication_stamp_.compare_exchange_strong(
          expected, kBuildingStamp, std::memory_order_acq_rel,
          std::memory_order_acquire)) {
    return expected == kBuildingStamp ? ProjectionStatusV1::PublicationInProgress
                                      : ProjectionStatusV1::OutputAlreadyPublished;
  }

  auto& candidate = output.payload_;
  candidate.structure_size = static_cast<std::uint32_t>(sizeof(ProjectionPayloadV1));
  candidate.source_generation = input.source_generation;
  candidate.simulation_tick = input.simulation_tick;
  candidate.canonical_state_hash = input.canonical_state_hash;
  candidate.schema = schema;
  candidate.selected_frame = input.selected_frame;
  candidate.segment_count = source.segment_count;
  candidate.actor_count = source.actor_count;
  candidate.cue_count = source.cue_count;
  candidate.portal_preview_count = source.portal_preview_count;

  for (std::size_t index = 0; index < source.segment_count; ++index) {
    const auto& record = source.segments[index];
    auto& projected = candidate.segments[index];
    projected.segment_id = record.segment_id;
    projected.endpoint_a_node_id = record.endpoint_a_node_id;
    projected.endpoint_b_node_id = record.endpoint_b_node_id;
    projected.knowledge_flags = record.knowledge_flags;
    (void)project_point(schema, input.selected_frame, record.endpoint_a,
                        projected.endpoint_a);
    (void)project_point(schema, input.selected_frame, record.endpoint_b,
                        projected.endpoint_b);
  }
  for (std::size_t index = 0; index < source.actor_count; ++index) {
    const auto& record = source.actors[index];
    auto& projected = candidate.actors[index];
    projected.actor_id = record.actor_id;
    projected.actor_type_id = record.actor_type_id;
    projected.canonical_collision_group_id = record.canonical_collision_group_id;
    projected.knowledge_flags = record.knowledge_flags;
    projected.collision_basis = record.collision_basis;
    (void)project_point(schema, input.selected_frame, record.position,
                        projected.position);
  }
  for (std::size_t index = 0; index < source.cue_count; ++index) {
    const auto& record = source.cues[index];
    auto& projected = candidate.cues[index];
    projected.cue_id = record.cue_id;
    projected.cue_type_id = record.cue_type_id;
    projected.knowledge_flags = record.knowledge_flags;
    projected.severity_basis_points = record.severity_basis_points;
    (void)project_point(schema, input.selected_frame, record.position,
                        projected.position);
  }
  for (std::size_t index = 0; index < source.portal_preview_count; ++index) {
    const auto& record = source.portal_previews[index];
    auto& projected = candidate.portal_previews[index];
    projected.preview_id = record.preview_id;
    projected.seam_id = record.seam_id;
    projected.source_node_id = record.source_node_id;
    projected.destination_node_id = record.destination_node_id;
    projected.topology_head = record.topology_head;
    projected.destination_head = record.destination_head;
    projected.law_head = record.law_head;
    projected.expires_at_tick = record.expires_at_tick;
    projected.risk_basis_points = record.risk_basis_points;
    projected.knowledge_flags = record.knowledge_flags;
    (void)project_point(schema, input.selected_frame, record.source,
                        projected.source);
    (void)project_point(schema, input.selected_frame, record.destination,
                        projected.destination);
  }
  candidate.projection_hash = compute_projection_hash(candidate);
  output.publication_stamp_.store(input.source_generation, std::memory_order_release);
  return ProjectionStatusV1::Valid;
}

ProjectionStatusV1 acquire_projection_frame_v1(
    const ProjectionFrameV1& frame, std::uint64_t expected_generation,
    const ProjectionPayloadV1*& payload) noexcept {
  payload = nullptr;
  const auto stamp = frame.publication_stamp_.load(std::memory_order_acquire);
  if (stamp == 0) {
    return ProjectionStatusV1::Unpublished;
  }
  if (stamp == kBuildingStamp) {
    return ProjectionStatusV1::PublicationInProgress;
  }
  if (stamp != expected_generation) {
    return ProjectionStatusV1::StalePublication;
  }
  payload = &frame.payload_;
  return ProjectionStatusV1::Valid;
}

}  // namespace latticewake::projection
