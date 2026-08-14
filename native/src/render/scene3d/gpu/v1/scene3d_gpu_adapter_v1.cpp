#include "render/scene3d/gpu/v1/scene3d_gpu_adapter_v1.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <type_traits>
#include <utility>

namespace latticewake::render::scene3d::gpu::v1 {
namespace {

using BackendError = backends::vulkan::v1::BackendErrorV1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kDigestDomain = UINT64_C(0x4c57534333444731);
constexpr std::uint32_t kDigestVersion = 1U;
constexpr std::size_t kMaximumGraphPasses = 64U;
constexpr std::size_t kMaximumGraphResources = 128U;
constexpr std::size_t kMaximumGraphBarriers = 1024U;
constexpr std::size_t kMaximumGraphUses = 1024U;

[[nodiscard]] bool accessibility_tier(ResolutionTier tier) noexcept {
  return tier == ResolutionTier::Accessibility;
}

[[nodiscard]] bool reduced_tier(ResolutionTier tier) noexcept {
  return tier == ResolutionTier::Performance || accessibility_tier(tier);
}

void hash_byte(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  if constexpr (std::is_same_v<Raw, bool>) {
    hash_byte(hash, value ? 1U : 0U);
  } else {
    using Unsigned = std::make_unsigned_t<Raw>;
    std::uint64_t bits =
        static_cast<std::uint64_t>(static_cast<Unsigned>(value));
    for (std::size_t byte = 0U; byte < sizeof(Raw); ++byte) {
      hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
      bits >>= 8U;
    }
  }
}

void begin_digest(std::uint64_t& hash, std::uint32_t kind) noexcept {
  hash = kFnvOffset;
  hash_integer(hash, kDigestDomain);
  hash_integer(hash, kDigestVersion);
  hash_integer(hash, kind);
}

[[nodiscard]] bool camera_valid(const Camera3d& value) noexcept {
  return value.field_of_view_degrees >= 55U &&
         value.field_of_view_degrees <= 90U && value.near_plane_units >= 1U &&
         value.near_plane_units <= 8U && value.far_plane_units >= 16U &&
         value.far_plane_units <= 256U &&
         value.far_plane_units > value.near_plane_units &&
         value.orthographic_span_units >= 16U &&
         value.orthographic_span_units <= 96U &&
         (value.projection == CameraProjection::Orthographic ||
          value.projection == CameraProjection::Perspective) &&
         (value.view == CameraView::ForwardComfort ||
          value.view == CameraView::IsometricComfort);
}

[[nodiscard]] bool dimensions_match(const core::ScenePacketV1& packet,
                                    ResolutionTier tier) noexcept {
  const Resolution resolution = resolution_for(tier);
  return resolution.width != 0U && packet.header().width == resolution.width &&
         packet.header().height == resolution.height;
}

void hash_scalar(std::uint64_t& hash,
                 const projection::ProjectedScalarV1& value) noexcept {
  hash_integer(hash, value.whole);
  hash_integer(hash, value.fraction_units);
  hash_integer(hash, value.fraction_sign);
}

void hash_point(std::uint64_t& hash,
                const projection::ProjectedPointV1& value) noexcept {
  for (const auto& scalar : value.visible) hash_scalar(hash, scalar);
  for (const std::int64_t axis : value.disclosed_axes) hash_integer(hash, axis);
  hash_integer(hash, value.known_axis_mask);
  hash_integer(hash, value.hidden_axis_mask);
  hash_integer(hash, value.known_hidden_axis_mask);
  hash_integer(hash, value.edge_axis_plus_one);
  hash_integer(hash, value.source_edge_id);
  hash_integer(hash, value.source_edge_units);
  hash_integer(hash, value.known_hidden_signature);
}

void hash_segment(std::uint64_t& hash,
                  const projection::ProjectedSegmentV1& value) noexcept {
  hash_integer(hash, value.segment_id);
  hash_integer(hash, value.endpoint_a_node_id);
  hash_integer(hash, value.endpoint_b_node_id);
  hash_integer(hash, value.knowledge_flags);
  hash_point(hash, value.endpoint_a);
  hash_point(hash, value.endpoint_b);
}

void hash_actor(std::uint64_t& hash,
                const projection::ProjectedActorV1& value) noexcept {
  hash_integer(hash, value.actor_id);
  hash_integer(hash, value.actor_type_id);
  hash_integer(hash, value.canonical_collision_group_id);
  hash_integer(hash, value.knowledge_flags);
  hash_integer(hash, static_cast<std::uint8_t>(value.collision_basis));
  hash_point(hash, value.position);
}

void hash_cue(std::uint64_t& hash,
              const projection::ProjectedCueV1& value) noexcept {
  hash_integer(hash, value.cue_id);
  hash_integer(hash, value.cue_type_id);
  hash_integer(hash, value.knowledge_flags);
  hash_integer(hash, value.severity_basis_points);
  hash_point(hash, value.position);
}

void hash_portal(std::uint64_t& hash,
                 const projection::ProjectedPortalPreviewV1& value) noexcept {
  hash_integer(hash, value.preview_id);
  hash_integer(hash, value.seam_id);
  hash_integer(hash, value.source_node_id);
  hash_integer(hash, value.destination_node_id);
  hash_integer(hash, value.topology_head);
  hash_integer(hash, value.destination_head);
  hash_integer(hash, value.law_head);
  hash_integer(hash, value.expires_at_tick);
  hash_integer(hash, value.risk_basis_points);
  hash_integer(hash, value.knowledge_flags);
  hash_point(hash, value.source);
  hash_point(hash, value.destination);
}

[[nodiscard]] bool projection_counts_valid(const Scene3dFrameV1& value) noexcept {
  return value.segment_count <= projection::kMaximumProjectionSegments &&
         value.actor_count <= projection::kMaximumProjectionActors &&
         value.cue_count <= projection::kMaximumProjectionCues &&
         value.portal_preview_count <= projection::kMaximumPortalPreviews;
}

void hash_camera_frame(std::uint64_t& hash,
                       const projection::OrderedFrame3V1& value) noexcept {
  hash_integer(hash, value.camera_id);
  hash_integer(hash, value.camera_revision);
  for (const auto& axis : value.axes) {
    hash_integer(hash, axis.schema_axis);
    hash_integer(hash, axis.sign);
    hash_integer(hash, axis.axis_id);
    hash_integer(hash, axis.origin);
  }
}

[[nodiscard]] bool packet_header_bounded(
    const core::ScenePacketHeaderV1& header) noexcept {
  return header.schema_version == core::kScenePacketSchemaV1 &&
         header.structure_size == sizeof(core::ScenePacketHeaderV1) &&
         header.source_generation != 0U && header.canonical_state_hash != 0U &&
         header.projection_hash != 0U && header.packet_hash != 0U &&
         header.record_count <= core::kMaximumScenePacketRecordsV1 &&
         header.accessibility_mode <= 1U;
}

[[nodiscard]] bool graph_sizes_bounded(
    const core::ExecutableGraphV2& graph) noexcept {
  if (graph.schedule.size() > kMaximumGraphPasses ||
      graph.lifetimes.size() > kMaximumGraphResources ||
      graph.barriers.size() > kMaximumGraphBarriers) {
    return false;
  }
  // ExecutableGraphV2 has already erased pass uses.  Counting barriers and
  // lifetimes here still bounds digest work if a malformed producer presents
  // a pathological vector-backed object.
  if (graph.barriers.size() > kMaximumGraphUses ||
      graph.lifetimes.size() > kMaximumGraphUses) {
    return false;
  }
  return true;
}

[[nodiscard]] bool checked_add(std::size_t left, std::size_t right,
                               std::size_t& result) noexcept {
  if (right > std::numeric_limits<std::size_t>::max() - left) return false;
  result = left + right;
  return true;
}

[[nodiscard]] bool checked_multiply(std::size_t left, std::size_t right,
                                    std::size_t& result) noexcept {
  if (left != 0U && right > std::numeric_limits<std::size_t>::max() / left)
    return false;
  result = left * right;
  return true;
}

}  // namespace

std::uint64_t projection_digest_v1(
    const Scene3dFrameV1& projection) noexcept {
  if (projection.source_generation == 0U ||
      projection.canonical_state_hash == 0U ||
      projection.projection_hash == 0U || !projection_counts_valid(projection) ||
      projection.selected_frame.camera_id == 0U ||
      projection.selected_frame.camera_revision == 0U) {
    return 0U;
  }
  std::uint64_t hash{};
  begin_digest(hash, 1U);
  hash_integer(hash, projection.source_generation);
  hash_integer(hash, projection.simulation_tick);
  hash_integer(hash, projection.canonical_state_hash);
  hash_integer(hash, projection.projection_hash);
  hash_camera_frame(hash, projection.selected_frame);
  hash_integer(hash, static_cast<std::uint64_t>(projection.segment_count));
  hash_integer(hash, static_cast<std::uint64_t>(projection.actor_count));
  hash_integer(hash, static_cast<std::uint64_t>(projection.cue_count));
  hash_integer(hash,
               static_cast<std::uint64_t>(projection.portal_preview_count));
  for (std::size_t index = 0U; index < projection.segment_count; ++index)
    hash_segment(hash, projection.segments[index]);
  for (std::size_t index = 0U; index < projection.actor_count; ++index)
    hash_actor(hash, projection.actors[index]);
  for (std::size_t index = 0U; index < projection.cue_count; ++index)
    hash_cue(hash, projection.cues[index]);
  for (std::size_t index = 0U; index < projection.portal_preview_count;
       ++index)
    hash_portal(hash, projection.portal_previews[index]);
  return hash == 0U ? UINT64_C(1) : hash;
}

std::uint64_t packet_digest_v1(const core::ScenePacketV1& packet) noexcept {
  const auto& header = packet.header();
  if (!packet_header_bounded(header)) return 0U;
  std::uint64_t hash{};
  begin_digest(hash, 2U);
  hash_integer(hash, header.schema_version);
  hash_integer(hash, header.structure_size);
  hash_integer(hash, header.source_generation);
  hash_integer(hash, header.simulation_tick);
  hash_integer(hash, header.canonical_state_hash);
  hash_integer(hash, header.projection_hash);
  hash_integer(hash, header.packet_hash);
  hash_integer(hash, header.camera_id);
  hash_integer(hash, header.camera_revision);
  hash_integer(hash, header.width);
  hash_integer(hash, header.height);
  hash_integer(hash, header.record_count);
  hash_integer(hash, header.accessibility_mode);
  const auto records = packet.records();
  if (records.size() != header.record_count) return 0U;
  for (const auto& record : records) {
    hash_integer(hash, record.stable_id);
    hash_integer(hash, record.descriptor_digest);
    hash_integer(hash, static_cast<std::uint32_t>(record.semantic));
    hash_integer(hash, record.accessibility_pattern_id);
    hash_integer(hash, static_cast<std::uint32_t>(record.primitive));
    hash_integer(hash, record.rgba);
    hash_integer(hash, record.x0);
    hash_integer(hash, record.y0);
    hash_integer(hash, record.x1);
    hash_integer(hash, record.y1);
    hash_integer(hash, record.depth0);
    hash_integer(hash, record.depth1);
    hash_integer(hash, record.radius);
    hash_integer(hash, record.flags);
  }
  return hash == 0U ? UINT64_C(1) : hash;
}

std::uint64_t executable_graph_digest_v1(
    const core::ExecutableGraphV2& graph) noexcept {
  if (!graph_sizes_bounded(graph)) return 0U;
  std::uint64_t hash{};
  begin_digest(hash, 3U);
  hash_integer(hash, static_cast<std::uint64_t>(graph.declared_bytes));
  hash_integer(hash, static_cast<std::uint64_t>(graph.transient_peak_bytes));
  hash_integer(hash, graph.plan_hash);
  hash_integer(hash, static_cast<std::uint64_t>(graph.schedule.size()));
  for (const auto pass : graph.schedule) hash_integer(hash, pass);
  hash_integer(hash, static_cast<std::uint64_t>(graph.lifetimes.size()));
  for (const auto& lifetime : graph.lifetimes) {
    hash_integer(hash, lifetime.resource);
    hash_integer(hash, lifetime.first_schedule_index);
    hash_integer(hash, lifetime.last_schedule_index);
    hash_integer(hash, lifetime.alias_slot);
  }
  hash_integer(hash, static_cast<std::uint64_t>(graph.barriers.size()));
  for (const auto& barrier : graph.barriers) {
    hash_integer(hash, barrier.resource);
    hash_integer(hash, barrier.before_pass);
    hash_integer(hash, barrier.after_pass);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.source_queue));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.destination_queue));
    hash_integer(hash, barrier.source_stages);
    hash_integer(hash, barrier.destination_stages);
    hash_integer(hash, barrier.source_access);
    hash_integer(hash, barrier.destination_access);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.old_layout));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.new_layout));
    hash_integer(hash, barrier.queue_ownership_transfer);
  }
  return hash == 0U ? UINT64_C(1) : hash;
}

