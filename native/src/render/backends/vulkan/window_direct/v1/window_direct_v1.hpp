#pragma once

#include "platform/lpal/capability_v1.hpp"
#include "render/backends/vulkan/v1/scene_packet_backend_v1.hpp"
#include "render/core/render_graph_v2.hpp"
#include "render/core/scene_packet_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace latticewake::render::backends::vulkan::window_direct::v1 {

inline constexpr std::uint32_t kDirectWindowContractVersionV1 = 1;
inline constexpr std::size_t kDirectFramesInFlightV1 = 3;
inline constexpr std::uint32_t kProceduralWorkgroupXv1 = 8;
inline constexpr std::uint32_t kProceduralWorkgroupYv1 = 8;
inline constexpr std::uint32_t kProceduralWorkgroupZv1 = 1;
inline constexpr std::uint32_t kImageUsageStorageBitV1 = 1U << 3U;

using HandleV1 = std::uintptr_t;

enum class DirectErrorV1 : std::uint8_t {
  None = 0,
  InvalidConfiguration,
  InvalidCapabilityReceipt,
  InvalidDriverProposal,
  AdmissionUnavailable,
  InvalidAdmission,
  ResourceBudgetExceeded,
  InvalidWorkload,
  InvalidFrameIdentity,
  InvalidDestination,
  StaleFrame,
  Backpressure,
  Cancelled,
  DeadlineExceeded,
  RecordFailed,
  DriverContractViolation,
  StaleLease,
  ResizeRequired,
  SurfaceLost,
  DeviceLost,
};

enum class DirectProfileV1 : std::uint8_t {
  Consumer = 1,
  Prosumer = 2,
};

enum class DirectLifecycleV1 : std::uint8_t {
  Empty = 0,
  Ready,
  RecreatePending,
  SurfaceLost,
  DeviceLost,
};

enum class DriverRecordStatusV1 : std::uint8_t {
  Success = 0,
  Cancelled,
  DeadlineExceeded,
  OutOfDate,
  SurfaceLost,
  DeviceLost,
  Failed,
};

enum class RetirementStatusV1 : std::uint8_t {
  Complete = 0,
  OutOfDate,
  SurfaceLost,
  DeviceLost,
  Failed,
};

struct ExtentV1 final {
  std::uint32_t width{};
  std::uint32_t height{};

  friend bool operator==(const ExtentV1 &, const ExtentV1 &) = default;
};

// Memory limits are hardware-derived placement envelopes. They never cap
// canonical actors, worlds, dimensions, or gameplay simulation work.
struct DirectBudgetPolicyV1 final {
  std::size_t scheduler_device_cap_bytes{};
  std::size_t scheduler_host_cap_bytes{};
  std::uint32_t consumer_device_numerator{1};
  std::uint32_t consumer_device_denominator{64};
  std::uint32_t consumer_host_numerator{1};
  std::uint32_t consumer_host_denominator{128};
  std::uint32_t prosumer_device_numerator{1};
  std::uint32_t prosumer_device_denominator{32};
  std::uint32_t prosumer_host_numerator{1};
  std::uint32_t prosumer_host_denominator{64};
};

struct SurfaceBindingV1 final {
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  ExtentV1 extent{};
  std::uint32_t format{};
  std::uint32_t color_space{};
  std::uint32_t image_count{};
  std::uint32_t image_usage{};
  std::uint32_t present_layout{};
};

struct DirectConfigV1 final {
  DirectProfileV1 profile{DirectProfileV1::Consumer};
  DirectBudgetPolicyV1 budget{};
  SurfaceBindingV1 surface{};
};

// Receipt from the prewarmed Vulkan recorder owner. This bridge validates and
// consumes the receipt; it does not mint shader or pipeline admission.
struct UnverifiedDirectDriverProposalV1 final {
  std::uint32_t contract_version{kDirectWindowContractVersionV1};
  std::uint64_t capability_receipt_hash{};
  std::uint64_t device_generation{};
  std::uint64_t shader_module_hash{};
  std::uint64_t pipeline_identity_hash{};
  std::uint64_t descriptor_layout_identity_hash{};
  std::uint32_t destination_format{};
  std::uint32_t workgroup_x{kProceduralWorkgroupXv1};
  std::uint32_t workgroup_y{kProceduralWorkgroupYv1};
  std::uint32_t workgroup_z{kProceduralWorkgroupZv1};
  std::size_t record_capacity{};
  std::size_t upload_capacity_bytes{};
  std::size_t persistent_device_bytes{};
  std::size_t persistent_host_bytes{};
  std::size_t api_object_creations_after_warmup{};
  std::uint64_t warmup_gpu_hash{};
  std::uint64_t warmup_cpu_hash{};
  bool persistent_resources{};
  bool warmup_sealed{};
  bool exact_warmup_parity{};
  bool steady_state_readback_disabled{};
  bool direct_swapchain_recording{};
};

