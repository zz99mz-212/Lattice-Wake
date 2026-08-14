#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>

#include "projection/projection_frame.hpp"

namespace {

using namespace latticewake::projection;
using namespace latticewake::universe;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

AxisSchema schema_for(std::uint8_t dimension,
                      std::int64_t minimum = -32,
                      std::int64_t maximum = 32) {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    ids[axis] = UINT64_C(1001) + axis;
    bounds[axis] = {minimum, maximum};
  }
  SchemaStatus status{};
  const auto schema = make_axis_schema(dimension, 101, 202, 3, 4, 5,
                                       ids, bounds, status);
  expect(status == SchemaStatus::Valid, "test schema is valid");
  return schema;
}

Coordinate coordinate_for(const AxisSchema& schema,
                          const std::array<std::int64_t, kAxisCapacity>& axes) {
  CoordinateStatus status{};
  const auto coordinate = make_coordinate(schema, axes, status);
  expect(status == CoordinateStatus::Valid, "test coordinate is valid");
  return coordinate;
}

std::uint16_t mask_for(std::uint8_t dimension) {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

std::uint32_t position_knowledge() {
  return knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
         knowledge_bit(KnowledgeFlagV1::PositionKnown);
}

OrderedFrame3V1 frame_for(const AxisSchema& schema) {
  return OrderedFrame3V1{
      .camera_id = 501,
      .camera_revision = 9,
      .axes = {{{.schema_axis = 2,
                 .sign = -1,
                 .axis_id = schema.axis_ids[2],
                 .origin = 1},
                {.schema_axis = 0,
                 .sign = 1,
                 .axis_id = schema.axis_ids[0],
                 .origin = -2},
                {.schema_axis = 3,
                 .sign = -1,
                 .axis_id = schema.axis_ids[3],
                 .origin = 0}}},
  };
}

PointSourceV1 point_for(const AxisSchema& schema,
                        std::array<std::int64_t, kAxisCapacity> axes,
                        std::uint16_t known_mask = 0) {
  return PointSourceV1{
      .coordinate = coordinate_for(schema, axes),
      .known_axis_mask = known_mask == 0 ? mask_for(schema.dimension) : known_mask,
  };
}

ProjectionSourceBatchV1 actor_batch(const AxisSchema& schema,
                                    std::uint64_t generation) {
  ProjectionSourceBatchV1 batch{};
  batch.actor_count = 1;
  std::array<std::int64_t, kAxisCapacity> axes{};
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    axes[axis] = static_cast<std::int64_t>(axis) + 2;
  }
  batch.actors[0] = ActorSourceV1{
      .source_generation = generation,
      .actor_id = 701,
      .actor_type_id = 801,
      .knowledge_flags = position_knowledge(),
      .collision_basis = CollisionBasisV1::None,
      .position = point_for(schema, axes),
  };
  return batch;
}

ProjectionBuildInputV1 input_for(const AxisSchema& schema,
                                 const ProjectionSourceBatchV1& batch,
                                 const OrderedFrame3V1& frame,
                                 std::uint64_t generation = 77,
                                 std::uint64_t canonical_hash = 0x12345678ULL) {
  return ProjectionBuildInputV1{
      .schema = &schema,
      .source = &batch,
      .source_generation = generation,
      .simulation_tick = 600,
      .canonical_state_hash = canonical_hash,
      .selected_frame = frame,
  };
}

void test_signed_ordered_projection_d4_through_d12() {
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    const auto schema = schema_for(dimension);
    const auto selected = frame_for(schema);
    const auto batch = actor_batch(schema, 77);
    const auto input = input_for(schema, batch, selected);
    ProjectionFrameV1 output;
    expect(build_projection_frame_v1(input, output) == ProjectionStatusV1::Valid,
           "D4-D12 ordered projection builds");
    const ProjectionPayloadV1* payload = nullptr;
    expect(acquire_projection_frame_v1(output, 77, payload) ==
               ProjectionStatusV1::Valid &&
               payload != nullptr,
           "D4-D12 frame acquires at exact generation");
    if (payload != nullptr) {
      expect(payload->actors[0].position.visible[0].whole == -3 &&
                 payload->actors[0].position.visible[1].whole == 4 &&
                 payload->actors[0].position.visible[2].whole == -5,
             "signed ordered axes and origins transform exactly");
      const auto selected_mask = static_cast<std::uint16_t>(
          (UINT16_C(1) << 2U) | (UINT16_C(1) << 0U) | (UINT16_C(1) << 3U));
      expect(payload->actors[0].position.hidden_axis_mask ==
                 static_cast<std::uint16_t>(mask_for(dimension) & ~selected_mask),
             "every non-selected operational axis remains explicitly hidden");
      expect(payload->schema == schema,
             "projection pins the complete D4-D12 schema identity");
    }
  }
}