std::uint64_t camera_digest_v1(const Camera3d& camera) noexcept {
  if (!camera_valid(camera)) return 0U;
  std::uint64_t hash{};
  begin_digest(hash, 4U);
  hash_integer(hash, static_cast<std::uint8_t>(camera.projection));
  hash_integer(hash, static_cast<std::uint8_t>(camera.view));
  hash_integer(hash, camera.field_of_view_degrees);
  hash_integer(hash, camera.near_plane_units);
  hash_integer(hash, camera.far_plane_units);
  hash_integer(hash, camera.orthographic_span_units);
  return hash == 0U ? UINT64_C(1) : hash;
}

[[nodiscard]] FallbackReasonV1 fallback_reason_for_adapter_error(
    AdapterErrorV1 error) noexcept {
  switch (error) {
    case AdapterErrorV1::None:
      return FallbackReasonV1::None;
    case AdapterErrorV1::InvalidSubmission:
      return FallbackReasonV1::InvalidSubmission;
    case AdapterErrorV1::PacketProjectionMismatch:
      return FallbackReasonV1::PacketProjectionMismatch;
    case AdapterErrorV1::CameraBindingMismatch:
      return FallbackReasonV1::CameraBindingMismatch;
    case AdapterErrorV1::GraphBindingMismatch:
      return FallbackReasonV1::GraphBindingMismatch;
    case AdapterErrorV1::UnsupportedGraph:
      return FallbackReasonV1::UnsupportedGraph;
    case AdapterErrorV1::PublicGrammarParityUnavailable:
      return FallbackReasonV1::PublicGrammarParityUnavailable;
    case AdapterErrorV1::MissingCpuFallbackTarget:
      return FallbackReasonV1::MissingCpuFallbackTarget;
    case AdapterErrorV1::GpuImageUnavailable:
      return FallbackReasonV1::GpuImageUnavailable;
    case AdapterErrorV1::CpuFallbackRejected:
      return FallbackReasonV1::AcceleratorFailure;
  }
  return FallbackReasonV1::AcceleratorFailure;
}

