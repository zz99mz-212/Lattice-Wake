#include "audio/runtime/spatial_audio_adapter.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::audio::runtime {
namespace {

using spatial::CueKindV1;
using spatial::DeviceFormatV1;
using spatial::ListenerRecordV1;
using spatial::RenderInputV1;
using spatial::SourceRecordV1;

constexpr std::uint16_t full_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - UINT32_C(1));
}

[[nodiscard]] bool valid_device(const DeviceFormatV1& device) noexcept {
  return device.device_generation != 0 &&
         device.sample_rate >= spatial::kMinimumSampleRate &&
         device.sample_rate <= spatial::kMaximumSampleRate && device.frames != 0 &&
         device.frames <= spatial::kMaximumFramesPerBlock &&
         device.voice_budget != 0 &&
         device.voice_budget <= spatial::kMaximumRenderedVoices &&
         spatial::channel_count(device.layout) != 0;
}

[[nodiscard]] bool valid_payload(const projection::ProjectionPayloadV1& value) noexcept {
  if (value.version != projection::kProjectionFrameVersionV1 ||
      value.structure_size != sizeof(projection::ProjectionPayloadV1) ||
      value.source_generation == 0 || value.canonical_state_hash == 0 ||
      universe::validate_axis_schema(value.schema) != universe::SchemaStatus::Valid ||
      value.selected_frame.camera_id == 0 || value.selected_frame.camera_revision == 0 ||
      value.actor_count > value.actors.size() || value.cue_count > value.cues.size() ||
      value.portal_preview_count > value.portal_previews.size()) {
    return false;
  }
  std::uint16_t selected_mask = 0;
  for (const auto& selected : value.selected_frame.axes) {
    if (selected.schema_axis >= value.schema.dimension ||
        (selected.sign != -1 && selected.sign != 1) || selected.axis_id == 0 ||
        selected.axis_id != value.schema.axis_ids[selected.schema_axis] ||
        (selected_mask & (UINT16_C(1) << selected.schema_axis)) != 0) {
      return false;
    }
    selected_mask |= static_cast<std::uint16_t>(UINT16_C(1) << selected.schema_axis);
  }
  return selected_mask != 0;
}

[[nodiscard]] bool valid_point(const projection::ProjectedPointV1& point,
                               const universe::AxisSchema& schema) noexcept {
  const auto dimension_mask = full_mask(schema.dimension);
  if ((point.known_axis_mask & ~dimension_mask) != 0 ||
      (point.hidden_axis_mask & ~dimension_mask) != 0 ||
      (point.known_hidden_axis_mask & ~dimension_mask) != 0 ||
      (point.known_hidden_axis_mask & ~point.hidden_axis_mask) != 0 ||
      (point.known_hidden_axis_mask & ~point.known_axis_mask) != 0) {
    return false;
  }
  for (std::size_t axis = schema.dimension; axis < universe::kAxisCapacity; ++axis) {
    if (point.disclosed_axes[axis] != 0) return false;
  }
  return true;
}

[[nodiscard]] std::int32_t coordinate_q16(std::int64_t coordinate) noexcept {
  constexpr auto high = static_cast<std::int64_t>(
      std::numeric_limits<std::int32_t>::max() / INT64_C(65536));
  constexpr auto low = static_cast<std::int64_t>(
      std::numeric_limits<std::int32_t>::min() / INT64_C(65536));
  if (coordinate >= high) return std::numeric_limits<std::int32_t>::max();
  if (coordinate <= low) return std::numeric_limits<std::int32_t>::min();
  return static_cast<std::int32_t>(coordinate * INT64_C(65536));
}

void fill_position(const projection::ProjectedPointV1& point,
                   const universe::AxisSchema& schema,
                   std::array<std::int32_t, spatial::kMaximumSpatialAxes>& output) noexcept {
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    if ((point.known_axis_mask & (UINT16_C(1) << axis)) != 0) {
      output[axis] = coordinate_q16(point.disclosed_axes[axis]);
    }
  }
}

