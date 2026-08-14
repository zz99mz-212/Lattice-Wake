#include "render/backends/vulkan/window_direct/v1/window_direct_v1.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace latticewake::render::backends::vulkan::window_direct::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kMaximumSwapchainImagesV1 = 16;

std::atomic<std::uint64_t> g_next_session_identity{1};

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left)
    return false;
  result = static_cast<T>(left * right);
  return true;
}

template <typename T>
void saturating_add(T &value, T addition) noexcept {
  static_assert(std::is_unsigned_v<T>);
  value = addition > std::numeric_limits<T>::max() - value
              ? std::numeric_limits<T>::max()
              : static_cast<T>(value + addition);
}

[[nodiscard]] bool valid_fraction(std::uint32_t numerator,
                                  std::uint32_t denominator) noexcept {
  return numerator != 0 && denominator != 0 && numerator <= denominator;
}

[[nodiscard]] std::size_t fraction_of(std::uint64_t bytes,
                                      std::uint32_t numerator,
                                      std::uint32_t denominator) noexcept {
  const std::uint64_t whole = bytes / denominator;
  const std::uint64_t remainder = bytes % denominator;
  const std::uint64_t value =
      whole * numerator + (remainder * numerator) / denominator;
  return value > std::numeric_limits<std::size_t>::max()
             ? std::numeric_limits<std::size_t>::max()
             : static_cast<std::size_t>(value);
}

[[nodiscard]] std::uint64_t allocate_session_identity() noexcept {
  std::uint64_t value = g_next_session_identity.fetch_add(1);
  if (value == 0)
    value = g_next_session_identity.fetch_add(1);
  return value;
}

[[nodiscard]] bool valid_profile(DirectProfileV1 profile) noexcept {
  return profile == DirectProfileV1::Consumer ||
         profile == DirectProfileV1::Prosumer;
}

[[nodiscard]] bool valid_budget(const DirectBudgetPolicyV1 &budget) noexcept {
  return valid_fraction(budget.consumer_device_numerator,
                        budget.consumer_device_denominator) &&
         valid_fraction(budget.consumer_host_numerator,
                        budget.consumer_host_denominator) &&
         valid_fraction(budget.prosumer_device_numerator,
                        budget.prosumer_device_denominator) &&
         valid_fraction(budget.prosumer_host_numerator,
                        budget.prosumer_host_denominator);
}

[[nodiscard]] bool valid_surface(const SurfaceBindingV1 &surface) noexcept {
  return surface.device_generation != 0 && surface.surface_generation != 0 &&
         surface.extent.width != 0 && surface.extent.height != 0 &&
         surface.format != 0 && surface.image_count >= kDirectFramesInFlightV1 &&
         surface.image_count <= kMaximumSwapchainImagesV1 &&
         (surface.image_usage & kImageUsageStorageBitV1) != 0 &&
         surface.present_layout != 0;
}

[[nodiscard]] std::uint64_t make_lease_identity(std::uint64_t session,
                                                std::uint64_t sequence,
                                                std::uint64_t frame_id,
                                                std::uint8_t slot) noexcept {
  std::uint64_t hash = kFnvOffset;
  const auto mix = [&hash](std::uint64_t value) noexcept {
    for (std::size_t byte = 0; byte < sizeof(value); ++byte) {
      hash ^= static_cast<std::uint8_t>(value & UINT64_C(0xff));
      hash *= kFnvPrime;
      value >>= 8U;
    }
  };
  mix(session);
  mix(sequence);
  mix(frame_id);
  mix(slot);
  return hash == 0 ? 1 : hash;
}

[[nodiscard]] std::uint32_t reference_background(
    std::uint64_t packet_hash, std::uint64_t graph_hash) noexcept {
  const std::uint32_t mixed =
      static_cast<std::uint32_t>(packet_hash) ^
      static_cast<std::uint32_t>(packet_hash >> 32U) ^
      static_cast<std::uint32_t>(graph_hash) ^
      static_cast<std::uint32_t>(graph_hash >> 32U);
  return UINT32_C(0xff000000) | (mixed & UINT32_C(0x000f0f0f));
}

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

#if defined(LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY)
template <typename T>
void hash_integer(std::uint64_t &hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  std::uint64_t bits =
      static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
    bits >>= 8U;
  }
}