[[nodiscard]] AdapterErrorV1 submission_error(
    const PreparedFrameV1& frame) noexcept {
  if (frame.projection == nullptr || frame.packet == nullptr ||
      frame.graph == nullptr || frame.frame_id == 0U) {
    return AdapterErrorV1::InvalidSubmission;
  }
  if (!dimensions_match(*frame.packet, frame.tier)) {
    return AdapterErrorV1::PacketProjectionMismatch;
  }
  if (!camera_valid(frame.camera) || frame.camera_digest == 0U ||
      frame.camera_digest != camera_digest_v1(frame.camera)) {
    return AdapterErrorV1::CameraBindingMismatch;
  }
  if (frame.projection_digest == 0U ||
      frame.projection_digest != projection_digest_v1(*frame.projection) ||
      frame.packet_digest == 0U ||
      frame.packet_digest != packet_digest_v1(*frame.packet)) {
    return AdapterErrorV1::PacketProjectionMismatch;
  }
  if (frame.graph_digest == 0U ||
      frame.graph_digest != executable_graph_digest_v1(*frame.graph)) {
    return AdapterErrorV1::GraphBindingMismatch;
  }
  const Scene3dFrameV1& projection = *frame.projection;
  const core::ScenePacketHeaderV1& packet = frame.packet->header();
  if (projection.source_generation != packet.source_generation ||
      projection.simulation_tick != packet.simulation_tick ||
      projection.canonical_state_hash != packet.canonical_state_hash ||
      projection.projection_hash != packet.projection_hash ||
      projection.selected_frame.camera_id != packet.camera_id ||
      projection.selected_frame.camera_revision != packet.camera_revision ||
      packet.accessibility_mode !=
          (accessibility_tier(frame.tier) ? 1U : 0U)) {
    return AdapterErrorV1::PacketProjectionMismatch;
  }
  return AdapterErrorV1::None;
}