struct DirectRecordDriverV1;
struct DirectCreateResultV1;

// Production deliberately has no issuer yet. A future platform owner must
// bind an independently observed Vulkan generation, shader/pipeline identity,
// warm-up parity, memory accounting, and telemetry source into this opaque
// capability. Public proposal fields and hashes are consistency evidence only.
class DirectDriverAdmissionV1 final {
 public:
  DirectDriverAdmissionV1() = delete;

 private:
  explicit DirectDriverAdmissionV1(std::uint64_t proposal_binding,
                                   std::uint64_t authority_nonce) noexcept
      : proposal_binding_(proposal_binding), authority_nonce_(authority_nonce) {}

  [[maybe_unused]] std::uint64_t proposal_binding_{};
  [[maybe_unused]] std::uint64_t authority_nonce_{};

  friend struct DirectCreateResultV1;
  friend DirectCreateResultV1 create_direct_window_recorder_v1(
      DirectRecordDriverV1,
      const platform::lpal::CapabilityReceiptV1 &,
      const UnverifiedDirectDriverProposalV1 &,
      const DirectDriverAdmissionV1 *, DirectConfigV1) noexcept;
#if defined(LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY)
  friend DirectDriverAdmissionV1 issue_test_only_direct_driver_admission_v1(
      const platform::lpal::CapabilityReceiptV1 &,
      const UnverifiedDirectDriverProposalV1 &,
      const DirectConfigV1 &) noexcept;
#endif
};

// Identity copied from immutable derived presentation state. All fields are
// correlated against ScenePacketV1/ExecutableGraphV2 before a driver call.
// It carries no simulation pointer and grants no canonical mutation route.
struct DerivedFrameIdentityV1 final {
  std::uint64_t frame_id{};
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  std::uint64_t canonical_state_hash{};
  std::uint64_t projection_hash{};
  std::uint64_t packet_hash{};
  std::uint64_t graph_hash{};
  std::uint64_t camera_id{};
  std::uint64_t camera_revision{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
};

// Borrowed only for the synchronous record call. The caller retains ownership
// of the acquired image, view, and command buffer and owns submit/present.
struct AcquiredSwapchainImageV1 final {
  HandleV1 command_buffer{};
  HandleV1 image{};
  HandleV1 image_view{};
  std::uint32_t image_index{};
  std::uint32_t format{};
  std::uint32_t initial_layout{};
  ExtentV1 extent{};
  std::uint64_t acquire_serial{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
};

using CancelQueryV1 = bool (*)(void *) noexcept;

struct CancellationViewV1 final {
  CancelQueryV1 query{};
  void *context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

struct RecordDeadlineV1 final {
  std::uint64_t deadline_ns{};
};

struct DirectRecordRequestV1 final {
  DerivedFrameIdentityV1 identity{};
  AcquiredSwapchainImageV1 destination{};
  std::span<const core::ScenePacketRecordV1> records{};
  std::uint32_t accessibility_mode{};
  std::uint32_t dispatch_x{};
  std::uint32_t dispatch_y{};
  std::uint32_t dispatch_z{};
  std::uint8_t frame_slot{};
  std::uint64_t pipeline_identity_hash{};
  std::uint64_t descriptor_layout_identity_hash{};
  std::uint32_t final_layout{};
  RecordDeadlineV1 deadline{};
  CancellationViewV1 cancellation{};
};

// The driver echoes the immutable recipe and exposes allocation/readback
// counters around vkCmd* recording. A mismatch fails closed and retires the
// surface generation because an acquired image may be partially recorded.
struct DriverRecordResultV1 final {
  DriverRecordStatusV1 status{DriverRecordStatusV1::Failed};
  std::uint64_t frame_id{};
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  std::uint64_t canonical_state_hash{};
  std::uint64_t projection_hash{};
  std::uint64_t packet_hash{};
  std::uint64_t graph_hash{};
  std::uint64_t camera_id{};
  std::uint64_t camera_revision{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  std::uint64_t acquire_serial{};
  HandleV1 command_buffer{};
  HandleV1 destination_image{};
  HandleV1 destination_image_view{};
  std::uint32_t destination_image_index{};
  std::uint32_t destination_format{};
  std::uint32_t destination_initial_layout{};
  ExtentV1 destination_extent{};
  std::uint32_t accessibility_mode{};
  std::uint32_t record_count{};
  std::uint32_t dispatch_x{};
  std::uint32_t dispatch_y{};
  std::uint32_t dispatch_z{};
  std::uint32_t final_layout{};
  std::size_t uploaded_record_bytes{};
  std::size_t host_readback_bytes{};
  std::size_t api_object_creations_before{};
  std::size_t api_object_creations_after{};
  std::size_t persistent_device_bytes_after{};
  std::size_t persistent_host_bytes_after{};
  bool records_bound{};
  bool destination_transition_recorded{};
  bool admitted_pipeline_bound{};
  bool identity_constants_recorded{};
  bool dispatch_recorded{};
  bool present_transition_recorded{};
};

using RecordDirectCommandsV1 = DriverRecordResultV1 (*)(
    void *, const DirectRecordRequestV1 &) noexcept;
using MonotonicNowNsV1 = std::uint64_t (*)(void *) noexcept;

struct DirectRecordDriverV1 final {
  void *context{};
  RecordDirectCommandsV1 record{};
  MonotonicNowNsV1 now_ns{};
  std::shared_ptr<const void> lifetime_guard{};
};

struct DirectLeaseV1 final {
  std::uint64_t opaque{};
  std::uint64_t frame_id{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  std::uint8_t slot{};
};

// Session-issued after the existing ScenePacket Vulkan authority performs its
// complete validation. ScenePacketV1 is externally immutable, so the acquired
// image critical path can recheck this binding in O(1) without repeating the
// validator while a swapchain image is held.
class PreparedWorkloadV1 final {
 public:
  PreparedWorkloadV1() = default;