[[nodiscard]] std::uint64_t proposal_binding(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const UnverifiedDirectDriverProposalV1 &proposal,
    const DirectConfigV1 &config) noexcept {
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!capability_validation.ok())
    return 0;
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, capability_validation.receipt_hash);
  hash_integer(hash, proposal.contract_version);
  hash_integer(hash, proposal.capability_receipt_hash);
  hash_integer(hash, proposal.device_generation);
  hash_integer(hash, proposal.shader_module_hash);
  hash_integer(hash, proposal.pipeline_identity_hash);
  hash_integer(hash, proposal.descriptor_layout_identity_hash);
  hash_integer(hash, proposal.destination_format);
  hash_integer(hash, proposal.workgroup_x);
  hash_integer(hash, proposal.workgroup_y);
  hash_integer(hash, proposal.workgroup_z);
  hash_integer(hash, proposal.record_capacity);
  hash_integer(hash, proposal.upload_capacity_bytes);
  hash_integer(hash, proposal.persistent_device_bytes);
  hash_integer(hash, proposal.persistent_host_bytes);
  hash_integer(hash, proposal.api_object_creations_after_warmup);
  hash_integer(hash, proposal.warmup_gpu_hash);
  hash_integer(hash, proposal.warmup_cpu_hash);
  hash_integer(hash, static_cast<std::uint8_t>(proposal.persistent_resources));
  hash_integer(hash, static_cast<std::uint8_t>(proposal.warmup_sealed));
  hash_integer(hash, static_cast<std::uint8_t>(proposal.exact_warmup_parity));
  hash_integer(
      hash,
      static_cast<std::uint8_t>(proposal.steady_state_readback_disabled));
  hash_integer(
      hash, static_cast<std::uint8_t>(proposal.direct_swapchain_recording));
  hash_integer(hash, static_cast<std::uint8_t>(config.profile));
  hash_integer(hash, config.budget.scheduler_device_cap_bytes);
  hash_integer(hash, config.budget.scheduler_host_cap_bytes);
  hash_integer(hash, config.budget.consumer_device_numerator);
  hash_integer(hash, config.budget.consumer_device_denominator);
  hash_integer(hash, config.budget.consumer_host_numerator);
  hash_integer(hash, config.budget.consumer_host_denominator);
  hash_integer(hash, config.budget.prosumer_device_numerator);
  hash_integer(hash, config.budget.prosumer_device_denominator);
  hash_integer(hash, config.budget.prosumer_host_numerator);
  hash_integer(hash, config.budget.prosumer_host_denominator);
  hash_integer(hash, config.surface.device_generation);
  hash_integer(hash, config.surface.surface_generation);
  hash_integer(hash, config.surface.extent.width);
  hash_integer(hash, config.surface.extent.height);
  hash_integer(hash, config.surface.format);
  hash_integer(hash, config.surface.color_space);
  hash_integer(hash, config.surface.image_count);
  hash_integer(hash, config.surface.image_usage);
  hash_integer(hash, config.surface.present_layout);
  return hash == 0 ? 1 : hash;
}

constexpr std::uint64_t kTestAdmissionAuthorityNonce =
    UINT64_C(0x7756444952545354);
#endif

[[nodiscard]] DirectErrorV1 map_driver_failure(
    DriverRecordStatusV1 status) noexcept {
  switch (status) {
  case DriverRecordStatusV1::Success:
    return DirectErrorV1::None;
  case DriverRecordStatusV1::Cancelled:
    return DirectErrorV1::Cancelled;
  case DriverRecordStatusV1::DeadlineExceeded:
    return DirectErrorV1::DeadlineExceeded;
  case DriverRecordStatusV1::OutOfDate:
    return DirectErrorV1::ResizeRequired;
  case DriverRecordStatusV1::SurfaceLost:
    return DirectErrorV1::SurfaceLost;
  case DriverRecordStatusV1::DeviceLost:
    return DirectErrorV1::DeviceLost;
  case DriverRecordStatusV1::Failed:
    return DirectErrorV1::RecordFailed;
  }
  return DirectErrorV1::RecordFailed;
}

}  // namespace

CpuReferenceSampleV1 procedural_cpu_reference_pixel_v1(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint32_t x, std::uint32_t y) noexcept {
  CpuReferenceSampleV1 result{};
  const auto validation =
      render::backends::vulkan::v1::validate_workload_v1(packet, graph);
  if (!validation.ok()) {
    result.error = DirectErrorV1::InvalidWorkload;
    return result;
  }
  if (x >= packet.header().width || y >= packet.header().height ||
      x > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) ||
      y > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
    result.error = DirectErrorV1::InvalidDestination;
    return result;
  }
  result.rgba = reference_background(packet.header().packet_hash,
                                     graph.plan_hash);
  for (const core::ScenePacketRecordV1 &record : packet.records()) {
    if (render::backends::vulkan::v1::procedural_record_covers_pixel_v1(
            record, static_cast<std::int32_t>(x),
            static_cast<std::int32_t>(y))) {
      result.rgba = record.rgba;
    }
  }
  return result;
}

std::uint64_t procedural_cpu_reference_hash_v1(
    const core::ScenePacketV1 &packet,
    const core::ExecutableGraphV2 &graph) noexcept {
  const auto validation =
      render::backends::vulkan::v1::validate_workload_v1(packet, graph);
  if (!validation.ok())
    return 0;
  std::uint64_t hash = kFnvOffset;
  for (std::uint32_t y = 0; y < packet.header().height; ++y) {
    for (std::uint32_t x = 0; x < packet.header().width; ++x) {
      std::uint32_t rgba = reference_background(packet.header().packet_hash,
                                                graph.plan_hash);
      for (const core::ScenePacketRecordV1 &record : packet.records()) {
        if (render::backends::vulkan::v1::procedural_record_covers_pixel_v1(
                record, static_cast<std::int32_t>(x),
                static_cast<std::int32_t>(y))) {
          rgba = record.rgba;
        }
      }
      hash_byte(hash, static_cast<std::uint8_t>(rgba));
      hash_byte(hash, static_cast<std::uint8_t>(rgba >> 8U));
      hash_byte(hash, static_cast<std::uint8_t>(rgba >> 16U));
      hash_byte(hash, static_cast<std::uint8_t>(rgba >> 24U));
    }
  }
  return hash;
}

