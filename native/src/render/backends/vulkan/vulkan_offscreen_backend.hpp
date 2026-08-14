#pragma once

#include "render/core/render_core.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace latticewake::render::vulkan {

enum class VulkanError : std::uint8_t {
  None,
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
  ParityMismatch,
};

enum class FailureInjection : std::uint8_t {
  None,
  DeviceLostBeforeSubmit,
  DeviceLostBeforeCommit,
};

enum class RenderPath : std::uint8_t {
  CpuReference,
  VulkanCandidate,
  CpuFallback,
};

struct VulkanLimits final {
  std::uint32_t width{320};
  std::uint32_t height{180};
  std::size_t max_records{4096};
  std::size_t max_fragments{16U * 1024U * 1024U};
  std::size_t max_device_bytes{16U * 1024U * 1024U};
  std::uint64_t wait_timeout_ns{1'000'000'000ULL};
};

struct VulkanConfig final {
  VulkanLimits limits{};
  std::string required_device_name{};
  FailureInjection failure_injection{FailureInjection::None};
};

struct CapabilityReceipt final {
  bool available{};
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
  std::uint64_t upload_ns{};
  std::uint64_t submit_wait_ns{};
  std::uint64_t readback_ns{};
  std::uint64_t total_path_ns{};
  std::size_t input_bytes{};
  std::size_t host_bytes_peak{};
  std::size_t device_bytes_peak{};
  std::size_t readback_bytes{};
};

struct VulkanRenderResult final {
  VulkanError error{VulkanError::None};
  core::RenderStats stats{};
  TimingReceipt timing{};
  bool committed{};

  [[nodiscard]] bool ok() const noexcept {
    return error == VulkanError::None && committed;
  }
};

// A promotion receipt is valid only for the exact device, driver, module and
// fixed workload represented by the measurement. CPU wins ties and incomplete
// evidence. The renderer never self-promotes from capability alone.
struct PlacementEvidence final {
  std::uint32_t schema_version{1};
  std::uint64_t device_key{};
  std::uint64_t module_hash{};
  std::uint64_t workload_hash{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::size_t record_count{};
  std::size_t sample_count{};
  std::uint64_t cpu_total_path_p95_ns{};
  std::uint64_t gpu_total_path_p95_ns{};
  bool exact_rgba_parity{};
  bool includes_compile_warmup_upload_sync_readback{};
};

[[nodiscard]] std::uint64_t
capability_device_key(const CapabilityReceipt &receipt) noexcept;

[[nodiscard]] std::uint64_t
frame_workload_key(const core::FrameInput &frame) noexcept;

[[nodiscard]] bool admits_vulkan(const CapabilityReceipt &capability,
                                 const PlacementEvidence &evidence,
                                 const core::FrameInput &frame) noexcept;

class VulkanOffscreenRenderer final {
public:
  // shader_words must be a validated Vulkan 1.3 SPIR-V module generated from
  // shaders/render/rect_raster.comp. The module is copied during construction.
  VulkanOffscreenRenderer(std::span<const std::uint32_t> shader_words,
                          VulkanConfig config = {});
  ~VulkanOffscreenRenderer();

  VulkanOffscreenRenderer(const VulkanOffscreenRenderer &) = delete;
  VulkanOffscreenRenderer &operator=(const VulkanOffscreenRenderer &) = delete;

  [[nodiscard]] bool available() const noexcept;
  [[nodiscard]] VulkanError initialization_error() const noexcept;
  [[nodiscard]] const CapabilityReceipt &capability() const noexcept;

  // Single-owner synchronous candidate execution. Input and output do not
  // alias device memory. The caller target is committed only after completion,
  // cancellation checks and exact output hashing.
  [[nodiscard]] VulkanRenderResult
  render(const core::FrameInput &frame, const core::ImageTarget &target,
         core::CancellationView cancellation = {});

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct DispatchResult final {
  core::RenderResult result{};
  VulkanError accelerator_error{VulkanError::None};
  RenderPath path{RenderPath::CpuReference};
  TimingReceipt accelerator_timing{};
};

// The CPU renderer remains the correctness baseline. A failed/cancelled/stale
// Vulkan candidate is discarded and the same immutable input is rerun on CPU.
[[nodiscard]] DispatchResult render_with_fallback(
    VulkanOffscreenRenderer &candidate, core::CpuReferenceRenderer &cpu,
    const PlacementEvidence &evidence, const core::FrameInput &frame,
    const core::ImageTarget &target, core::CancellationView cancellation = {});

} // namespace latticewake::render::vulkan