bool executable_graph_is_represented_v1(
    const core::ScenePacketV1& packet,
    const core::ExecutableGraphV2& graph) noexcept {
  if (packet_digest_v1(packet) == 0U ||
      executable_graph_digest_v1(graph) == 0U ||
      backends::vulkan::v1::validate_workload_v1(packet, graph).error !=
          BackendError::None) {
    return false;
  }
  if (graph.schedule.size() != 1U || graph.schedule[0] != 0U ||
      graph.lifetimes.size() != 2U || !graph.barriers.empty() ||
      graph.transient_peak_bytes != 0U) {
    return false;
  }
  std::size_t image_pixels{};
  std::size_t image_bytes{};
  if (!checked_multiply(static_cast<std::size_t>(packet.header().width),
                        static_cast<std::size_t>(packet.header().height),
                        image_pixels) ||
      !checked_multiply(image_pixels, sizeof(std::uint32_t), image_bytes)) {
    return false;
  }
  constexpr std::size_t input_bytes =
      core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1);
  std::size_t represented_bytes{};
  if (!checked_add(input_bytes, image_bytes, represented_bytes) ||
      graph.declared_bytes != represented_bytes) {
    return false;
  }
  const auto& input = graph.lifetimes[0];
  const auto& output = graph.lifetimes[1];
  return input.resource == 0U && output.resource == 1U &&
         input.first_schedule_index == 0U && input.last_schedule_index == 0U &&
         output.first_schedule_index == 0U &&
         output.last_schedule_index == 0U &&
         input.alias_slot == UINT32_MAX && output.alias_slot == UINT32_MAX;
}

