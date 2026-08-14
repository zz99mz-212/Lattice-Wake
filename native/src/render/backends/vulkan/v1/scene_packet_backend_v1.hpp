#pragma once

#include "platform/lpal/capability_v1.hpp"
#include "platform/lpal/device_v1.hpp"
#include "platform/lpal/memory_v1.hpp"
#include "platform/lpal/sync_v1.hpp"
#include "render/core/render_graph_v2.hpp"
#include "render/core/scene_packet_v1.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace latticewake::render::backends::vulkan::v1 {

inline constexpr std::uint32_t kBackendContractVersionV1 = 1;
inline constexpr std::size_t kFrameRingSizeV1 =
    platform::lpal::kPersistentFrameContextCountV1;

enum class BackendErrorV1 : std::uint8_t {
  None = 0,
  InvalidConfiguration,
  InvalidShader,
  ShaderProvenanceMismatch,
  ShaderIdentityMismatch,
  InvalidPacket,
  InvalidGraph,
  LoaderUnavailable,
  UnsupportedLoader,
  DeviceUnavailable,
  UnsupportedDevice,
  ResourceBudgetExceeded,
  HostAllocationFailed,
  VulkanAllocationFailed,
  SubmissionFailed,
  DeadlineExceeded,
  Cancelled,
  Backpressure,
  StaleFrame,
  ResizeRequired,
  DeviceLost,
  VerificationFailed,
};

enum class FailureInjectionV1 : std::uint8_t {
  None = 0,
  DeviceLostBeforeSubmit,
  DeviceLostBeforePublish,
};

using CancelQueryV1 = bool (*)(void *) noexcept;