PreparedWorkloadV1 DirectWindowRecorderV1::make_prepared_workload(
    std::uint64_t session_identity, const core::ScenePacketV1 &packet,
    std::uint64_t graph_hash) noexcept {
  PreparedWorkloadV1 result{};
  const auto &header = packet.header();
  result.packet_identity_ = reinterpret_cast<std::uintptr_t>(&packet);
  result.source_generation_ = header.source_generation;
  result.simulation_tick_ = header.simulation_tick;
  result.canonical_state_hash_ = header.canonical_state_hash;
  result.projection_hash_ = header.projection_hash;
  result.packet_hash_ = header.packet_hash;
  result.graph_hash_ = graph_hash;
  result.camera_id_ = header.camera_id;
  result.camera_revision_ = header.camera_revision;
  result.width_ = header.width;
  result.height_ = header.height;
  result.record_count_ = header.record_count;
  result.accessibility_mode_ = header.accessibility_mode;
  std::uint64_t hash = kFnvOffset;
  const auto mix = [&hash](std::uint64_t value) noexcept {
    for (std::size_t byte = 0; byte < sizeof(value); ++byte) {
      hash_byte(hash, static_cast<std::uint8_t>(value & UINT64_C(0xff)));
      value >>= 8U;
    }
  };
  mix(session_identity);
  mix(result.packet_identity_);
  mix(result.source_generation_);
  mix(result.simulation_tick_);
  mix(result.canonical_state_hash_);
  mix(result.projection_hash_);
  mix(result.packet_hash_);
  mix(result.graph_hash_);
  mix(result.camera_id_);
  mix(result.camera_revision_);
  mix(result.width_);
  mix(result.height_);
  mix(result.record_count_);
  mix(result.accessibility_mode_);
  result.opaque_ = hash == 0 ? 1 : hash;
  return result;
}

bool DirectWindowRecorderV1::prepared_workload_matches(
    std::uint64_t session_identity, const core::ScenePacketV1 &packet,
    const PreparedWorkloadV1 &prepared) noexcept {
  if (!prepared.valid())
    return false;
  const PreparedWorkloadV1 expected = make_prepared_workload(
      session_identity, packet, prepared.graph_hash_);
  return prepared.opaque_ == expected.opaque_ &&
         prepared.packet_identity_ == expected.packet_identity_ &&
         prepared.source_generation_ == expected.source_generation_ &&
         prepared.simulation_tick_ == expected.simulation_tick_ &&
         prepared.canonical_state_hash_ == expected.canonical_state_hash_ &&
         prepared.projection_hash_ == expected.projection_hash_ &&
         prepared.packet_hash_ == expected.packet_hash_ &&
         prepared.graph_hash_ == expected.graph_hash_ &&
         prepared.camera_id_ == expected.camera_id_ &&
         prepared.camera_revision_ == expected.camera_revision_ &&
         prepared.width_ == expected.width_ &&
         prepared.height_ == expected.height_ &&
         prepared.record_count_ == expected.record_count_ &&
         prepared.accessibility_mode_ == expected.accessibility_mode_;
}

struct DirectWindowRecorderV1::Impl final {
  struct SlotV1 final {
    DirectLeaseV1 lease{};
    HandleV1 destination_image{};
    std::uint32_t destination_image_index{};
    bool active{};
  };

  DirectRecordDriverV1 driver{};
  UnverifiedDirectDriverProposalV1 driver_proposal{};
  DirectConfigV1 config{};
  DirectSessionReceiptV1 receipt{};
  std::array<SlotV1, kDirectFramesInFlightV1> slots{};
  std::uint64_t session_identity{};
  std::uint64_t next_lease_sequence{1};
  std::uint8_t next_slot{};
  bool recording{};

  [[nodiscard]] bool ready() const noexcept {
    return receipt.state == DirectLifecycleV1::Ready;
  }

  void transition_after_driver_failure(DriverRecordStatusV1 status) noexcept {
    switch (status) {
    case DriverRecordStatusV1::DeviceLost:
      receipt.state = DirectLifecycleV1::DeviceLost;
      break;
    case DriverRecordStatusV1::SurfaceLost:
      receipt.state = DirectLifecycleV1::SurfaceLost;
      break;
    case DriverRecordStatusV1::Success:
      break;
    case DriverRecordStatusV1::Cancelled:
    case DriverRecordStatusV1::DeadlineExceeded:
    case DriverRecordStatusV1::OutOfDate:
    case DriverRecordStatusV1::Failed:
      receipt.state = DirectLifecycleV1::RecreatePending;
      break;
    }
  }

  [[nodiscard]] bool identity_matches(
      const core::ScenePacketV1 &packet,
      std::uint64_t graph_hash,
      const DerivedFrameIdentityV1 &identity) const noexcept {
    const auto &header = packet.header();
    return identity.frame_id != 0 &&
           identity.source_generation == header.source_generation &&
           identity.simulation_tick == header.simulation_tick &&
           identity.canonical_state_hash == header.canonical_state_hash &&
           identity.projection_hash == header.projection_hash &&
           identity.packet_hash == header.packet_hash &&
           identity.graph_hash == graph_hash &&
           identity.camera_id == header.camera_id &&
           identity.camera_revision == header.camera_revision &&
           identity.device_generation == config.surface.device_generation &&
           identity.surface_generation == config.surface.surface_generation;
  }