FallbackReasonV1 fallback_reason_for_backend_error_v1(
    BackendError error) noexcept {
  switch (error) {
    case BackendError::None:
      return FallbackReasonV1::None;
    case BackendError::Cancelled:
      return FallbackReasonV1::Cancelled;
    case BackendError::DeviceLost:
      return FallbackReasonV1::DeviceLost;
    case BackendError::DeadlineExceeded:
      return FallbackReasonV1::DeadlineExceeded;
    case BackendError::Backpressure:
      return FallbackReasonV1::Backpressure;
    case BackendError::StaleFrame:
      return FallbackReasonV1::StaleFrame;
    case BackendError::InvalidPacket:
    case BackendError::InvalidGraph:
    case BackendError::ResizeRequired:
      return FallbackReasonV1::AcceleratorRejected;
    case BackendError::LoaderUnavailable:
    case BackendError::UnsupportedLoader:
    case BackendError::DeviceUnavailable:
    case BackendError::UnsupportedDevice:
      return FallbackReasonV1::BackendUnavailable;
    default:
      return FallbackReasonV1::AcceleratorFailure;
  }
}

Scene3dGpuAdapterV1::Scene3dGpuAdapterV1(
    std::unique_ptr<backends::vulkan::v1::ScenePacketBackendV1> backend) noexcept
    : backend_(std::move(backend)) {}

Scene3dGpuAdapterV1::~Scene3dGpuAdapterV1() = default;

bool Scene3dGpuAdapterV1::gpu_ready() const noexcept {
  return backend_ != nullptr && backend_->ready() &&
         kPublicGrammarParityAdmittedV1;
}