struct CancellationViewV1 final {
  CancelQueryV1 query{};
  void *context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

// A zero cap derives the budget solely from the selected memory heaps and the
// fraction. Nonzero caps let the scheduler narrow, but never expand, that
// capability-derived budget. These are presentation resource limits, not game
// rules or canonical population limits.
struct BudgetPolicyV1 final {
  std::size_t device_cap_bytes{};
  std::size_t host_cap_bytes{};
  std::uint32_t device_fraction_numerator{1};
  std::uint32_t device_fraction_denominator{32};
  std::uint32_t host_fraction_numerator{1};
  std::uint32_t host_fraction_denominator{64};
};

struct BackendConfigV1 final {
  std::string required_device_name{};
  BudgetPolicyV1 budget{};
  std::uint64_t wait_timeout_ns{UINT64_C(1'000'000'000)};
  std::uint64_t device_generation{1};
  FailureInjectionV1 failure_injection{FailureInjectionV1::None};
};

struct ShaderIdentityContractV1 final {
  std::uint32_t schema_version{1};
  std::string source_sha256{};
  std::string spirv_sha256{};
  std::string compiler_id{};
  std::string validator_id{};
  std::string target_env{};
  std::string entry_point{};
  std::uint32_t workgroup_x{};
  std::uint32_t workgroup_y{};
  std::uint32_t workgroup_z{};

  friend bool operator==(const ShaderIdentityContractV1 &,
                         const ShaderIdentityContractV1 &) = default;
};

[[nodiscard]] ShaderIdentityContractV1 expected_shader_identity_contract_v1();

[[nodiscard]] BackendErrorV1
validate_shader_identity_v1(std::span<const std::uint32_t> shader_words,
                            const ShaderIdentityContractV1 &identity) noexcept;

struct BackendTimingsV1 final {
  std::uint64_t loader_ns{};
  std::uint64_t instance_device_ns{};
  std::uint64_t pipeline_ns{};
  std::uint64_t resource_warmup_ns{};
  std::uint64_t verification_upload_ns{};
  std::uint64_t verification_submit_wait_ns{};
  std::uint64_t verification_readback_ns{};
  std::uint64_t verification_cpu_ns{};
  std::uint64_t total_initialization_ns{};
};

struct BackendReceiptV1 final {
  std::uint32_t contract_version{kBackendContractVersionV1};
  platform::lpal::CapabilityReceiptV1 capability{};
  platform::lpal::MemoryReceiptV1 memory{};
  platform::lpal::RuntimeCountersV1 runtime{};
  BackendTimingsV1 timings{};
  ShaderIdentityContractV1 shader_identity{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::size_t record_capacity{};
  std::size_t frame_ring_size{kFrameRingSizeV1};
  std::size_t api_allocation_calls{};
  std::uint64_t verification_gpu_hash{};
  std::uint64_t verification_cpu_hash{};
  bool persistent_resources{};
  bool warmup_sealed{};
  bool exact_warmup_parity{};
  bool steady_state_readback_disabled{};
  bool shader_identity_verified{};
};

struct FrameTimingV1 final {
  std::uint64_t upload_ns{};
  std::uint64_t record_ns{};
  std::uint64_t submit_wait_ns{};
  std::uint64_t total_ns{};
};

struct FrameReceiptV1 final {
  BackendErrorV1 error{BackendErrorV1::None};
  platform::lpal::SubmissionTokenV1 token{};
  FrameTimingV1 timing{};
  std::uint64_t packet_hash{};
  std::uint64_t graph_hash{};
  std::size_t explicit_allocations_before{};
  std::size_t explicit_allocations_after{};
  std::size_t steady_state_readback_bytes{};
  bool published{};

  [[nodiscard]] bool ok() const noexcept {
    return error == BackendErrorV1::None && published;
  }
};

// Opaque Vulkan presentation image. It remains owned by the backend and is
// stable only until release_frame() for the matching token. The layout value
// is the Vulkan numeric value for GENERAL. No canonical state can be reached
// through this handle.
struct PublishedImageV1 final {
  std::uintptr_t image{};
  std::uintptr_t image_view{};
  std::uint32_t format{};
  std::uint32_t layout{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint8_t slot{};
  std::uint64_t device_generation{};
  std::uint64_t frame_id{};

  [[nodiscard]] bool valid() const noexcept {
    return image != 0 && image_view != 0 && width != 0 && height != 0;
  }
};

struct WorkloadValidationV1 final {
  BackendErrorV1 error{BackendErrorV1::None};
  std::uint64_t recomputed_packet_hash{};
  std::uint64_t recomputed_graph_hash{};

  [[nodiscard]] bool ok() const noexcept {
    return error == BackendErrorV1::None;
  }
};

[[nodiscard]] WorkloadValidationV1
validate_workload_v1(const core::ScenePacketV1 &packet,
                     const core::ExecutableGraphV2 &graph) noexcept;

// Exact CPU definition of the owned procedural shader's primitive predicate.
// This is presentation parity behavior, never collision or gameplay authority.
[[nodiscard]] bool
procedural_record_covers_pixel_v1(const core::ScenePacketRecordV1 &record,
                                  std::int32_t x, std::int32_t y) noexcept;

struct BackendCreateResultV1;

class ScenePacketBackendV1 final {
public:
  ~ScenePacketBackendV1();

  ScenePacketBackendV1(const ScenePacketBackendV1 &) = delete;
  ScenePacketBackendV1 &operator=(const ScenePacketBackendV1 &) = delete;
  ScenePacketBackendV1(ScenePacketBackendV1 &&) = delete;
  ScenePacketBackendV1 &operator=(ScenePacketBackendV1 &&) = delete;

  [[nodiscard]] bool ready() const noexcept;
  [[nodiscard]] BackendErrorV1 initialization_error() const noexcept;
  [[nodiscard]] const BackendReceiptV1 &receipt() const noexcept;

  // Synchronous single-owner submission. Completion is generation-fenced and
  // publication order follows strictly increasing frame_id. The returned
  // image lease must be released; three unreleased frames cause backpressure.
  [[nodiscard]] FrameReceiptV1
  render(const core::ScenePacketV1 &packet,
         const core::ExecutableGraphV2 &graph, std::uint64_t frame_id,
         CancellationViewV1 cancellation = {}) noexcept;

  [[nodiscard]] PublishedImageV1
  published_image(const FrameReceiptV1 &frame) const noexcept;
  [[nodiscard]] BackendErrorV1
  release_frame(const FrameReceiptV1 &frame) noexcept;

private:
  struct Impl;
  explicit ScenePacketBackendV1(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_{};

  friend struct BackendCreateResultV1;
  friend BackendCreateResultV1 create_scene_packet_backend_v1(
      std::span<const std::uint32_t>, const ShaderIdentityContractV1 &,
      const core::ScenePacketV1 &, const core::ExecutableGraphV2 &,
      BackendConfigV1) noexcept;
};

struct BackendCreateResultV1 final {
  BackendErrorV1 error{BackendErrorV1::None};
  std::unique_ptr<ScenePacketBackendV1> backend{};

  [[nodiscard]] bool ok() const noexcept {
    return error == BackendErrorV1::None && backend != nullptr &&
           backend->ready();
  }
};

// The factory performs the only resource warm-up: dynamic loader, instance,
// physical/logical device, queue, command pool/buffers, storage buffers,
// images/memory/views, descriptors, fences, shader pipeline, and one exact
// GPU/CPU verification readback. A successful return seals all explicit
// allocation and disables readback for steady-state render().
[[nodiscard]] BackendCreateResultV1
create_scene_packet_backend_v1(std::span<const std::uint32_t> shader_words,
                               const ShaderIdentityContractV1 &shader_identity,
                               const core::ScenePacketV1 &warmup_packet,
                               const core::ExecutableGraphV2 &warmup_graph,
                               BackendConfigV1 config = {}) noexcept;

} // namespace latticewake::render::backends::vulkan::v1
