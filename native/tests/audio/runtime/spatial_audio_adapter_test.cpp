#include "audio/runtime/spatial_audio_adapter.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::size_t> allocation_count{0};

[[gnu::noinline]] void* counted_allocate(std::size_t size) {
  allocation_count.fetch_add(1, std::memory_order_relaxed);
  if (void* const memory = std::malloc(size)) return memory;
  throw std::bad_alloc{};
}

using namespace latticewake;
using namespace latticewake::audio;
using namespace latticewake::audio::runtime;
using namespace latticewake::audio::spatial;
using namespace latticewake::projection;
using namespace latticewake::universe;

constexpr std::uint64_t kGeneration = 77;

AxisSchema make_schema() {
  std::array<std::uint64_t, kAxisCapacity> ids{};
  std::array<AxisBounds, kAxisCapacity> bounds{};
  for (std::size_t axis = 0; axis < 6; ++axis) {
    ids[axis] = 1'001 + axis;
    bounds[axis] = {-16, 16};
  }
  SchemaStatus status{};
  const auto schema = make_axis_schema(6, 1, 2, 3, 4, 5, ids, bounds, status);
  assert(status == SchemaStatus::Valid);
  return schema;
}

Coordinate point(const AxisSchema& schema,
                 std::array<std::int64_t, kAxisCapacity> axes) {
  CoordinateStatus status{};
  const auto value = make_coordinate(schema, axes, status);
  assert(status == CoordinateStatus::Valid);
  return value;
}

std::uint16_t mask() { return static_cast<std::uint16_t>((UINT32_C(1) << 6U) - 1U); }

PointSourceV1 source_point(const AxisSchema& schema,
                           std::array<std::int64_t, kAxisCapacity> axes) {
  return {.coordinate = point(schema, axes), .known_axis_mask = mask()};
}

ProjectionSourceBatchV1 make_source(const AxisSchema& schema) {
  ProjectionSourceBatchV1 source{};
  constexpr auto position_knowledge =
      knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
      knowledge_bit(KnowledgeFlagV1::PositionKnown);
  source.actor_count = 2;
  source.actors[0] = {
      .source_generation = kGeneration,
      .actor_id = 10,
      .actor_type_id = 100,
      .knowledge_flags = position_knowledge,
      .collision_basis = CollisionBasisV1::None,
      .position = source_point(schema, {}),
  };
  source.actors[1] = {
      .source_generation = kGeneration,
      .actor_id = 20,
      .actor_type_id = 200,
      .knowledge_flags = position_knowledge,
      .collision_basis = CollisionBasisV1::None,
      .position = source_point(schema, {2, 0, -1, 0, 0, 3}),
  };
  source.cue_count = 1;
  source.cues[0] = {
      .source_generation = kGeneration,
      .cue_id = 30,
      .cue_type_id = 1,
      .knowledge_flags = position_knowledge,
      .severity_basis_points = 6'000,
      .position = source_point(schema, {1, 0, 0, 0, 0, 0}),
  };
  source.portal_preview_count = 1;
  source.portal_previews[0] = {
      .source_generation = kGeneration,
      .preview_id = 40,
      .seam_id = 41,
      .source_node_id = 42,
      .destination_node_id = 43,
      .topology_head = 44,
      .destination_head = 45,
      .law_head = 46,
      .expires_at_tick = 100,
      .risk_basis_points = 3'500,
      .knowledge_flags = position_knowledge |
                          knowledge_bit(KnowledgeFlagV1::TopologyKnown) |
                          knowledge_bit(KnowledgeFlagV1::DestinationKnown),
      .source = source_point(schema, {0, 1, 0, 0, 0, 0}),
      .destination = source_point(schema, {3, 1, 0, 0, 0, 0}),
  };
  return source;
}

OrderedFrame3V1 make_frame(const AxisSchema& schema) {
  return {
      .camera_id = 50,
      .camera_revision = 1,
      .axes = {{{.schema_axis = 0, .sign = 1, .axis_id = schema.axis_ids[0]},
                {.schema_axis = 1, .sign = 1, .axis_id = schema.axis_ids[1]},
                {.schema_axis = 2, .sign = 1, .axis_id = schema.axis_ids[2]}}},
  };
}