  [[nodiscard]] bool destination_matches(
      const core::ScenePacketV1 &packet,
      const AcquiredSwapchainImageV1 &destination) const noexcept {
    return destination.command_buffer != 0 && destination.image != 0 &&
           destination.image_view != 0 &&
           destination.image_index < config.surface.image_count &&
           destination.format == config.surface.format &&
           (destination.initial_layout == 0 ||
            destination.initial_layout == config.surface.present_layout) &&
           destination.extent == config.surface.extent &&
           destination.extent.width == packet.header().width &&
           destination.extent.height == packet.header().height &&
           destination.acquire_serial != 0 &&
           destination.device_generation == config.surface.device_generation &&
           destination.surface_generation ==
               config.surface.surface_generation;
  }

  [[nodiscard]] bool driver_echo_matches(
      const DriverRecordResultV1 &recorded,
      const DirectRecordRequestV1 &request) const noexcept {
    return recorded.frame_id == request.identity.frame_id &&
           recorded.source_generation == request.identity.source_generation &&
           recorded.simulation_tick == request.identity.simulation_tick &&
           recorded.canonical_state_hash ==
               request.identity.canonical_state_hash &&
           recorded.projection_hash == request.identity.projection_hash &&
           recorded.packet_hash == request.identity.packet_hash &&
           recorded.graph_hash == request.identity.graph_hash &&
           recorded.camera_id == request.identity.camera_id &&
           recorded.camera_revision == request.identity.camera_revision &&
           recorded.device_generation == request.identity.device_generation &&
           recorded.surface_generation ==
               request.identity.surface_generation &&
           recorded.acquire_serial == request.destination.acquire_serial &&
           recorded.command_buffer == request.destination.command_buffer &&
           recorded.destination_image == request.destination.image &&
           recorded.destination_image_view == request.destination.image_view &&
           recorded.destination_image_index ==
               request.destination.image_index &&
           recorded.destination_format == request.destination.format &&
           recorded.destination_initial_layout ==
               request.destination.initial_layout &&
           recorded.destination_extent == request.destination.extent &&
           recorded.accessibility_mode == request.accessibility_mode &&
           recorded.record_count == request.records.size() &&
           recorded.dispatch_x == request.dispatch_x &&
           recorded.dispatch_y == request.dispatch_y &&
           recorded.dispatch_z == request.dispatch_z &&
           recorded.final_layout == request.final_layout &&
           recorded.uploaded_record_bytes == request.records.size_bytes() &&
           recorded.host_readback_bytes == 0 &&
           recorded.api_object_creations_before ==
               driver_proposal.api_object_creations_after_warmup &&
           recorded.api_object_creations_after ==
               recorded.api_object_creations_before &&
           recorded.persistent_device_bytes_after ==
               driver_proposal.persistent_device_bytes &&
           recorded.persistent_host_bytes_after ==
               driver_proposal.persistent_host_bytes &&
           recorded.records_bound &&
           recorded.destination_transition_recorded &&
           recorded.admitted_pipeline_bound &&
           recorded.identity_constants_recorded && recorded.dispatch_recorded &&
           recorded.present_transition_recorded;
  }

  [[nodiscard]] PrepareResultV1 prepare_workload(
      const core::ScenePacketV1 &packet,
      const core::ExecutableGraphV2 &graph) noexcept {
    PrepareResultV1 result{};
    if (!ready()) {
      switch (receipt.state) {
      case DirectLifecycleV1::RecreatePending:
        result.error = DirectErrorV1::ResizeRequired;
        break;
      case DirectLifecycleV1::SurfaceLost:
        result.error = DirectErrorV1::SurfaceLost;
        break;
      case DirectLifecycleV1::DeviceLost:
        result.error = DirectErrorV1::DeviceLost;
        break;
      case DirectLifecycleV1::Empty:
      case DirectLifecycleV1::Ready:
        result.error = DirectErrorV1::InvalidConfiguration;
        break;
      }
      return result;
    }
    if (recording) {
      result.error = DirectErrorV1::Backpressure;
      return result;
    }
    struct PrepareEntryGuardV1 final {
      bool &active;
      explicit PrepareEntryGuardV1(bool &value) noexcept : active(value) {
        active = true;
      }
      ~PrepareEntryGuardV1() { active = false; }
      PrepareEntryGuardV1(const PrepareEntryGuardV1 &) = delete;
      PrepareEntryGuardV1 &operator=(const PrepareEntryGuardV1 &) = delete;
    } entry_guard(recording);
    const std::uint64_t started = driver.now_ns(driver.context);
    const auto validation =
        render::backends::vulkan::v1::validate_workload_v1(packet, graph);
    const std::uint64_t finished = driver.now_ns(driver.context);
    ++receipt.preflight_validation_calls;
    if (finished < started) {
      result.error = DirectErrorV1::DriverContractViolation;
      return result;
    }
    result.validation_ns = finished - started;
    saturating_add(receipt.preflight_validation_ns, result.validation_ns);
    if (!validation.ok()) {
      result.error = DirectErrorV1::InvalidWorkload;
      return result;
    }
    if (packet.records().size() > driver_proposal.record_capacity ||
        packet.records().size_bytes() > driver_proposal.upload_capacity_bytes) {
      result.error = DirectErrorV1::ResourceBudgetExceeded;
      return result;
    }
    if (!ready()) {
      result.error = receipt.state == DirectLifecycleV1::DeviceLost
                         ? DirectErrorV1::DeviceLost
                         : receipt.state == DirectLifecycleV1::SurfaceLost
                               ? DirectErrorV1::SurfaceLost
                               : DirectErrorV1::ResizeRequired;
      return result;
    }
    result.workload = DirectWindowRecorderV1::make_prepared_workload(
        session_identity, packet, graph.plan_hash);
    result.error = result.workload.valid() ? DirectErrorV1::None
                                           : DirectErrorV1::InvalidWorkload;
    return result;
  }

