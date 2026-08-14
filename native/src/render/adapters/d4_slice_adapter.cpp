#include "render/adapters/d4_slice_adapter.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <type_traits>

#include "gameplay/climate/climate_gameplay.hpp"
#include "universe/climate/climate_manifest.hpp"

namespace latticewake::render::adapters {
namespace {

constexpr std::int64_t kPixelsPerLatticeUnit = 14;
constexpr std::int32_t kScreenCenterX =
    static_cast<std::int32_t>(kD4SliceWidth / 2U);
constexpr std::int32_t kScreenCenterY =
    static_cast<std::int32_t>(kD4SliceHeight / 2U);
constexpr std::uint64_t kRenderStreamId = UINT64_C(0x443450524f4a524e);
constexpr std::uint64_t kRenderEpoch = 1;
constexpr std::int32_t kTopologyLayer = 10;
constexpr std::int32_t kPortalLayer = 20;
constexpr std::int32_t kClimateCueLayer = 25;
constexpr std::int32_t kActorLayer = 30;

constexpr std::uint32_t kPositionKnowledge =
    projection::knowledge_bit(projection::KnowledgeFlagV1::RecordDisclosed) |
    projection::knowledge_bit(projection::KnowledgeFlagV1::PositionKnown);
constexpr std::uint32_t kTopologyKnowledge =
    kPositionKnowledge |
    projection::knowledge_bit(projection::KnowledgeFlagV1::TopologyKnown);
constexpr std::uint32_t kPortalKnowledge =
    kTopologyKnowledge |
    projection::knowledge_bit(projection::KnowledgeFlagV1::DestinationKnown) |
    projection::knowledge_bit(projection::KnowledgeFlagV1::RiskKnown);

struct WorkCandidate final {
  projection::ProjectionFrameV1 projection{};
  std::array<core::DrawRecord, kMaximumD4SliceDrawRecords> draws{};
  std::size_t draw_count{};
};

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left) return false;
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left) return false;
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] bool valid_target(const core::ImageTarget& target,
                                std::size_t& required_span) noexcept {
  required_span = 0;
  constexpr std::size_t row_bytes =
      static_cast<std::size_t>(kD4SliceWidth) * 4U;
  if (target.rgba == nullptr || target.width != kD4SliceWidth ||
      target.height != kD4SliceHeight || target.row_stride < row_bytes) {
    return false;
  }
  std::size_t preceding_rows{};
  return checked_multiply(static_cast<std::size_t>(kD4SliceHeight - 1U),
                          target.row_stride, preceding_rows) &&
         checked_add(preceding_rows, row_bytes, required_span) &&
         target.byte_length >= required_span;
}

[[nodiscard]] std::uint16_t full_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - UINT32_C(1));
}

[[nodiscard]] bool point_source(const universe::AxisSchema& schema,
                                const universe::Coordinate& coordinate,
                                projection::PointSourceV1& point) noexcept {
  if (universe::validate_coordinate(schema, coordinate) !=
      universe::CoordinateStatus::Valid) {
    return false;
  }
  std::uint8_t edge_axis_plus_one = 0;
  if (coordinate.edge_progress.edge_id != 0) {
    if (coordinate.edge_progress.edge_id != 10 &&
        coordinate.edge_progress.edge_id != 11) {
      return false;
    }
    edge_axis_plus_one = 1;
  }
  point.coordinate = coordinate;
  point.known_axis_mask = full_axis_mask(schema.dimension);
  point.edge_axis_plus_one = edge_axis_plus_one;
  return true;
}

