#pragma once

#include "render/scene3d/scene3d_renderer.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace latticewake::render::scene3d::vulkan {

// Scene3D remains a presentation consumer.  These errors describe only the
// optional Vulkan candidate and never alter simulation or projection state.
enum class Scene3dVulkanError : std::uint8_t {
  None = 0,
  Unavailable,
  InvalidShader,
  UnsupportedDevice,
  InvalidInput,
  ResourceLimit,
  AllocationFailed,
  SubmissionFailed,
  DeadlineExceeded,
  Cancelled,
  DeviceLost,
};

enum class FailureInjection : std::uint8_t {
  None = 0,
  DeviceLostBeforeSubmit,
  DeviceLostBeforeCommit,
};

enum class Scene3dRenderPath : std::uint8_t {
  CpuReference = 0,
  VulkanCandidate,
  CpuFallback,
};

// Records expand only into the CPU visual grammar's bounded screen-space
// primitives. Pattern cues are the largest expansion: nine glyph discs plus
// three finite severity particles.
constexpr std::size_t kMaximumScene3dGpuPrimitives =
    projection::kMaximumProjectionSegments * 2U +
    projection::kMaximumProjectionActors * 4U +
    projection::kMaximumProjectionCues * 12U +
    projection::kMaximumPortalPreviews * 4U;

struct Scene3dVulkanLimits final {
  std::size_t max_primitives{kMaximumScene3dGpuPrimitives};
  std::size_t max_pixels{1280U * 720U};
  std::size_t max_device_bytes{32U * 1024U * 1024U};
  std::uint64_t wait_timeout_ns{1'000'000'000ULL};
};

struct Scene3dVulkanConfig final {
  Scene3dVulkanLimits limits{};
  std::string required_device_name{};
#if defined(_WIN32)
  std::string loader_library_name{"vulkan-1.dll"};
#elif defined(__APPLE__)
  std::string loader_library_name{"libvulkan.1.dylib"};
#else
  std::string loader_library_name{"libvulkan.so.1"};
#endif
  FailureInjection failure_injection{FailureInjection::None};
};

struct CapabilityReceipt final {
  bool available{};
  bool shader_float64{};
  bool shader_int64{};
  bool shader_buffer_int64_atomics{};
  std::uint32_t loader_api_version{};
  std::uint32_t device_api_version{};
  std::uint32_t vendor_id{};
  std::uint32_t device_id{};
  std::uint32_t driver_version{};
  std::uint32_t queue_family{};
  std::uint64_t max_storage_buffer_range{};
  std::uint64_t module_hash{};
  std::string device_name{};
  std::string driver_name{};
  std::string driver_info{};
};

struct TimingReceipt final {
  std::uint64_t initialization_ns{};
  std::uint64_t projection_pack_upload_ns{};
  std::uint64_t dispatch_sync_ns{};
  std::uint64_t readback_verify_ns{};
  std::uint64_t total_path_ns{};
  std::size_t input_bytes{};
  std::size_t host_bytes_peak{};
  std::size_t device_bytes_peak{};
  std::size_t readback_bytes{};
};

struct Scene3dVulkanResult final {
  Scene3dVulkanError error{Scene3dVulkanError::None};
  Scene3dStats stats{};
  TimingReceipt timing{};
  // Candidate produced both buffers. Exact CPU parity is established only by
  // an external matched device receipt, never self-certified by this flag.
  bool output_contract_complete{};
  // shaded_fragments is CPU-renderer telemetry rather than framebuffer state.
  // The parallel atomic raster does not claim deterministic parity for that
  // counter; all other fields in stats are computed from immutable input.
  bool shaded_fragment_telemetry_complete{};
  bool committed{};

  [[nodiscard]] bool ok() const noexcept {
    return error == Scene3dVulkanError::None && output_contract_complete &&
           committed;
  }
};

// Promotion evidence is valid for one exact shader/device/workload/camera and
// tier.  It is intentionally not a portable "GPU enabled" switch.
struct PlacementEvidence final {
  std::uint32_t schema_version{1};
  std::uint64_t device_key{};
  std::uint64_t module_hash{};
  std::uint64_t workload_hash{};
  ResolutionTier tier{ResolutionTier::Performance};
  Camera3d camera{};
  std::size_t sample_count{};
  std::uint64_t cpu_total_path_p95_ns{};
  std::uint64_t gpu_total_path_p95_ns{};
  bool exact_rgba_depth_parity{};
  bool includes_compile_warmup_upload_sync_readback{};
};

[[nodiscard]] std::uint64_t
capability_device_key(const CapabilityReceipt& receipt) noexcept;

[[nodiscard]] std::uint64_t scene3d_workload_key(
    const Scene3dFrameV1& frame, ResolutionTier tier,
    const Camera3d& camera) noexcept;

[[nodiscard]] bool admits_vulkan(
    const CapabilityReceipt& capability, const PlacementEvidence& evidence,
    const Scene3dFrameV1& frame, ResolutionTier tier,
    const Camera3d& camera) noexcept;

class Scene3dVulkanRenderer final {
 public:
  // shader_words must be generated from shaders/render/scene3d.comp for
  // Vulkan 1.3.  Source words are consumed only during construction.
  explicit Scene3dVulkanRenderer(
      std::span<const std::uint32_t> shader_words,
      Scene3dVulkanConfig config = {});
  ~Scene3dVulkanRenderer();

  Scene3dVulkanRenderer(const Scene3dVulkanRenderer&) = delete;
  Scene3dVulkanRenderer& operator=(const Scene3dVulkanRenderer&) = delete;

  [[nodiscard]] bool available() const noexcept;
  [[nodiscard]] Scene3dVulkanError initialization_error() const noexcept;
  [[nodiscard]] const CapabilityReceipt& capability() const noexcept;

  // Synchronous single-owner candidate.  Device output is read into private
  // host storage and both caller-visible buffers are committed only after the
  // final cancellation/device-loss checks.
  [[nodiscard]] Scene3dVulkanResult render(
      const Scene3dFrameV1& frame, ResolutionTier tier,
      const Camera3d& camera, const Scene3dTarget& target,
      CancellationView cancellation = {});

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct Scene3dDispatchResult final {
  Scene3dReceipt result{};
  Scene3dVulkanError accelerator_error{Scene3dVulkanError::None};
  Scene3dRenderPath path{Scene3dRenderPath::CpuReference};
  TimingReceipt accelerator_timing{};
  bool accelerated_rgba_depth_exact{};
  bool accelerated_stats_complete{};
};

// CPU is selected for absent/stale/slower evidence.  Candidate failure is
// atomic and triggers the same immutable frame through the CPU renderer.
[[nodiscard]] Scene3dDispatchResult render_with_fallback(
    Scene3dVulkanRenderer& candidate, CpuScene3dRenderer& cpu,
    const PlacementEvidence& evidence, const Scene3dFrameV1& frame,
    ResolutionTier tier, const Camera3d& camera, const Scene3dTarget& target,
    CancellationView cancellation = {});

} // namespace latticewake::render::scene3d::vulkan