void fill_axis_signatures(const universe::AxisSchema& schema,
                          ListenerRecordV1& listener) noexcept {
  for (std::size_t axis = 0; axis < schema.dimension; ++axis) {
    const auto identity = schema.axis_ids[axis];
    listener.axis_signatures[axis] = {
        .axis_id = identity,
        .tone_millihz = static_cast<std::uint32_t>(
            20'000U + (identity % UINT64_C(23'980'001))),
        .interval_millicents = static_cast<std::uint16_t>(identity % 1'201U),
        .haptic_period_ms = static_cast<std::uint16_t>(20U + (identity % 3'981U)),
    };
  }
}

void fill_samples(SourceRecordV1& source, std::uint16_t frames) noexcept {
  const auto period = static_cast<std::size_t>(2U + (source.source_id % 11U));
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto phase = frame % period;
    source.mono_samples[frame] = phase == 0 ? 0.65F : (phase == 1 ? -0.20F : 0.0F);
  }
}

void fill_common(SourceRecordV1& source, std::uint64_t generation,
                 std::uint64_t source_id, CueKindV1 kind, std::uint8_t priority,
                 const projection::ProjectedPointV1& position,
                 const universe::AxisSchema& schema, const DeviceFormatV1& device) noexcept {
  source.observation_generation = generation;
  source.source_id = source_id;
  source.event_sequence = generation;
  source.kind = kind;
  source.priority = priority;
  source.known_axis_mask = position.known_axis_mask;
  // `hidden_axis_mask` names axes outside the 3D view, while only
  // `known_hidden_axis_mask` is safe to disclose to the audio route.
  source.hidden_axis_mask = position.known_hidden_axis_mask;
  source.direct_gain_q15 = 24'576U;
  source.frame_count = device.frames;
  fill_position(position, schema, source.position_q16);
  fill_samples(source, device.frames);
}

[[nodiscard]] std::uint64_t portal_signature(
    const projection::ProjectedPortalPreviewV1& portal) noexcept {
  std::uint64_t result = UINT64_C(14695981039346656037);
  const std::array<std::uint64_t, 5> fields = {
      portal.seam_id, portal.destination_node_id, portal.topology_head,
      portal.destination_head, portal.law_head};
  for (const auto value : fields) {
    result ^= value;
    result *= UINT64_C(1099511628211);
  }
  return result == 0 ? 1 : result;
}

[[nodiscard]] ProjectionSpatialAudioStatusV1 append_portals(
    const projection::ProjectionPayloadV1& payload, const DeviceFormatV1& device,
    RenderInputV1& candidate, ProjectionSpatialAudioReceiptV1& receipt) noexcept {
  for (std::size_t index = 0; index < payload.portal_preview_count; ++index) {
    if (candidate.sources.source_count == candidate.sources.sources.size()) {
      return ProjectionSpatialAudioStatusV1::SourceCapacityExceeded;
    }
    const auto& portal = payload.portal_previews[index];
    if (portal.preview_id == 0 || portal.seam_id == 0 ||
        portal.destination_node_id == 0 || !valid_point(portal.source, payload.schema) ||
        !valid_point(portal.destination, payload.schema)) {
      return ProjectionSpatialAudioStatusV1::InvalidDisclosedRecord;
    }
    auto& source = candidate.sources.sources[candidate.sources.source_count++];
    fill_common(source, payload.source_generation, portal.preview_id,
                CueKindV1::PortalDestination, UINT8_MAX, portal.source,
                payload.schema, device);
    source.accessibility_critical = true;
    source.caption_id = portal.preview_id;
    source.visual_cue_id = portal.preview_id;
    source.haptic_pattern_id = portal.seam_id;
    source.portal_destination_signature = portal_signature(portal);
    source.portal_wet_basis_points = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(portal.risk_basis_points, 10'000U));
    ++receipt.portal_source_count;
    ++receipt.source_record_writes;
  }
  return ProjectionSpatialAudioStatusV1::Ready;
}

[[nodiscard]] ProjectionSpatialAudioStatusV1 append_cues(
    const projection::ProjectionPayloadV1& payload, const DeviceFormatV1& device,
    RenderInputV1& candidate, ProjectionSpatialAudioReceiptV1& receipt) noexcept {
  for (std::size_t index = 0; index < payload.cue_count; ++index) {
    if (candidate.sources.source_count == candidate.sources.sources.size()) {
      return ProjectionSpatialAudioStatusV1::SourceCapacityExceeded;
    }
    const auto& cue = payload.cues[index];
    if (cue.cue_id == 0 || cue.cue_type_id == 0 ||
        cue.severity_basis_points > 10'000U || !valid_point(cue.position, payload.schema)) {
      return ProjectionSpatialAudioStatusV1::InvalidDisclosedRecord;
    }
    auto& source = candidate.sources.sources[candidate.sources.source_count++];
    fill_common(source, payload.source_generation, cue.cue_id, CueKindV1::Weather,
                UINT8_MAX - 1U, cue.position, payload.schema, device);
    // Cues always carry caption/visual/haptic equivalents. They remain
    // stealable voices so a legal D4 climate maximum (32 cues plus a portal)
    // does not exceed the scalar engine's 32-voice hardware budget.
    source.accessibility_critical = false;
    source.caption_id = cue.cue_id;
    source.visual_cue_id = cue.cue_id;
    source.haptic_pattern_id = cue.cue_id;
    source.weather_absorption_basis_points = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(cue.severity_basis_points, 10'000U));
    ++receipt.accessibility_cue_source_count;
    ++receipt.source_record_writes;
  }
  return ProjectionSpatialAudioStatusV1::Ready;
}

[[nodiscard]] ProjectionSpatialAudioStatusV1 append_actors(
    const projection::ProjectionPayloadV1& payload, std::uint64_t listener_actor_id,
    const DeviceFormatV1& device, RenderInputV1& candidate,
    ProjectionSpatialAudioReceiptV1& receipt) noexcept {
  for (std::size_t index = 0; index < payload.actor_count; ++index) {
    const auto& actor = payload.actors[index];
    if (actor.actor_id == 0 || actor.actor_type_id == 0 ||
        !valid_point(actor.position, payload.schema)) {
      return ProjectionSpatialAudioStatusV1::InvalidDisclosedRecord;
    }
    if (actor.actor_id == listener_actor_id) continue;
    if (candidate.sources.source_count == candidate.sources.sources.size()) {
      // Ambient actors are non-critical. They remain in the projection/UI and
      // this bounded audio block omits them only after all critical records.
      continue;
    }
    auto& source = candidate.sources.sources[candidate.sources.source_count++];
    const auto kind = actor.position.known_hidden_axis_mask == 0
                          ? CueKindV1::World
                          : CueKindV1::HiddenAxisThreat;
    fill_common(source, payload.source_generation, actor.actor_id, kind, 32U,
                actor.position, payload.schema, device);
    ++receipt.actor_source_count;
    ++receipt.source_record_writes;
  }
  return ProjectionSpatialAudioStatusV1::Ready;
}

}  // namespace

ProjectionSpatialAudioStatusV1 build_spatial_audio_input_from_projection_v1(
    const projection::ProjectionPayloadV1& payload,
    std::uint64_t listener_actor_id, const DeviceFormatV1& device,
    RenderInputV1& output, ProjectionSpatialAudioReceiptV1& receipt) noexcept {
  ProjectionSpatialAudioReceiptV1 candidate_receipt{};
  candidate_receipt.observation_generation = payload.source_generation;
  candidate_receipt.listener_actor_id = listener_actor_id;
  if (!valid_payload(payload)) {
    receipt = candidate_receipt;
    receipt.status = ProjectionSpatialAudioStatusV1::InvalidProjection;
    return receipt.status;
  }
  if (!valid_device(device)) {
    receipt = candidate_receipt;
    receipt.status = ProjectionSpatialAudioStatusV1::InvalidDevice;
    return receipt.status;
  }

  const auto listener = std::find_if(
      payload.actors.begin(), payload.actors.begin() + payload.actor_count,
      [listener_actor_id](const auto& actor) { return actor.actor_id == listener_actor_id; });
  if (listener_actor_id == 0 || listener == payload.actors.begin() + payload.actor_count ||
      !valid_point(listener->position, payload.schema)) {
    receipt = candidate_receipt;
    receipt.status = ProjectionSpatialAudioStatusV1::ListenerUnavailable;
    return receipt.status;
  }

  RenderInputV1 candidate{};
  candidate.observation_generation = payload.source_generation;
  candidate.device = device;
  candidate.listener.observation_generation = payload.source_generation;
  candidate.listener.listener_id = listener_actor_id;
  candidate.listener.schema_id = payload.schema.schema_digest;
  candidate.listener.dimension = payload.schema.dimension;
  candidate.listener.known_axis_mask = listener->position.known_axis_mask;
  for (std::size_t visible = 0; visible < projection::kProjectionAxisCount; ++visible) {
    candidate.listener.visible_axis[visible] = payload.selected_frame.axes[visible].schema_axis;
    candidate.listener.visible_sign[visible] = payload.selected_frame.axes[visible].sign;
    if ((listener->position.known_axis_mask &
         (UINT16_C(1) << candidate.listener.visible_axis[visible])) == 0) {
      receipt = candidate_receipt;
      receipt.status = ProjectionSpatialAudioStatusV1::InvalidDisclosedRecord;
      return receipt.status;
    }
  }
  fill_position(listener->position, payload.schema, candidate.listener.position_q16);
  fill_axis_signatures(payload.schema, candidate.listener);

  auto status = append_portals(payload, device, candidate, candidate_receipt);
  if (status == ProjectionSpatialAudioStatusV1::Ready) {
    status = append_cues(payload, device, candidate, candidate_receipt);
  }
  if (status == ProjectionSpatialAudioStatusV1::Ready) {
    status = append_actors(payload, listener_actor_id, device, candidate,
                           candidate_receipt);
  }
  candidate_receipt.status = status;
  candidate_receipt.submitted_source_count =
      static_cast<std::uint8_t>(candidate.sources.source_count);
  if (status != ProjectionSpatialAudioStatusV1::Ready) {
    receipt = candidate_receipt;
    return status;
  }
  output = candidate;
  receipt = candidate_receipt;
  return ProjectionSpatialAudioStatusV1::Ready;
}

}  // namespace latticewake::audio::runtime