[[nodiscard]] bool valid_climate_disclosure(
    const sim::D4ProjectionSnapshotV1& snapshot,
    const sim::D4ProjectionClimateEventV1& event) noexcept {
  namespace climate = universe::climate;
  namespace climate_gameplay = gameplay::climate;
  const auto scheduled = static_cast<std::uint8_t>(
      climate_gameplay::ClimateEventPhase::Scheduled);
  const auto active =
      static_cast<std::uint8_t>(climate_gameplay::ClimateEventPhase::Active);
  const auto advisory =
      static_cast<std::uint8_t>(climate::HazardSeverity::Advisory);
  const auto lethal = static_cast<std::uint8_t>(climate::HazardSeverity::Lethal);
  if (event.event_id == 0 || event.event_type_id == 0 || event.zone_id == 0 ||
      event.start_universe_tick >= event.end_universe_tick ||
      event.mechanical_effect_count > event.mechanical_effects.size() ||
      event.accessible_cue_count > event.accessible_cues.size() ||
      event.severity < advisory || event.severity > lethal ||
      (event.phase != scheduled && event.phase != active) ||
      (event.phase == scheduled &&
       snapshot.tick >= event.start_universe_tick) ||
      (event.phase == active &&
       (snapshot.tick < event.start_universe_tick ||
        snapshot.tick >= event.end_universe_tick))) {
    return false;
  }

  const auto first_effect =
      static_cast<std::uint8_t>(climate::WeatherEffectKind::TopologyRouteCost);
  const auto last_effect = static_cast<std::uint8_t>(
      climate::WeatherEffectKind::PopulationMigrationPressure);
  const auto first_scope =
      static_cast<std::uint8_t>(climate::EffectTargetScope::Zone);
  const auto last_scope =
      static_cast<std::uint8_t>(climate::EffectTargetScope::Boss);
  for (std::size_t index = 0; index < event.mechanical_effect_count; ++index) {
    const auto& effect = event.mechanical_effects[index];
    if (effect.kind < first_effect || effect.kind > last_effect ||
        effect.target_scope < first_scope || effect.target_scope > last_scope ||
        effect.unit_id == 0 || effect.target_id == 0) {
      return false;
    }
  }
  for (std::size_t index = 0; index < event.accessible_cue_count; ++index) {
    const auto& cue = event.accessible_cues[index];
    const auto kind = static_cast<climate::AccessibilityCueKind>(cue.kind);
    if (cue.cue_id == 0 ||
        (kind != climate::AccessibilityCueKind::Pattern &&
         kind != climate::AccessibilityCueKind::Text &&
         kind != climate::AccessibilityCueKind::Audio)) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool populate_source(
    const sim::D4ProjectionSnapshotV1& snapshot,
    std::uint64_t generation,
    projection::ProjectionSourceBatchV1& source) noexcept {
  if (snapshot.version != sim::kD4ProjectionSnapshotVersionV1 ||
      snapshot.structure_size != sizeof(sim::D4ProjectionSnapshotV1) ||
      snapshot.source_generation != generation ||
      snapshot.topology_edge_count > snapshot.topology_edges.size() ||
      snapshot.actor_count > snapshot.actors.size() ||
      snapshot.climate_event_count > snapshot.climate_events.size() ||
      universe::validate_axis_schema(snapshot.schema) !=
          universe::SchemaStatus::Valid ||
      snapshot.seam.seam_id == 0 || snapshot.seam.source_node_id == 0 ||
      snapshot.seam.destination_node_id == 0 ||
      snapshot.seam.topology_head != snapshot.topology_head ||
      snapshot.seam.law_head != snapshot.law_head) {
    return false;
  }
  source.segment_count = snapshot.topology_edge_count;
  for (std::size_t index = 0; index < source.segment_count; ++index) {
    const auto& edge = snapshot.topology_edges[index];
    if (edge.edge_id == 0 || edge.endpoint_a_node_id == 0 ||
        edge.endpoint_b_node_id == 0 ||
        edge.endpoint_a_node_id == edge.endpoint_b_node_id) {
      return false;
    }
    auto& record = source.segments[index];
    record.source_generation = generation;
    record.segment_id = edge.edge_id;
    record.endpoint_a_node_id = edge.endpoint_a_node_id;
    record.endpoint_b_node_id = edge.endpoint_b_node_id;
    record.knowledge_flags = kTopologyKnowledge;
    if (!point_source(snapshot.schema, edge.endpoint_a, record.endpoint_a) ||
        !point_source(snapshot.schema, edge.endpoint_b,
                      record.endpoint_b)) {
      return false;
    }
  }

  source.actor_count = snapshot.actor_count;
  for (std::size_t index = 0; index < source.actor_count; ++index) {
    const auto& actor = snapshot.actors[index];
    if (actor.actor_id == 0 || actor.actor_type_id == 0 ||
        actor.known_axis_mask != full_axis_mask(snapshot.schema.dimension)) {
      return false;
    }
    auto& record = source.actors[index];
    record.source_generation = generation;
    record.actor_id = actor.actor_id;
    record.actor_type_id = actor.actor_type_id;
    record.knowledge_flags = kPositionKnowledge;
    // The current observation does not publish a canonical contact group.
    // In particular, equal 3D pixels with different x4 remain non-colliding.
    record.collision_basis = projection::CollisionBasisV1::None;
    if (!point_source(snapshot.schema, actor.position, record.position)) {
      return false;
    }
  }

  if (source.actor_count == 0) return false;
  for (std::size_t event_index = 0;
       event_index < snapshot.climate_event_count; ++event_index) {
    const auto& event = snapshot.climate_events[event_index];
    if (!valid_climate_disclosure(snapshot, event)) {
      return false;
    }
    for (std::size_t cue_index = 0; cue_index < event.accessible_cue_count;
         ++cue_index) {
      if (source.cue_count == source.cues.size()) return false;
      const auto& cue = event.accessible_cues[cue_index];
      if (cue.cue_id == 0 || cue.kind == 0) return false;
      auto& record = source.cues[source.cue_count];
      record.source_generation = generation;
      // This ID is a local, fixed-order projection record identity. The
      // authored accessibility cue ID remains in the immutable snapshot.
      record.cue_id = static_cast<std::uint64_t>(source.cue_count) + 1U;
      record.cue_type_id = cue.kind;
      record.knowledge_flags = kPositionKnowledge;
      record.severity_basis_points =
          static_cast<std::uint32_t>(event.severity) * 1000U;
      if (!point_source(snapshot.schema, snapshot.actors[0].position,
                        record.position)) {
        return false;
      }
      ++source.cue_count;
    }
  }

  const auto& preview = snapshot.transition_preview;
  if (!preview.ready) return true;
  if (preview.seam_id != snapshot.seam.seam_id ||
      preview.observation_tick != snapshot.source_generation) {
    return false;
  }
  std::array<std::int64_t, universe::kAxisCapacity> destination_axes{};
  std::copy(preview.destination_axes.begin(), preview.destination_axes.end(),
            destination_axes.begin());
  universe::CoordinateStatus coordinate_status{};
  const auto destination = universe::make_coordinate(
      snapshot.schema, destination_axes, coordinate_status);
  if (coordinate_status != universe::CoordinateStatus::Valid) return false;

  source.portal_preview_count = 1;
  auto& record = source.portal_previews[0];
  record.source_generation = generation;
  record.preview_id = snapshot.seam.seam_id;
  record.seam_id = snapshot.seam.seam_id;
  record.source_node_id = snapshot.seam.source_node_id;
  record.destination_node_id = snapshot.seam.destination_node_id;
  record.topology_head = snapshot.seam.topology_head;
  record.destination_head = snapshot.seam.destination_head;
  record.law_head = snapshot.seam.law_head;
  record.expires_at_tick = preview.expires_at_tick;
  record.risk_basis_points = snapshot.seam.risk_basis_points;
  record.knowledge_flags = kPortalKnowledge;
  return point_source(snapshot.schema, snapshot.seam.source,
                      record.source) &&
         point_source(snapshot.schema, destination, record.destination);
}

[[nodiscard]] bool projected_pixel(const projection::ProjectedScalarV1& value,
                                   std::int32_t center, std::int8_t screen_sign,
                                   std::int32_t& pixel) noexcept {
  if (screen_sign != -1 && screen_sign != 1) return false;
  if (value.fraction_sign != -1 && value.fraction_sign != 0 &&
      value.fraction_sign != 1) {
    return false;
  }
  if (value.whole > std::numeric_limits<std::int64_t>::max() /
                        kPixelsPerLatticeUnit ||
      value.whole < std::numeric_limits<std::int64_t>::min() /
                        kPixelsPerLatticeUnit) {
    return false;
  }
  std::int64_t scaled = value.whole * kPixelsPerLatticeUnit;
  std::uint64_t fraction_product{};
  if (!checked_multiply(value.fraction_units,
                        static_cast<std::uint64_t>(kPixelsPerLatticeUnit),
                        fraction_product)) {
    return false;
  }
  const auto fraction_magnitude = static_cast<std::int64_t>(
      fraction_product / universe::kEdgeProgressScale);
  const std::int64_t fraction =
      value.fraction_sign == -1 ? -fraction_magnitude : fraction_magnitude;
  if ((fraction > 0 &&
       scaled > std::numeric_limits<std::int64_t>::max() - fraction) ||
      (fraction < 0 &&
       scaled < std::numeric_limits<std::int64_t>::min() - fraction)) {
    return false;
  }
  scaled += fraction;
  if (screen_sign == -1) {
    if (scaled == std::numeric_limits<std::int64_t>::min()) return false;
    scaled = -scaled;
  }
  const auto center64 = static_cast<std::int64_t>(center);
  if ((scaled > 0 &&
       center64 > std::numeric_limits<std::int64_t>::max() - scaled) ||
      (scaled < 0 &&
       center64 < std::numeric_limits<std::int64_t>::min() - scaled)) {
    return false;
  }
  const std::int64_t result = center64 + scaled;
  if (result < std::numeric_limits<std::int32_t>::min() ||
      result > std::numeric_limits<std::int32_t>::max()) {
    return false;
  }
  pixel = static_cast<std::int32_t>(result);
  return true;
}

struct ScreenPoint final {
  std::int32_t x{};
  std::int32_t y{};
};

[[nodiscard]] bool screen_point(const projection::ProjectedPointV1& point,
                                ScreenPoint& screen) noexcept {
  return projected_pixel(point.visible[0], kScreenCenterX, 1, screen.x) &&
         projected_pixel(point.visible[1], kScreenCenterY, -1, screen.y);
}

[[nodiscard]] bool append_draw(WorkCandidate& work, std::uint64_t stable_id,
                               std::int32_t layer, ScreenPoint first,
                               ScreenPoint second, std::int32_t padding,
                               core::Rgba8 color) noexcept {
  if (stable_id == 0 || work.draw_count == work.draws.size()) return false;
  const std::int64_t x0 =
      static_cast<std::int64_t>(std::min(first.x, second.x)) - padding;
  const std::int64_t y0 =
      static_cast<std::int64_t>(std::min(first.y, second.y)) - padding;
  const std::int64_t x1 =
      static_cast<std::int64_t>(std::max(first.x, second.x)) + padding + 1;
  const std::int64_t y1 =
      static_cast<std::int64_t>(std::max(first.y, second.y)) + padding + 1;
  if (x0 < std::numeric_limits<std::int32_t>::min() ||
      y0 < std::numeric_limits<std::int32_t>::min() ||
      x1 > std::numeric_limits<std::int32_t>::max() ||
      y1 > std::numeric_limits<std::int32_t>::max()) {
    return false;
  }
  work.draws[work.draw_count++] = {
      .stable_id = stable_id,
      .layer = layer,
      .kind = core::PrimitiveKind::SolidRectangle,
      .x0 = static_cast<std::int32_t>(x0),
      .y0 = static_cast<std::int32_t>(y0),
      .x1 = static_cast<std::int32_t>(x1),
      .y1 = static_cast<std::int32_t>(y1),
      .color = color,
  };
  return true;
}

[[nodiscard]] bool make_draws(const projection::ProjectionPayloadV1& payload,
                              WorkCandidate& work) noexcept {
  for (std::size_t index = 0; index < payload.segment_count; ++index) {
    ScreenPoint first{};
    ScreenPoint second{};
    if (!screen_point(payload.segments[index].endpoint_a, first) ||
        !screen_point(payload.segments[index].endpoint_b, second) ||
        !append_draw(work, payload.segments[index].segment_id, kTopologyLayer,
                     first, second, 1, core::Rgba8{70, 78, 92, 255})) {
      return false;
    }
  }
  for (std::size_t index = 0; index < payload.portal_preview_count; ++index) {
    ScreenPoint first{};
    ScreenPoint second{};
    if (!screen_point(payload.portal_previews[index].source, first) ||
        !screen_point(payload.portal_previews[index].destination, second) ||
        !append_draw(work, payload.portal_previews[index].preview_id,
                     kPortalLayer, first, second, 2,
                     core::Rgba8{36, 210, 224, 255})) {
      return false;
    }
  }
  for (std::size_t index = 0; index < payload.cue_count; ++index) {
    // The climate contract's Pattern/Text/Audio cue kinds are displayed as a
    // compact, camera-independent legend. The projected point was still
    // validated above, but the legend avoids hiding a cue behind an actor in
    // a comfort camera overlap.
    const auto& cue = payload.cues[index];
    core::Rgba8 color{};
    switch (cue.cue_type_id) {
      case 2: // AccessibilityCueKind::Pattern
        color = {74, 164, 255, 255};
        break;
      case 3: // AccessibilityCueKind::Text
        color = {242, 242, 242, 255};
        break;
      case 5: // AccessibilityCueKind::Audio
        color = {255, 146, 46, 255};
        break;
      default:
        return false;
    }
    constexpr std::int32_t kCueOriginX = 8;
    constexpr std::int32_t kCueOriginY = 8;
    constexpr std::int32_t kCueStep = 12;
    if (index > static_cast<std::size_t>(
                    (std::numeric_limits<std::int32_t>::max() - kCueOriginX) /
                    kCueStep)) {
      return false;
    }
    const auto x = kCueOriginX +
                   static_cast<std::int32_t>(index) * kCueStep;
    const ScreenPoint point{x, kCueOriginY};
    if (!append_draw(work, cue.cue_id, kClimateCueLayer, point, point, 3,
                     color)) {
      return false;
    }
  }
  for (std::size_t index = 0; index < payload.actor_count; ++index) {
    ScreenPoint point{};
    if (!screen_point(payload.actors[index].position, point)) return false;
    const bool player = payload.actors[index].actor_type_id == 1;
    const core::Rgba8 color = player ? core::Rgba8{255, 224, 56, 255}
                                     : core::Rgba8{220, 72, 196, 255};
    if (!append_draw(work, payload.actors[index].actor_id, kActorLayer,
                     point, point, 4, color)) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool same_stamp(const sim::D4ProjectionSnapshotV1& left,
                              const sim::D4ProjectionSnapshotV1& right) noexcept {
  return left.source_generation == right.source_generation &&
         left.tick == right.tick && left.canonical_hash == right.canonical_hash;
}

}  // namespace

D4SliceRenderAdapter::D4SliceRenderAdapter(core::RenderLimits limits)
    : renderer_(limits) {}

projection::OrderedFrame3V1 default_d4_slice_frame(
    std::uint64_t camera_id, std::uint64_t camera_revision) noexcept {
  projection::OrderedFrame3V1 frame{
      .camera_id = camera_id,
      .camera_revision = camera_revision,
  };
  for (std::size_t axis = 0; axis < frame.axes.size(); ++axis) {
    frame.axes[axis] = {
        .schema_axis = static_cast<std::uint8_t>(axis),
        .sign = 1,
        .axis_id = UINT64_C(1001) + static_cast<std::uint64_t>(axis),
        .origin = 0,
    };
  }
  return frame;
}

D4ProjectionPublicationReceipt build_d4_projection_frame_v1(
    const sim::Simulation& simulation,
    const projection::OrderedFrame3V1& selected_frame,
    projection::ProjectionFrameV1& output,
    core::CancellationView cancellation) noexcept {
  D4ProjectionPublicationReceipt receipt{};
  sim::D4ProjectionSnapshotV1 initial_snapshot{};
  if (!simulation.export_d4_projection_snapshot_v1(initial_snapshot)) {
    return receipt;
  }
  receipt.source_generation = initial_snapshot.source_generation;
  receipt.simulation_tick = initial_snapshot.tick;
  receipt.canonical_hash = initial_snapshot.canonical_hash;
  if (cancellation.cancelled()) {
    receipt.status = D4ProjectionPublicationStatus::Cancelled;
    return receipt;
  }

  std::unique_ptr<projection::ProjectionSourceBatchV1> source;
  try {
    source = std::make_unique<projection::ProjectionSourceBatchV1>();
  } catch (const std::bad_alloc&) {
    receipt.status = D4ProjectionPublicationStatus::AllocationFailure;
    return receipt;
  } catch (const std::length_error&) {
    receipt.status = D4ProjectionPublicationStatus::AllocationFailure;
    return receipt;
  }
  receipt.candidate_storage_bytes = sizeof(*source);
  if (!populate_source(initial_snapshot, initial_snapshot.source_generation,
                       *source)) {
    receipt.status = D4ProjectionPublicationStatus::InvalidSourceRecord;
    return receipt;
  }
  if (cancellation.cancelled()) {
    receipt.status = D4ProjectionPublicationStatus::Cancelled;
    return receipt;
  }

  sim::D4ProjectionSnapshotV1 final_snapshot{};
  if (!simulation.export_d4_projection_snapshot_v1(final_snapshot) ||
      !same_stamp(initial_snapshot, final_snapshot)) {
    receipt.status = D4ProjectionPublicationStatus::SourceChanged;
    return receipt;
  }

  const projection::ProjectionBuildInputV1 projection_input{
      .schema = &initial_snapshot.schema,
      .source = source.get(),
      .source_generation = initial_snapshot.source_generation,
      .simulation_tick = initial_snapshot.tick,
      .canonical_state_hash = initial_snapshot.canonical_hash,
      .selected_frame = selected_frame,
  };
  receipt.projection_status =
      projection::build_projection_frame_v1(projection_input, output);
  if (receipt.projection_status != projection::ProjectionStatusV1::Valid) {
    receipt.status = D4ProjectionPublicationStatus::ProjectionRejected;
    return receipt;
  }

  const projection::ProjectionPayloadV1* payload = nullptr;
  receipt.projection_status = projection::acquire_projection_frame_v1(
      output, initial_snapshot.source_generation, payload);
  if (receipt.projection_status != projection::ProjectionStatusV1::Valid ||
      payload == nullptr) {
    receipt.status = D4ProjectionPublicationStatus::ProjectionUnavailable;
    return receipt;
  }

  receipt.status = D4ProjectionPublicationStatus::Published;
  receipt.projection_hash = payload->projection_hash;
  receipt.segment_count = payload->segment_count;
  receipt.actor_count = payload->actor_count;
  receipt.climate_event_count = initial_snapshot.climate_event_count;
  for (std::size_t index = 0; index < initial_snapshot.climate_event_count;
       ++index) {
    receipt.climate_mechanical_effect_count +=
        initial_snapshot.climate_events[index].mechanical_effect_count;
  }
  receipt.climate_cue_count = payload->cue_count;
  receipt.portal_preview_count = payload->portal_preview_count;
  return receipt;
}

D4SliceRenderReceipt D4SliceRenderAdapter::render(
    const sim::Simulation& simulation,
    const projection::OrderedFrame3V1& selected_frame,
    const core::ImageTarget& target,
    core::CancellationView cancellation) noexcept {
  D4SliceRenderReceipt receipt{};
  std::size_t required_target_span{};
  if (!valid_target(target, required_target_span)) {
    receipt.status = D4SliceAdapterStatus::InvalidTarget;
    return receipt;
  }

  std::unique_ptr<WorkCandidate> work;
  try {
    work = std::make_unique<WorkCandidate>();
  } catch (const std::bad_alloc&) {
    receipt.status = D4SliceAdapterStatus::AllocationFailure;
    return receipt;
  } catch (const std::length_error&) {
    receipt.status = D4SliceAdapterStatus::AllocationFailure;
    return receipt;
  }
  const auto publication = build_d4_projection_frame_v1(
      simulation, selected_frame, work->projection, cancellation);
  receipt.projection_status = publication.projection_status;
  if (!publication.ok()) {
    switch (publication.status) {
      case D4ProjectionPublicationStatus::ProjectionSnapshotUnavailable:
        receipt.status = D4SliceAdapterStatus::ProjectionSnapshotUnavailable;
        break;
      case D4ProjectionPublicationStatus::Cancelled:
        receipt.status = D4SliceAdapterStatus::RenderRejected;
        receipt.render_error = core::CoreError::Cancelled;
        break;
      case D4ProjectionPublicationStatus::AllocationFailure:
        receipt.status = D4SliceAdapterStatus::AllocationFailure;
        break;
      case D4ProjectionPublicationStatus::InvalidSourceRecord:
        receipt.status = D4SliceAdapterStatus::InvalidSourceRecord;
        break;
      case D4ProjectionPublicationStatus::ProjectionRejected:
        receipt.status = D4SliceAdapterStatus::ProjectionRejected;
        break;
      case D4ProjectionPublicationStatus::ProjectionUnavailable:
        receipt.status = D4SliceAdapterStatus::ProjectionUnavailable;
        break;
      case D4ProjectionPublicationStatus::SourceChanged:
        receipt.status = D4SliceAdapterStatus::SourceChanged;
        receipt.render_error = core::CoreError::StaleFrame;
        break;
      case D4ProjectionPublicationStatus::Published:
        break;
    }
    return receipt;
  }
  const std::uint64_t generation = publication.source_generation;
  const projection::ProjectionPayloadV1* payload = nullptr;
  receipt.projection_status = projection::acquire_projection_frame_v1(
      work->projection, generation, payload);
  if (receipt.projection_status != projection::ProjectionStatusV1::Valid ||
      payload == nullptr) {
    receipt.status = D4SliceAdapterStatus::ProjectionUnavailable;
    return receipt;
  }
  if (!make_draws(*payload, *work)) {
    receipt.status = D4SliceAdapterStatus::DrawConversionRejected;
    return receipt;
  }

  try {
    private_rgba_.resize(kD4SliceRgbaBytes);
  } catch (const std::bad_alloc&) {
    receipt.status = D4SliceAdapterStatus::AllocationFailure;
    return receipt;
  } catch (const std::length_error&) {
    receipt.status = D4SliceAdapterStatus::AllocationFailure;
    return receipt;
  }
  const core::FrameInput frame{
      .header = {.stream_id = kRenderStreamId,
                 .epoch = kRenderEpoch,
                 .frame_id = generation,
                 .width = kD4SliceWidth,
                 .height = kD4SliceHeight,
                 .clear = core::Rgba8{8, 10, 18, 255}},
      .records = std::span(work->draws).first(work->draw_count),
  };
  const core::ImageTarget private_target{
      .rgba = private_rgba_.data(),
      .byte_length = private_rgba_.size(),
      .row_stride = static_cast<std::size_t>(kD4SliceWidth) * 4U,
      .width = kD4SliceWidth,
      .height = kD4SliceHeight,
  };
  const auto rendered = renderer_.render(frame, private_target, cancellation);
  receipt.render_error = rendered.error;
  if (!rendered.ok()) {
    receipt.status = D4SliceAdapterStatus::RenderRejected;
    return receipt;
  }

  sim::D4ProjectionSnapshotV1 final_snapshot{};
  if (!simulation.export_d4_projection_snapshot_v1(final_snapshot) ||
      final_snapshot.source_generation != publication.source_generation ||
      final_snapshot.tick != publication.simulation_tick ||
      final_snapshot.canonical_hash != publication.canonical_hash) {
    receipt.status = D4SliceAdapterStatus::SourceChanged;
    receipt.render_error = core::CoreError::StaleFrame;
    return receipt;
  }

  constexpr std::size_t row_bytes =
      static_cast<std::size_t>(kD4SliceWidth) * 4U;
  for (std::size_t row = 0; row < kD4SliceHeight; ++row) {
    std::memcpy(target.rgba + row * target.row_stride,
                private_rgba_.data() + row * row_bytes, row_bytes);
  }

  receipt.status = D4SliceAdapterStatus::Rendered;
  receipt.source_generation = generation;
  receipt.simulation_tick = payload->simulation_tick;
  receipt.canonical_hash = payload->canonical_state_hash;
  receipt.projection_hash = payload->projection_hash;
  receipt.rgba_hash = rendered.stats.rgba_hash;
  receipt.segment_count = payload->segment_count;
  receipt.actor_count = payload->actor_count;
  receipt.climate_cue_count = payload->cue_count;
  receipt.portal_preview_count = payload->portal_preview_count;
  receipt.draw_record_count = work->draw_count;
  std::copy_n(work->draws.begin(), work->draw_count,
              receipt.draw_records.begin());
  for (std::size_t index = 0; index < payload->actor_count; ++index) {
    receipt.actor_hidden_signatures[index] =
        payload->actors[index].position.known_hidden_signature;
    receipt.actor_known_hidden_axis_masks[index] =
        payload->actors[index].position.known_hidden_axis_mask;
    receipt.actor_collision_bases[index] = payload->actors[index].collision_basis;
  }
  if (payload->portal_preview_count != 0) {
    const auto& portal = payload->portal_previews[0];
    receipt.portal_preview_id = portal.preview_id;
    receipt.portal_destination_head = portal.destination_head;
    receipt.portal_law_head = portal.law_head;
    receipt.portal_expires_at_tick = portal.expires_at_tick;
  }
  return receipt;
}

}  // namespace latticewake::render::adapters