void test_disclosure_and_hidden_axes() {
  const auto schema = schema_for(5);
  const auto selected = frame_for(schema);
  auto batch = actor_batch(schema, 77);
  const auto selected_and_axis_four = static_cast<std::uint16_t>(
      (UINT16_C(1) << 0U) | (UINT16_C(1) << 2U) |
      (UINT16_C(1) << 3U) | (UINT16_C(1) << 4U));
  batch.actors[0].position.known_axis_mask = selected_and_axis_four;
  ProjectionFrameV1 output;
  expect(build_projection_frame_v1(input_for(schema, batch, selected), output) ==
             ProjectionStatusV1::Valid,
         "partially disclosed hidden coordinates build");
  const ProjectionPayloadV1* payload = nullptr;
  expect(acquire_projection_frame_v1(output, 77, payload) ==
             ProjectionStatusV1::Valid,
         "partially disclosed frame acquires");
  if (payload != nullptr) {
    const auto& point = payload->actors[0].position;
    expect(point.disclosed_axes[1] == 0 && point.disclosed_axes[4] == 6 &&
               point.known_hidden_axis_mask == (UINT16_C(1) << 4U) &&
               point.known_hidden_signature != 0,
           "unknown hidden value stays zero while known hidden value is queryable");
  }

  auto undisclosed = batch;
  undisclosed.actors[0].knowledge_flags =
      knowledge_bit(KnowledgeFlagV1::PositionKnown);
  ProjectionFrameV1 rejected;
  expect(build_projection_frame_v1(input_for(schema, undisclosed, selected), rejected) ==
             ProjectionStatusV1::UndisclosedRecord,
         "an undisclosed record cannot cross the projection boundary");
  payload = nullptr;
  expect(acquire_projection_frame_v1(rejected, 77, payload) ==
             ProjectionStatusV1::Unpublished &&
             payload == nullptr,
         "rejected disclosure leaves the output unpublished");

  auto missing_visible = batch;
  missing_visible.actors[0].position.known_axis_mask =
      static_cast<std::uint16_t>(selected_and_axis_four & ~(UINT16_C(1) << 2U));
  ProjectionFrameV1 missing_output;
  expect(build_projection_frame_v1(
             input_for(schema, missing_visible, selected), missing_output) ==
             ProjectionStatusV1::PositionNotKnown,
         "a selected axis cannot reveal an unknown coordinate");
}

void test_all_bounded_record_kinds_and_exact_edges() {
  const auto schema = schema_for(4);
  const auto selected = frame_for(schema);
  ProjectionSourceBatchV1 batch{};
  const std::array<std::int64_t, kAxisCapacity> origin_axes{};
  auto x_axis = origin_axes;
  x_axis[0] = 1;
  auto portal_destination = origin_axes;
  portal_destination[3] = 1;
  batch.segment_count = 1;
  batch.segments[0] = SegmentSourceV1{
      .source_generation = 77,
      .segment_id = 11,
      .endpoint_a_node_id = 21,
      .endpoint_b_node_id = 22,
      .knowledge_flags = position_knowledge() |
                         knowledge_bit(KnowledgeFlagV1::TopologyKnown),
      .endpoint_a = point_for(schema, origin_axes),
      .endpoint_b = point_for(schema, x_axis),
  };
  batch.actor_count = 1;
  auto edge_point = point_for(schema, origin_axes);
  edge_point.coordinate.edge_progress = {901, kEdgeProgressScale / 4U};
  edge_point.edge_axis_plus_one = 1;
  batch.actors[0] = ActorSourceV1{
      .source_generation = 77,
      .actor_id = 31,
      .actor_type_id = 41,
      .knowledge_flags = position_knowledge(),
      .collision_basis = CollisionBasisV1::None,
      .position = edge_point,
  };
  batch.cue_count = 1;
  batch.cues[0] = CueSourceV1{
      .source_generation = 77,
      .cue_id = 51,
      .cue_type_id = 61,
      .knowledge_flags = position_knowledge() |
                         knowledge_bit(KnowledgeFlagV1::RiskKnown),
      .severity_basis_points = 2500,
      .position = point_for(schema, x_axis),
  };
  batch.portal_preview_count = 1;
  batch.portal_previews[0] = PortalPreviewSourceV1{
      .source_generation = 77,
      .preview_id = 71,
      .seam_id = 81,
      .source_node_id = 21,
      .destination_node_id = 91,
      .topology_head = 101,
      .destination_head = 102,
      .law_head = 103,
      .expires_at_tick = 605,
      .risk_basis_points = 1250,
      .knowledge_flags = position_knowledge() |
                         knowledge_bit(KnowledgeFlagV1::DestinationKnown) |
                         knowledge_bit(KnowledgeFlagV1::TopologyKnown) |
                         knowledge_bit(KnowledgeFlagV1::RiskKnown),
      .source = point_for(schema, origin_axes),
      .destination = point_for(schema, portal_destination),
  };

  ProjectionFrameV1 output;
  expect(build_projection_frame_v1(input_for(schema, batch, selected), output) ==
             ProjectionStatusV1::Valid,
         "all bounded record types build together");
  const ProjectionPayloadV1* payload = nullptr;
  expect(acquire_projection_frame_v1(output, 77, payload) ==
             ProjectionStatusV1::Valid,
         "mixed bounded record frame acquires");
  if (payload != nullptr) {
    expect(payload->segment_count == 1 && payload->actor_count == 1 &&
               payload->cue_count == 1 && payload->portal_preview_count == 1,
           "all admitted record counts publish");
    expect(payload->actors[0].position.visible[1].fraction_units ==
                   kEdgeProgressScale / 4U &&
               payload->actors[0].position.visible[1].fraction_sign == 1 &&
               payload->actors[0].position.source_edge_id == 901,
           "selected edge progress remains exact Q32.32 geometry");
    expect(payload->portal_previews[0].destination_head == 102 &&
               payload->portal_previews[0].expires_at_tick == 605,
           "portal preview preserves destination generation and lifetime heads");
  }
}