  [[nodiscard]] bool valid() const noexcept { return opaque_ != 0; }
  [[nodiscard]] std::uint64_t graph_hash() const noexcept {
    return graph_hash_;
  }

 private:
  std::uint64_t opaque_{};
  std::uintptr_t packet_identity_{};
  std::uint64_t source_generation_{};
  std::uint64_t simulation_tick_{};
  std::uint64_t canonical_state_hash_{};
  std::uint64_t projection_hash_{};
  std::uint64_t packet_hash_{};
  std::uint64_t graph_hash_{};
  std::uint64_t camera_id_{};
  std::uint64_t camera_revision_{};
  std::uint32_t width_{};
  std::uint32_t height_{};
  std::uint32_t record_count_{};
  std::uint32_t accessibility_mode_{};

  friend class DirectWindowRecorderV1;
};

struct PrepareResultV1 final {
  DirectErrorV1 error{DirectErrorV1::None};
  PreparedWorkloadV1 workload{};
  std::uint64_t validation_ns{};

  [[nodiscard]] bool ok() const noexcept {
    return error == DirectErrorV1::None && workload.valid();
  }
};

struct DirectFrameReceiptV1 final {
  DirectErrorV1 error{DirectErrorV1::None};
  DirectLeaseV1 lease{};
  std::uint64_t packet_hash{};
  std::uint64_t graph_hash{};
  std::size_t uploaded_record_bytes{};
  std::size_t host_readback_bytes{};
  std::size_t explicit_allocations_before{};
  std::size_t explicit_allocations_after{};
  std::uint64_t acquired_image_record_ns{};
  bool driver_called{};
  bool commands_recorded{};

  [[nodiscard]] bool ok() const noexcept {
    return error == DirectErrorV1::None && commands_recorded &&
           lease.opaque != 0;
  }
};

struct DirectSessionReceiptV1 final {
  std::uint32_t contract_version{kDirectWindowContractVersionV1};
  DirectLifecycleV1 state{DirectLifecycleV1::Empty};
  std::uint64_t capability_receipt_hash{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  std::size_t capability_device_budget_bytes{};
  std::size_t governed_device_budget_bytes{};
  std::size_t capability_host_budget_bytes{};
  std::size_t governed_host_budget_bytes{};
  std::size_t persistent_device_bytes{};
  std::size_t persistent_host_bytes{};
  std::size_t frames_in_flight{};
  std::uint64_t last_recorded_frame{};
  std::uint64_t last_retired_frame{};
  std::uint64_t last_acquire_serial{};
  std::size_t preflight_validation_calls{};
  std::uint64_t preflight_validation_ns{};
  std::size_t steady_state_record_calls{};
  std::size_t steady_state_allocation_attempts{};
  std::size_t steady_state_readback_bytes{};
  bool canonical_state_unchanged{true};
};

struct CpuReferenceSampleV1 final {
  DirectErrorV1 error{DirectErrorV1::None};
  std::uint32_t rgba{};