BackendError Scene3dGpuAdapterV1::gpu_initialization_error() const noexcept {
  if (backend_ == nullptr) return BackendError::DeviceUnavailable;
  const BackendError initialization = backend_->initialization_error();
  if (initialization == BackendError::None && !backend_->ready() &&
      backend_->receipt().persistent_resources &&
      backend_->receipt().warmup_sealed) {
    // ScenePacketBackendV1 intentionally keeps the generation terminal after
    // a post-warmup loss and leaves its initialization_error() field at None.
    // The sealed-resource receipt is the non-forgeable distinction between
    // that state and an ordinary not-yet-created backend.
    return BackendError::DeviceLost;
  }
  return initialization;
}

const backends::vulkan::v1::BackendReceiptV1&
Scene3dGpuAdapterV1::gpu_receipt() const noexcept {
  static const backends::vulkan::v1::BackendReceiptV1 unavailable{};
  return backend_ == nullptr ? unavailable : backend_->receipt();
}

Scene3dStats Scene3dGpuAdapterV1::packet_stats(
    const core::ScenePacketV1& packet, ResolutionTier tier) noexcept {
  Scene3dStats stats{};
  stats.submitted_records = packet.records().size();
  for (const core::ScenePacketRecordV1& record : packet.records()) {
    if ((record.flags & core::SceneRecordVisibleV1) != 0U) {
      ++stats.visible_records;
    } else {
      ++stats.culled_records;
    }
  }
  stats.reduced_fidelity = reduced_tier(tier);
  stats.accessibility_patterns = accessibility_tier(tier);
  stats.visible_components_consumed = 3U;
  // A GPU completion counter is not a CPU fragment count.  Keep these fields
  // zero unless a future exact grammar backend supplies equivalent telemetry.
  stats.shaded_fragments = 0U;
  stats.rgba_hash = 0U;
  return stats;
}

[[nodiscard]] PresentationCompletionTicketV1 make_ticket(
    const PreparedFrameV1& frame,
    const backends::vulkan::v1::BackendReceiptV1& backend_receipt,
    const backends::vulkan::v1::PublishedImageV1& image) noexcept {
  PresentationCompletionTicketV1 ticket{};
  ticket.source_generation = frame.projection->source_generation;
  ticket.frame_id = image.frame_id;
  ticket.device_generation = image.device_generation;
  ticket.source_image = image.image;
  ticket.source_image_view = image.image_view;
  ticket.source_format = image.format;
  ticket.source_layout = image.layout;
  ticket.width = image.width;
  ticket.height = image.height;
  ticket.producer_queue_family = backend_receipt.capability.queue_family;
  ticket.completion_mode = CompletionModeV1::ProducerWaited;
  ticket.queue_ownership = QueueOwnershipV1::ProducerExclusive;
  ticket.completion_semaphore = 0U;
  ticket.external_wait_required = false;
  ticket.ready = image.valid() &&
                 ticket.source_generation != 0U && ticket.frame_id != 0U &&
                 ticket.device_generation != 0U &&
                 ticket.producer_queue_family != UINT32_MAX;
  return ticket;
}

AdapterReceiptV1 Scene3dGpuAdapterV1::cpu_fallback(
    const PreparedFrameV1& frame, Scene3dTarget* fallback_target,
    AdapterReceiptV1 result, CancellationView cancellation) noexcept {
  const FallbackReasonV1 reason = result.fallback_reason;
  result.path = RenderPathV1::CpuFallback;
  result.gpu_image = {};
  result.presentation_ticket = {};
  result.gpu_lease_active = false;
  if (frame.projection == nullptr) {
    result.error = AdapterErrorV1::InvalidSubmission;
    result.fallback_reason = FallbackReasonV1::InvalidSubmission;
    result.cpu_receipt.error = Scene3dError::TargetMismatch;
    result.committed = false;
    result.target_written = false;
    return result;
  }
  if (fallback_target == nullptr) {
    result.error = AdapterErrorV1::MissingCpuFallbackTarget;
    result.fallback_reason = FallbackReasonV1::MissingCpuFallbackTarget;
    result.cpu_receipt.error = Scene3dError::TargetMismatch;
    result.committed = false;
    result.target_written = false;
    return result;
  }
  result.cpu_receipt = cpu_.render(*frame.projection, frame.tier, frame.camera,
                                   *fallback_target, cancellation);
  result.target_written = result.cpu_receipt.ok();
  result.committed = result.cpu_receipt.ok();
  result.fallback_reason = reason;
  if (!result.cpu_receipt.ok()) {
    result.error = AdapterErrorV1::CpuFallbackRejected;
  } else {
    result.error = AdapterErrorV1::None;
  }
  return result;
}