void test_frame_and_batch_rejections() {
  const auto schema = schema_for(4);
  auto selected = frame_for(schema);
  auto batch = actor_batch(schema, 77);

  auto repeated = selected;
  repeated.axes[2] = repeated.axes[0];
  ProjectionFrameV1 repeated_output;
  expect(build_projection_frame_v1(input_for(schema, batch, repeated),
                                   repeated_output) ==
             ProjectionStatusV1::RepeatedAxis,
         "repeated selected axes reject");

  auto invalid_axis = selected;
  invalid_axis.axes[1].schema_axis = schema.dimension;
  ProjectionFrameV1 invalid_axis_output;
  expect(build_projection_frame_v1(input_for(schema, batch, invalid_axis),
                                   invalid_axis_output) ==
             ProjectionStatusV1::AxisOutOfRange,
         "out-of-range selected axis rejects");

  auto invalid_sign = selected;
  invalid_sign.axes[1].sign = 0;
  ProjectionFrameV1 invalid_sign_output;
  expect(build_projection_frame_v1(input_for(schema, batch, invalid_sign),
                                   invalid_sign_output) ==
             ProjectionStatusV1::InvalidAxisSign,
         "non-signed basis entry rejects");

  auto stale = batch;
  stale.actors[0].source_generation = 76;
  ProjectionFrameV1 stale_output;
  expect(build_projection_frame_v1(input_for(schema, stale, selected), stale_output) ==
             ProjectionStatusV1::StaleGeneration,
         "stale source record rejects");

  auto dirty = batch;
  dirty.actors[1].actor_id = 999;
  ProjectionFrameV1 dirty_output;
  expect(build_projection_frame_v1(input_for(schema, dirty, selected), dirty_output) ==
             ProjectionStatusV1::DirtyTail,
         "nonzero fixed-array tail rejects");

  auto overflow_count = batch;
  overflow_count.actor_count = kMaximumProjectionActors + 1U;
  ProjectionFrameV1 capacity_output;
  expect(build_projection_frame_v1(
             input_for(schema, overflow_count, selected), capacity_output) ==
             ProjectionStatusV1::CapacityExceeded,
         "count beyond fixed capacity rejects");

  auto duplicate = batch;
  duplicate.actor_count = 2;
  duplicate.actors[1] = duplicate.actors[0];
  ProjectionFrameV1 duplicate_output;
  expect(build_projection_frame_v1(input_for(schema, duplicate, selected),
                                   duplicate_output) ==
             ProjectionStatusV1::DuplicateRecordIdentity,
         "duplicate stable IDs reject in bounded linear index");
}