  [[nodiscard]] DirectFrameReceiptV1 record_frame(
      const core::ScenePacketV1 &packet,
      const PreparedWorkloadV1 &prepared,
      const DerivedFrameIdentityV1 &identity,
      const AcquiredSwapchainImageV1 &destination,
      RecordDeadlineV1 deadline,
      CancellationViewV1 cancellation) noexcept {
    DirectFrameReceiptV1 result{};
    result.packet_hash = packet.header().packet_hash;
    result.graph_hash = prepared.graph_hash();
    result.explicit_allocations_before =
        driver_proposal.api_object_creations_after_warmup;
    result.explicit_allocations_after = result.explicit_allocations_before;
    if (!ready()) {
      switch (receipt.state) {
      case DirectLifecycleV1::RecreatePending:
        result.error = DirectErrorV1::ResizeRequired;
        break;
      case DirectLifecycleV1::SurfaceLost:
        result.error = DirectErrorV1::SurfaceLost;
        break;
      case DirectLifecycleV1::DeviceLost:
        result.error = DirectErrorV1::DeviceLost;
        break;
      case DirectLifecycleV1::Empty:
      case DirectLifecycleV1::Ready:
        result.error = DirectErrorV1::InvalidConfiguration;
        break;
      }
      return result;
    }
    if (recording) {
      result.error = DirectErrorV1::Backpressure;
      return result;
    }
    struct RecordEntryGuardV1 final {
      bool &active;
      explicit RecordEntryGuardV1(bool &value) noexcept : active(value) {
        active = true;
      }
      ~RecordEntryGuardV1() { active = false; }
      RecordEntryGuardV1(const RecordEntryGuardV1 &) = delete;
      RecordEntryGuardV1 &operator=(const RecordEntryGuardV1 &) = delete;
    } entry_guard(recording);
    if (cancellation.cancelled()) {
      result.error = DirectErrorV1::Cancelled;
      return result;
    }
    const std::uint64_t started = driver.now_ns(driver.context);
    if (deadline.deadline_ns == 0 || started >= deadline.deadline_ns) {
      result.error = DirectErrorV1::DeadlineExceeded;
      return result;
    }
    if (!DirectWindowRecorderV1::prepared_workload_matches(
            session_identity, packet, prepared)) {
      result.error = DirectErrorV1::InvalidWorkload;
      return result;
    }
    if (!identity_matches(packet, prepared.graph_hash(), identity)) {
      result.error = DirectErrorV1::InvalidFrameIdentity;
      return result;
    }
    if (!destination_matches(packet, destination)) {
      result.error = DirectErrorV1::InvalidDestination;
      return result;
    }
    if (identity.frame_id <= receipt.last_recorded_frame ||
        destination.acquire_serial <= receipt.last_acquire_serial) {
      result.error = DirectErrorV1::StaleFrame;
      return result;
    }
    SlotV1 &slot = slots[next_slot];
    if (slot.active) {
      result.error = DirectErrorV1::Backpressure;
      return result;
    }
    for (const SlotV1 &active : slots) {
      if (active.active &&
          (active.destination_image == destination.image ||
           active.destination_image_index == destination.image_index)) {
        result.error = DirectErrorV1::Backpressure;
        return result;
      }
    }

    const DirectRecordRequestV1 request{
        identity,
        destination,
        packet.records(),
        packet.header().accessibility_mode,
        (packet.header().width + kProceduralWorkgroupXv1 - 1U) /
            kProceduralWorkgroupXv1,
        (packet.header().height + kProceduralWorkgroupYv1 - 1U) /
            kProceduralWorkgroupYv1,
        kProceduralWorkgroupZv1,
        next_slot,
        driver_proposal.pipeline_identity_hash,
        driver_proposal.descriptor_layout_identity_hash,
        config.surface.present_layout,
        deadline,
        cancellation};
    result.driver_called = true;
    const DriverRecordResultV1 recorded = driver.record(driver.context, request);
    ++receipt.steady_state_record_calls;
    result.uploaded_record_bytes = recorded.uploaded_record_bytes;
    result.host_readback_bytes = recorded.host_readback_bytes;
    result.explicit_allocations_before = recorded.api_object_creations_before;
    result.explicit_allocations_after = recorded.api_object_creations_after;
    if (recorded.api_object_creations_after >
        recorded.api_object_creations_before) {
      saturating_add(receipt.steady_state_allocation_attempts,
                     recorded.api_object_creations_after -
                         recorded.api_object_creations_before);
    }
    saturating_add(receipt.steady_state_readback_bytes,
                   recorded.host_readback_bytes);

    const std::uint64_t finished = driver.now_ns(driver.context);
    result.acquired_image_record_ns =
        finished >= started ? finished - started : 0;
    if (finished < started) {
      receipt.state = DirectLifecycleV1::RecreatePending;
      result.error = DirectErrorV1::DriverContractViolation;
      return result;
    }
    if (recorded.status != DriverRecordStatusV1::Success) {
      transition_after_driver_failure(recorded.status);
      result.error = map_driver_failure(recorded.status);
      return result;
    }
    if (receipt.state != DirectLifecycleV1::Ready) {
      switch (receipt.state) {
      case DirectLifecycleV1::RecreatePending:
        result.error = DirectErrorV1::ResizeRequired;
        break;
      case DirectLifecycleV1::SurfaceLost:
        result.error = DirectErrorV1::SurfaceLost;
        break;
      case DirectLifecycleV1::DeviceLost:
        result.error = DirectErrorV1::DeviceLost;
        break;
      case DirectLifecycleV1::Empty:
      case DirectLifecycleV1::Ready:
        result.error = DirectErrorV1::DriverContractViolation;
        break;
      }
      return result;
    }
    if (!driver_echo_matches(recorded, request)) {
      receipt.state = DirectLifecycleV1::RecreatePending;
      result.error = DirectErrorV1::DriverContractViolation;
      return result;
    }
    if (cancellation.cancelled()) {
      receipt.state = DirectLifecycleV1::RecreatePending;
      result.error = DirectErrorV1::Cancelled;
      return result;
    }
    if (finished >= deadline.deadline_ns) {
      receipt.state = DirectLifecycleV1::RecreatePending;
      result.error = DirectErrorV1::DeadlineExceeded;
      return result;
    }

    std::uint64_t sequence = next_lease_sequence++;
    if (sequence == 0)
      sequence = next_lease_sequence++;
    const DirectLeaseV1 lease{
        make_lease_identity(session_identity, sequence, identity.frame_id,
                            next_slot),
        identity.frame_id,
        identity.device_generation,
        identity.surface_generation,
        next_slot};
    slot.lease = lease;
    slot.destination_image = destination.image;
    slot.destination_image_index = destination.image_index;
    slot.active = true;
    result.lease = lease;
    result.error = DirectErrorV1::None;
    result.commands_recorded = true;
    receipt.last_recorded_frame = identity.frame_id;
    receipt.last_acquire_serial = destination.acquire_serial;
    ++receipt.frames_in_flight;
    next_slot = static_cast<std::uint8_t>(
        (static_cast<std::size_t>(next_slot) + 1U) % slots.size());
    return result;
  }
};