const ProjectionPayloadV1* make_payload(ProjectionFrameV1& frame) {
  const auto schema = make_schema();
  const auto source = make_source(schema);
  const auto input = ProjectionBuildInputV1{
      .schema = &schema,
      .source = &source,
      .source_generation = kGeneration,
      .simulation_tick = 77,
      .canonical_state_hash = 88,
      .selected_frame = make_frame(schema),
  };
  assert(build_projection_frame_v1(input, frame) == ProjectionStatusV1::Valid);
  const ProjectionPayloadV1* payload = nullptr;
  assert(acquire_projection_frame_v1(frame, kGeneration, payload) ==
         ProjectionStatusV1::Valid);
  return payload;
}

DeviceFormatV1 device() {
  return {.device_generation = 1,
          .sample_rate = 48'000,
          .frames = 64,
          .voice_budget = 8,
          .layout = LayoutV1::Binaural};
}

void bridge_uses_only_disclosed_projection_and_is_allocation_free() {
  ProjectionFrameV1 frame{};
  const auto* const payload = make_payload(frame);
  assert(payload != nullptr);
  RenderInputV1 input{};
  ProjectionSpatialAudioReceiptV1 receipt{};
  const auto before = allocation_count.load(std::memory_order_relaxed);
  assert(build_spatial_audio_input_from_projection_v1(*payload, 10, device(), input,
                                                       receipt) ==
         ProjectionSpatialAudioStatusV1::Ready);
  assert(before == allocation_count.load(std::memory_order_relaxed));
  assert(receipt.ready());
  assert(receipt.observation_generation == kGeneration);
  assert(receipt.submitted_source_count == 3);
  assert(receipt.portal_source_count == 1);
  assert(receipt.accessibility_cue_source_count == 1);
  assert(receipt.actor_source_count == 1);
  assert(input.listener.listener_id == 10);
  assert(input.listener.dimension == 6);
  assert(input.listener.axis_signatures[5].axis_id == 1'006);
  assert(input.sources.sources[0].kind == CueKindV1::PortalDestination);
  assert(input.sources.sources[0].accessibility_critical);
  assert(input.sources.sources[0].caption_id == 40);
  assert(input.sources.sources[0].portal_destination_signature != 0);
  assert(input.sources.sources[1].kind == CueKindV1::Weather);
  assert(!input.sources.sources[1].accessibility_critical);
  assert(input.sources.sources[1].caption_id == 30);
  assert(input.sources.sources[1].visual_cue_id == 30);
  assert(input.sources.sources[1].haptic_pattern_id == 30);
  assert(input.sources.sources[2].kind == CueKindV1::HiddenAxisThreat);
  assert(input.sources.sources[2].hidden_axis_mask ==
         static_cast<std::uint16_t>((UINT16_C(1) << 3U) | (UINT16_C(1) << 4U) |
                                    (UINT16_C(1) << 5U)));

  SpatialAudioEngineV1 engine{};
  RenderOutputV1 rendered{};
  assert(engine.render(input, {}, rendered) == RenderErrorV1::None);
  assert(rendered.semantic_cue_count == 3);
  assert(rendered.semantic_cues[0].rendered);
  assert(rendered.semantic_cues[1].caption_id == 30);
  assert(rendered.semantic_cues[2].hidden_axis_id == 1'004);
  assert(rendered.presentation_hash != 0);
}

void rejects_invalid_inputs_without_mutating_output() {
  ProjectionFrameV1 frame{};
  const auto* const payload = make_payload(frame);
  RenderInputV1 output{};
  output.observation_generation = 0xface;
  ProjectionSpatialAudioReceiptV1 receipt{};
  auto invalid_device = device();
  invalid_device.voice_budget = 0;
  assert(build_spatial_audio_input_from_projection_v1(*payload, 10, invalid_device,
                                                       output, receipt) ==
         ProjectionSpatialAudioStatusV1::InvalidDevice);
  assert(output.observation_generation == 0xface);
  assert(receipt.status == ProjectionSpatialAudioStatusV1::InvalidDevice);
  assert(build_spatial_audio_input_from_projection_v1(*payload, 999, device(),
                                                       output, receipt) ==
         ProjectionSpatialAudioStatusV1::ListenerUnavailable);
  assert(output.observation_generation == 0xface);

  // The fixed block never silently drops accessibility records. A larger
  // projection must be coalesced by a later policy seam before this adapter.
  auto too_many = *payload;
  too_many.cue_count = kMaximumSubmittedSources;
  for (std::size_t index = 0; index < too_many.cue_count; ++index) {
    too_many.cues[index] = too_many.cues[0];
    too_many.cues[index].cue_id = static_cast<std::uint64_t>(index + 1U);
  }
  assert(build_spatial_audio_input_from_projection_v1(too_many, 10, device(),
                                                       output, receipt) ==
         ProjectionSpatialAudioStatusV1::SourceCapacityExceeded);
  assert(output.observation_generation == 0xface);
}

void d4_through_d12_preserve_known_hidden_axis_identities() {
  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    std::array<std::uint64_t, kAxisCapacity> ids{};
    std::array<AxisBounds, kAxisCapacity> bounds{};
    std::array<std::int64_t, kAxisCapacity> other_axes{};
    for (std::size_t axis = 0; axis < dimension; ++axis) {
      ids[axis] = 9'000 + axis;
      bounds[axis] = {-16, 16};
      other_axes[axis] = static_cast<std::int64_t>(axis + 1U);
    }
    SchemaStatus schema_status{};
    const auto schema = make_axis_schema(dimension, 100, 200, 300, 400, 500,
                                         ids, bounds, schema_status);
    assert(schema_status == SchemaStatus::Valid);
    const auto known_mask = static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
    ProjectionSourceBatchV1 source{};
    constexpr auto position_knowledge =
        knowledge_bit(KnowledgeFlagV1::RecordDisclosed) |
        knowledge_bit(KnowledgeFlagV1::PositionKnown);
    source.actor_count = 2;
    source.actors[0] = {.source_generation = kGeneration,
                        .actor_id = 1,
                        .actor_type_id = 2,
                        .knowledge_flags = position_knowledge,
                        .collision_basis = CollisionBasisV1::None,
                        .position = {.coordinate = point(schema, {}),
                                     .known_axis_mask = known_mask}};
    source.actors[1] = {.source_generation = kGeneration,
                        .actor_id = 3,
                        .actor_type_id = 4,
                        .knowledge_flags = position_knowledge,
                        .collision_basis = CollisionBasisV1::None,
                        .position = {.coordinate = point(schema, other_axes),
                                     .known_axis_mask = known_mask}};
    const auto frame_description = OrderedFrame3V1{
        .camera_id = 600,
        .camera_revision = 1,
        .axes = {{{.schema_axis = 0, .sign = 1, .axis_id = ids[0]},
                  {.schema_axis = 1, .sign = 1, .axis_id = ids[1]},
                  {.schema_axis = 2, .sign = 1, .axis_id = ids[2]}}},
    };
    ProjectionFrameV1 frame{};
    const auto build = ProjectionBuildInputV1{.schema = &schema,
                                              .source = &source,
                                              .source_generation = kGeneration,
                                              .simulation_tick = 1,
                                              .canonical_state_hash = 2,
                                              .selected_frame = frame_description};
    assert(build_projection_frame_v1(build, frame) == ProjectionStatusV1::Valid);
    const ProjectionPayloadV1* payload = nullptr;
    assert(acquire_projection_frame_v1(frame, kGeneration, payload) ==
           ProjectionStatusV1::Valid);
    RenderInputV1 input{};
    ProjectionSpatialAudioReceiptV1 receipt{};
    assert(build_spatial_audio_input_from_projection_v1(*payload, 1, device(), input,
                                                         receipt) ==
           ProjectionSpatialAudioStatusV1::Ready);
    const auto expected_hidden = static_cast<std::uint16_t>(
        known_mask & ~((UINT16_C(1) << 0U) | (UINT16_C(1) << 1U) |
                       (UINT16_C(1) << 2U)));
    assert(input.sources.source_count == 1);
    assert(input.sources.sources[0].hidden_axis_mask == expected_hidden);
    SpatialAudioEngineV1 engine{};
    RenderOutputV1 rendered{};
    assert(engine.render(input, {}, rendered) == RenderErrorV1::None);
    assert(rendered.semantic_cues[0].hidden_axis_id == ids[3]);
  }
}

}  // namespace

[[gnu::noinline]] void* operator new(std::size_t size) { return counted_allocate(size); }
[[gnu::noinline]] void* operator new[](std::size_t size) { return counted_allocate(size); }
[[gnu::noinline]] void operator delete(void* memory) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete[](void* memory) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

int main() {
  bridge_uses_only_disclosed_projection_and_is_allocation_free();
  rejects_invalid_inputs_without_mutating_output();
  d4_through_d12_preserve_known_hidden_axis_identities();
  std::printf("spatial_audio_adapter_e1 input_bytes=%zu receipt_bytes=%zu max_sources=%zu\n",
              sizeof(RenderInputV1), sizeof(ProjectionSpatialAudioReceiptV1),
              kMaximumSubmittedSources);
  return 0;
}