void test_projection_overlap_is_not_collision() {
  const auto schema = schema_for(4);
  const auto selected = frame_for(schema);
  auto batch = actor_batch(schema, 77);
  batch.actor_count = 2;
  batch.actors[1] = batch.actors[0];
  batch.actors[1].actor_id = 702;
  // Axis 1 is hidden by the selected 2,0,3 frame. The actors visually overlap
  // while occupying different canonical D4 coordinates.
  ++batch.actors[1].position.coordinate.axes[1];
  ProjectionFrameV1 accepted;
  expect(build_projection_frame_v1(input_for(schema, batch, selected), accepted) ==
             ProjectionStatusV1::Valid,
         "lossy 3D overlap is accepted without inventing collision");
  const ProjectionPayloadV1* payload = nullptr;
  expect(acquire_projection_frame_v1(accepted, 77, payload) ==
             ProjectionStatusV1::Valid,
         "overlap frame acquires");
  if (payload != nullptr) {
    expect(payload->actors[0].position.visible ==
                   payload->actors[1].position.visible &&
               payload->actors[0].canonical_collision_group_id == 0 &&
               payload->actors[1].canonical_collision_group_id == 0,
           "projected overlap remains collision-neutral");
  }

  batch.actors[1].collision_basis = CollisionBasisV1::ProjectedOverlap;
  ProjectionFrameV1 rejected;
  expect(build_projection_frame_v1(input_for(schema, batch, selected), rejected) ==
             ProjectionStatusV1::ProjectedOverlapIsNotCollision,
         "a renderer-derived collision assertion rejects");
}

void test_overflow_publication_and_camera_hash_independence() {
  const auto extreme_schema = schema_for(
      4, std::numeric_limits<std::int64_t>::min(),
      std::numeric_limits<std::int64_t>::max());
  auto extreme_frame = frame_for(extreme_schema);
  extreme_frame.axes[1].origin = std::numeric_limits<std::int64_t>::min();
  auto extreme_batch = actor_batch(extreme_schema, 77);
  extreme_batch.actors[0].position.coordinate.axes[0] =
      std::numeric_limits<std::int64_t>::max();
  ProjectionFrameV1 overflow_output;
  expect(build_projection_frame_v1(
             input_for(extreme_schema, extreme_batch, extreme_frame),
             overflow_output) == ProjectionStatusV1::ArithmeticOverflow,
         "signed camera subtraction overflow rejects before publication");

  const auto schema = schema_for(4);
  const auto selected = frame_for(schema);
  const auto batch = actor_batch(schema, 77);
  ProjectionFrameV1 first;
  const ProjectionPayloadV1* payload = nullptr;
  expect(acquire_projection_frame_v1(first, 77, payload) ==
             ProjectionStatusV1::Unpublished,
         "unpublished frame cannot be acquired");
  const auto input = input_for(schema, batch, selected, 77, 0xabcdefULL);
  expect(build_projection_frame_v1(input, first) == ProjectionStatusV1::Valid,
         "valid payload publishes once");
  expect(acquire_projection_frame_v1(first, 76, payload) ==
             ProjectionStatusV1::StalePublication &&
             payload == nullptr,
         "reader rejects stale publication generation");
  expect(acquire_projection_frame_v1(first, 77, payload) ==
             ProjectionStatusV1::Valid &&
             payload != nullptr && payload->source_generation == 77 &&
             payload->structure_size == sizeof(ProjectionPayloadV1),
         "release/acquire stamp exposes one complete matching payload");
  expect(build_projection_frame_v1(input, first) ==
             ProjectionStatusV1::OutputAlreadyPublished,
         "immutable published object rejects a second write");

  auto moved_camera = selected;
  ++moved_camera.camera_revision;
  ++moved_camera.axes[0].origin;
  ProjectionFrameV1 second;
  expect(build_projection_frame_v1(
             input_for(schema, batch, moved_camera, 77, 0xabcdefULL), second) ==
             ProjectionStatusV1::Valid,
         "a second camera view publishes independently");
  const ProjectionPayloadV1* second_payload = nullptr;
  expect(acquire_projection_frame_v1(second, 77, second_payload) ==
             ProjectionStatusV1::Valid &&
             second_payload != nullptr,
         "second camera view acquires");
  if (payload != nullptr && second_payload != nullptr) {
    expect(payload->canonical_state_hash == second_payload->canonical_state_hash &&
               payload->canonical_state_hash == 0xabcdefULL &&
               payload->projection_hash != second_payload->projection_hash,
           "camera changes view hash without changing canonical hash");
  }
}

}  // namespace

int main() {
  test_signed_ordered_projection_d4_through_d12();
  test_disclosure_and_hidden_axes();
  test_all_bounded_record_kinds_and_exact_edges();
  test_frame_and_batch_rejections();
  test_projection_overlap_is_not_collision();
  test_overflow_publication_and_camera_hash_independence();
  if (failures != 0) {
    std::cerr << failures << " projection frame test(s) failed\n";
    return 1;
  }
  std::cout << "projection frame tests passed; frame_bytes="
            << sizeof(ProjectionFrameV1) << "; triple_slot_bytes="
            << 3U * sizeof(ProjectionFrameV1) << '\n';
  return 0;
}