AdapterReceiptV1 Scene3dGpuAdapterV1::submit(
    const PreparedFrameV1& frame, Scene3dTarget* fallback_target,
    CancellationView cancellation) noexcept {
  AdapterReceiptV1 result{};
  result.steady_state_allocation_free = true;
  result.steady_state_readback_free = true;

  const AdapterErrorV1 binding_error = submission_error(frame);
  if (binding_error != AdapterErrorV1::None) {
    result.error = binding_error;
    result.fallback_reason = fallback_reason_for_adapter_error(binding_error);
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }
  if (!executable_graph_is_represented_v1(*frame.packet, *frame.graph)) {
    result.error = AdapterErrorV1::UnsupportedGraph;
    result.fallback_reason = FallbackReasonV1::UnsupportedGraph;
    result.accelerator_error = BackendError::InvalidGraph;
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }
  if (cancellation.cancelled()) {
    result.accelerator_error = BackendError::Cancelled;
    result.fallback_reason = FallbackReasonV1::Cancelled;
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }

  if (backend_ == nullptr || !backend_->ready()) {
    result.accelerator_error = gpu_initialization_error();
    result.fallback_reason = fallback_reason_for_backend_error_v1(
        result.accelerator_error);
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }
  if (!kPublicGrammarParityAdmittedV1) {
    result.error = AdapterErrorV1::PublicGrammarParityUnavailable;
    result.fallback_reason = FallbackReasonV1::PublicGrammarParityUnavailable;
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }

  const auto gpu = backend_->render(*frame.packet, *frame.graph,
                                    frame.frame_id,
                                    {.query = cancellation.query,
                                     .context = cancellation.context});
  result.accelerator_frame = gpu;
  result.accelerator_error = gpu.error;
  result.steady_state_allocation_free =
      gpu.explicit_allocations_before == gpu.explicit_allocations_after;
  result.steady_state_readback_free = gpu.steady_state_readback_bytes == 0U;
  if (!gpu.ok()) {
    result.fallback_reason = fallback_reason_for_backend_error_v1(gpu.error);
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }

  result.gpu_image = backend_->published_image(gpu);
  result.presentation_ticket =
      make_ticket(frame, backend_->receipt(), result.gpu_image);
  if (!result.presentation_ticket.valid()) {
    (void)backend_->release_frame(gpu);
    result.error = AdapterErrorV1::GpuImageUnavailable;
    result.fallback_reason = FallbackReasonV1::GpuImageUnavailable;
    return cpu_fallback(frame, fallback_target, result, cancellation);
  }

  result.path = RenderPathV1::GpuPrimary;
  result.cpu_receipt.error = Scene3dError::None;
  result.cpu_receipt.stats = packet_stats(*frame.packet, frame.tier);
  result.committed = true;
  result.target_written = false;
  result.gpu_lease_active = true;
  result.error = AdapterErrorV1::None;
  result.fallback_reason = FallbackReasonV1::None;
  return result;
}

BackendError Scene3dGpuAdapterV1::release_gpu_frame(
    const AdapterReceiptV1& receipt) noexcept {
  if (backend_ == nullptr || !receipt.gpu_lease_active ||
      !receipt.accelerator_frame.ok() || !receipt.presentation_ticket.valid()) {
    return BackendError::StaleFrame;
  }
  return backend_->release_frame(receipt.accelerator_frame);
}

}  // namespace latticewake::render::scene3d::gpu::v1