DirectWindowRecorderV1::DirectWindowRecorderV1(
    std::unique_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}

DirectWindowRecorderV1::~DirectWindowRecorderV1() = default;

bool DirectWindowRecorderV1::ready() const noexcept {
  return impl_ != nullptr && impl_->ready();
}

const DirectSessionReceiptV1 &DirectWindowRecorderV1::receipt() const noexcept {
  static const DirectSessionReceiptV1 unavailable{};
  return impl_ == nullptr ? unavailable : impl_->receipt;
}

PrepareResultV1 DirectWindowRecorderV1::prepare_workload(
    const core::ScenePacketV1 &packet,
    const core::ExecutableGraphV2 &graph) noexcept {
  if (impl_ == nullptr) {
    PrepareResultV1 result{};
    result.error = DirectErrorV1::InvalidConfiguration;
    return result;
  }
  return impl_->prepare_workload(packet, graph);
}

DirectFrameReceiptV1 DirectWindowRecorderV1::record_prepared(
    const core::ScenePacketV1 &packet,
    const PreparedWorkloadV1 &prepared,
    const DerivedFrameIdentityV1 &identity,
    const AcquiredSwapchainImageV1 &destination, RecordDeadlineV1 deadline,
    CancellationViewV1 cancellation) noexcept {
  if (impl_ == nullptr) {
    DirectFrameReceiptV1 result{};
    result.error = DirectErrorV1::InvalidConfiguration;
    return result;
  }
  return impl_->record_frame(packet, prepared, identity, destination, deadline,
                             cancellation);
}

DirectFrameReceiptV1 DirectWindowRecorderV1::record(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    const DerivedFrameIdentityV1 &identity,
    const AcquiredSwapchainImageV1 &destination, RecordDeadlineV1 deadline,
    CancellationViewV1 cancellation) noexcept {
  if (impl_ == nullptr) {
    DirectFrameReceiptV1 result{};
    result.error = DirectErrorV1::InvalidConfiguration;
    return result;
  }
  const PrepareResultV1 prepared = impl_->prepare_workload(packet, graph);
  if (!prepared.ok()) {
    DirectFrameReceiptV1 result{};
    result.error = prepared.error;
    result.packet_hash = packet.header().packet_hash;
    result.graph_hash = graph.plan_hash;
    return result;
  }
  return impl_->record_frame(packet, prepared.workload, identity, destination,
                             deadline, cancellation);
}