  [[nodiscard]] bool ok() const noexcept {
    return error == DirectErrorV1::None;
  }
};

[[nodiscard]] CpuReferenceSampleV1 procedural_cpu_reference_pixel_v1(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint32_t x, std::uint32_t y) noexcept;

[[nodiscard]] std::uint64_t procedural_cpu_reference_hash_v1(
    const core::ScenePacketV1 &packet,
    const core::ExecutableGraphV2 &graph) noexcept;

struct DirectCreateResultV1;

class DirectWindowRecorderV1 final {
 public:
  ~DirectWindowRecorderV1();
  DirectWindowRecorderV1(const DirectWindowRecorderV1 &) = delete;
  DirectWindowRecorderV1 &operator=(const DirectWindowRecorderV1 &) = delete;

  [[nodiscard]] bool ready() const noexcept;
  [[nodiscard]] const DirectSessionReceiptV1 &receipt() const noexcept;

  // Run before acquiring a swapchain image. This invokes the full existing
  // workload validator and returns a session-bound immutable packet identity.
  [[nodiscard]] PrepareResultV1 prepare_workload(
      const core::ScenePacketV1 &packet,
      const core::ExecutableGraphV2 &graph) noexcept;

  // O(1) validation path for an already prepared immutable packet. The caller
  // should use this overload after swapchain acquisition.
  [[nodiscard]] DirectFrameReceiptV1 record_prepared(
      const core::ScenePacketV1 &packet,
      const PreparedWorkloadV1 &prepared,
      const DerivedFrameIdentityV1 &identity,
      const AcquiredSwapchainImageV1 &destination,
      RecordDeadlineV1 deadline,
      CancellationViewV1 cancellation = {}) noexcept;

  // Convenience host-contract path. It prepares first, then records. Runtime
  // integration should keep the full validation outside image acquisition.
  [[nodiscard]] DirectFrameReceiptV1 record(
      const core::ScenePacketV1 &packet,
      const core::ExecutableGraphV2 &graph,
      const DerivedFrameIdentityV1 &identity,
      const AcquiredSwapchainImageV1 &destination,
      RecordDeadlineV1 deadline,
      CancellationViewV1 cancellation = {}) noexcept;

  [[nodiscard]] DirectErrorV1 retire(
      const DirectLeaseV1 &lease, RetirementStatusV1 status) noexcept;
  [[nodiscard]] DirectErrorV1 request_resize(ExtentV1 requested) noexcept;
  [[nodiscard]] DirectErrorV1 notify_surface_lost() noexcept;
  [[nodiscard]] DirectErrorV1 notify_device_lost() noexcept;

 private:
  struct Impl;
  [[nodiscard]] static PreparedWorkloadV1 make_prepared_workload(
      std::uint64_t session_identity, const core::ScenePacketV1 &packet,
      std::uint64_t graph_hash) noexcept;
  [[nodiscard]] static bool prepared_workload_matches(
      std::uint64_t session_identity, const core::ScenePacketV1 &packet,
      const PreparedWorkloadV1 &prepared) noexcept;
  explicit DirectWindowRecorderV1(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_{};

  friend struct DirectCreateResultV1;
  friend DirectCreateResultV1 create_direct_window_recorder_v1(
      DirectRecordDriverV1,
      const platform::lpal::CapabilityReceiptV1 &,
      const UnverifiedDirectDriverProposalV1 &,
      const DirectDriverAdmissionV1 *, DirectConfigV1) noexcept;
};

struct DirectCreateResultV1 final {
  DirectErrorV1 error{DirectErrorV1::None};
  std::unique_ptr<DirectWindowRecorderV1> recorder{};

  [[nodiscard]] bool ok() const noexcept {
    return error == DirectErrorV1::None && recorder != nullptr &&
           recorder->ready();
  }
};

[[nodiscard]] DirectCreateResultV1 create_direct_window_recorder_v1(
    DirectRecordDriverV1 driver,
    const platform::lpal::CapabilityReceiptV1 &capability,
    const UnverifiedDirectDriverProposalV1 &driver_proposal,
    const DirectDriverAdmissionV1 *admission,
    DirectConfigV1 config) noexcept;

#if defined(LATTICEWAKE_WINDOW_DIRECT_TEST_ONLY)
// Test fixture issuer only. Production targets must not define this macro or
// link an object that defines this symbol.
[[nodiscard]] DirectDriverAdmissionV1
issue_test_only_direct_driver_admission_v1(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const UnverifiedDirectDriverProposalV1 &driver_proposal,
    const DirectConfigV1 &config) noexcept;
#endif

}  // namespace latticewake::render::backends::vulkan::window_direct::v1