DirectErrorV1 DirectWindowRecorderV1::retire(
    const DirectLeaseV1 &lease, RetirementStatusV1 status) noexcept {
  if (impl_ == nullptr)
    return DirectErrorV1::InvalidConfiguration;
  if (impl_->recording)
    return DirectErrorV1::Backpressure;
  if (lease.opaque == 0 || lease.slot >= impl_->slots.size())
    return DirectErrorV1::StaleLease;
  auto &slot = impl_->slots[lease.slot];
  if (!slot.active || slot.lease.opaque != lease.opaque ||
      slot.lease.frame_id != lease.frame_id ||
      slot.lease.device_generation != lease.device_generation ||
      slot.lease.surface_generation != lease.surface_generation ||
      lease.device_generation != impl_->config.surface.device_generation ||
      lease.surface_generation != impl_->config.surface.surface_generation) {
    return DirectErrorV1::StaleLease;
  }
  slot = {};
  --impl_->receipt.frames_in_flight;
  impl_->receipt.last_retired_frame =
      std::max(impl_->receipt.last_retired_frame, lease.frame_id);
  switch (status) {
  case RetirementStatusV1::Complete:
    return DirectErrorV1::None;
  case RetirementStatusV1::OutOfDate:
    impl_->receipt.state = DirectLifecycleV1::RecreatePending;
    return DirectErrorV1::ResizeRequired;
  case RetirementStatusV1::SurfaceLost:
    impl_->receipt.state = DirectLifecycleV1::SurfaceLost;
    return DirectErrorV1::SurfaceLost;
  case RetirementStatusV1::DeviceLost:
    impl_->receipt.state = DirectLifecycleV1::DeviceLost;
    return DirectErrorV1::DeviceLost;
  case RetirementStatusV1::Failed:
    impl_->receipt.state = DirectLifecycleV1::RecreatePending;
    return DirectErrorV1::RecordFailed;
  }
  impl_->receipt.state = DirectLifecycleV1::RecreatePending;
  return DirectErrorV1::RecordFailed;
}

DirectErrorV1 DirectWindowRecorderV1::request_resize(
    ExtentV1 requested) noexcept {
  if (impl_ == nullptr)
    return DirectErrorV1::InvalidConfiguration;
  if (impl_->recording)
    return DirectErrorV1::Backpressure;
  if (impl_->receipt.state == DirectLifecycleV1::DeviceLost)
    return DirectErrorV1::DeviceLost;
  if (impl_->receipt.state == DirectLifecycleV1::SurfaceLost)
    return DirectErrorV1::SurfaceLost;
  if (requested.width == 0 || requested.height == 0 ||
      requested != impl_->config.surface.extent) {
    impl_->receipt.state = DirectLifecycleV1::RecreatePending;
    return DirectErrorV1::ResizeRequired;
  }
  return impl_->ready() ? DirectErrorV1::None : DirectErrorV1::ResizeRequired;
}

DirectErrorV1 DirectWindowRecorderV1::notify_surface_lost() noexcept {
  if (impl_ == nullptr)
    return DirectErrorV1::InvalidConfiguration;
  if (impl_->recording)
    return DirectErrorV1::Backpressure;
  if (impl_->receipt.state == DirectLifecycleV1::DeviceLost)
    return DirectErrorV1::DeviceLost;
  impl_->receipt.state = DirectLifecycleV1::SurfaceLost;
  return DirectErrorV1::SurfaceLost;
}

DirectErrorV1 DirectWindowRecorderV1::notify_device_lost() noexcept {
  if (impl_ == nullptr)
    return DirectErrorV1::InvalidConfiguration;
  if (impl_->recording)
    return DirectErrorV1::Backpressure;
  impl_->receipt.state = DirectLifecycleV1::DeviceLost;
  return DirectErrorV1::DeviceLost;
}

DirectCreateResultV1 create_direct_window_recorder_v1(
    DirectRecordDriverV1 driver,
    const platform::lpal::CapabilityReceiptV1 &capability,
    const UnverifiedDirectDriverProposalV1 &driver_proposal,
    const DirectDriverAdmissionV1 *admission,
    DirectConfigV1 config) noexcept {
  DirectCreateResultV1 result{};
  if (!valid_profile(config.profile) || !valid_budget(config.budget) ||
      !valid_surface(config.surface) || driver.context == nullptr ||
      driver.record == nullptr || driver.now_ns == nullptr ||
      driver.lifetime_guard == nullptr) {
    result.error = DirectErrorV1::InvalidConfiguration;
    return result;
  }
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!capability_validation.ok() ||
      capability.backend != platform::lpal::BackendV1::Vulkan ||
      !capability.available || !capability.dynamic_rendering ||
      !capability.synchronization2 || !capability.storage_image_rgba8 ||
      !capability.robust_buffer_access ||
      capability.device_generation != config.surface.device_generation) {
    result.error = DirectErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  std::size_t required_upload_bytes{};
  if (!checked_multiply(core::kMaximumScenePacketRecordsV1,
                        sizeof(core::ScenePacketRecordV1),
                        required_upload_bytes)) {
    result.error = DirectErrorV1::ResourceBudgetExceeded;
    return result;
  }
  if (driver_proposal.contract_version != kDirectWindowContractVersionV1 ||
      driver_proposal.capability_receipt_hash !=
          capability_validation.receipt_hash ||
      driver_proposal.device_generation != capability.device_generation ||
      driver_proposal.shader_module_hash == 0 ||
      driver_proposal.shader_module_hash != capability.shader_module_hash ||
      driver_proposal.pipeline_identity_hash == 0 ||
      driver_proposal.descriptor_layout_identity_hash == 0 ||
      driver_proposal.destination_format != config.surface.format ||
      driver_proposal.workgroup_x != kProceduralWorkgroupXv1 ||
      driver_proposal.workgroup_y != kProceduralWorkgroupYv1 ||
      driver_proposal.workgroup_z != kProceduralWorkgroupZv1 ||
      driver_proposal.record_capacity !=
          core::kMaximumScenePacketRecordsV1 ||
      driver_proposal.upload_capacity_bytes < required_upload_bytes ||
      driver_proposal.persistent_device_bytes == 0 ||
      driver_proposal.persistent_host_bytes == 0 ||
      driver_proposal.warmup_gpu_hash == 0 ||
      driver_proposal.warmup_gpu_hash != driver_proposal.warmup_cpu_hash ||
      !driver_proposal.persistent_resources ||
      !driver_proposal.warmup_sealed ||
      !driver_proposal.exact_warmup_parity ||
      !driver_proposal.steady_state_readback_disabled ||
      !driver_proposal.direct_swapchain_recording) {
    result.error = DirectErrorV1::InvalidDriverProposal;
    return result;
  }

  const bool consumer = config.profile == DirectProfileV1::Consumer;
  const std::size_t capability_device_budget = fraction_of(
      capability.device_local_budget_bytes,
      consumer ? config.budget.consumer_device_numerator
               : config.budget.prosumer_device_numerator,
      consumer ? config.budget.consumer_device_denominator
               : config.budget.prosumer_device_denominator);
  const std::size_t capability_host_budget = fraction_of(
      capability.host_visible_budget_bytes,
      consumer ? config.budget.consumer_host_numerator
               : config.budget.prosumer_host_numerator,
      consumer ? config.budget.consumer_host_denominator
               : config.budget.prosumer_host_denominator);
  const std::size_t governed_device_budget =
      config.budget.scheduler_device_cap_bytes == 0
          ? capability_device_budget
          : std::min(capability_device_budget,
                     config.budget.scheduler_device_cap_bytes);
  const std::size_t governed_host_budget =
      config.budget.scheduler_host_cap_bytes == 0
          ? capability_host_budget
          : std::min(capability_host_budget,
                     config.budget.scheduler_host_cap_bytes);
  if (driver_proposal.persistent_device_bytes > governed_device_budget ||
      driver_proposal.persistent_host_bytes > governed_host_budget) {
    result.error = DirectErrorV1::ResourceBudgetExceeded;
    return result;
  }

#if defined(LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY)
  const std::uint64_t binding =
      proposal_binding(capability, driver_proposal, config);
  if (admission == nullptr) {
    result.error = DirectErrorV1::AdmissionUnavailable;
    return result;
  }
  if (binding == 0 || admission->proposal_binding_ != binding ||
      admission->authority_nonce_ != kTestAdmissionAuthorityNonce) {
    result.error = DirectErrorV1::InvalidAdmission;
    return result;
  }
#else
  (void)admission;
  result.error = DirectErrorV1::AdmissionUnavailable;
  return result;
#endif

  try {
    auto impl = std::make_unique<DirectWindowRecorderV1::Impl>();
    impl->driver = std::move(driver);
    impl->driver_proposal = driver_proposal;
    impl->config = config;
    impl->session_identity = allocate_session_identity();
    impl->receipt.state = DirectLifecycleV1::Ready;
    impl->receipt.capability_receipt_hash =
        capability_validation.receipt_hash;
    impl->receipt.device_generation = config.surface.device_generation;
    impl->receipt.surface_generation = config.surface.surface_generation;
    impl->receipt.capability_device_budget_bytes = capability_device_budget;
    impl->receipt.governed_device_budget_bytes = governed_device_budget;
    impl->receipt.capability_host_budget_bytes = capability_host_budget;
    impl->receipt.governed_host_budget_bytes = governed_host_budget;
    impl->receipt.persistent_device_bytes =
        driver_proposal.persistent_device_bytes;
    impl->receipt.persistent_host_bytes =
        driver_proposal.persistent_host_bytes;
    result.recorder = std::unique_ptr<DirectWindowRecorderV1>(
        new DirectWindowRecorderV1(std::move(impl)));
  } catch (const std::bad_alloc &) {
    result.error = DirectErrorV1::ResourceBudgetExceeded;
    return result;
  } catch (...) {
    result.error = DirectErrorV1::InvalidConfiguration;
    return result;
  }
  result.error = DirectErrorV1::None;
  return result;
}

#if defined(LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY)
DirectDriverAdmissionV1 issue_test_only_direct_driver_admission_v1(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const UnverifiedDirectDriverProposalV1 &driver_proposal,
    const DirectConfigV1 &config) noexcept {
  return DirectDriverAdmissionV1(
      proposal_binding(capability, driver_proposal, config),
      kTestAdmissionAuthorityNonce);
}
#endif

}  // namespace latticewake::render::backends::vulkan::window_direct::v1
