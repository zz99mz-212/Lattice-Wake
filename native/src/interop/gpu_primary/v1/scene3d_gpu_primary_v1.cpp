#include "interop/gpu_primary/v1/scene3d_gpu_primary_v1.hpp"

#if defined(LATTICEWAKE_SCENE3D_GPU_PRIMARY_V1_VULKAN)
#include <array>
#include <cstdint>
#include <span>

#include "render/backends/vulkan/scene3d_vulkan.hpp"
#include "scene3d_spirv_v1.hpp"
#endif

namespace latticewake::interop::gpu_primary::v1 {

using render::scene3d::Camera3d;
using render::scene3d::CancellationView;
using render::scene3d::ResolutionTier;
using render::scene3d::Scene3dFrameV1;
using render::scene3d::Scene3dTarget;

struct Scene3dGpuPrimaryV1::Impl final {
#if defined(LATTICEWAKE_SCENE3D_GPU_PRIMARY_V1_VULKAN)
  Impl()
      : candidate(
            std::span<const std::uint32_t>{embedded::kScene3dSpirvWordsV1}, [] {
              render::scene3d::vulkan::Scene3dVulkanConfig config{};
              // The only checked-in matched placement receipt is for this
              // named consumer device. Other devices remain CPU until they
              // have their own exact capability and timing receipt.
              config.required_device_name = "AMD Radeon RX 6600";
              return config;
            }()) {}

  render::scene3d::vulkan::Scene3dVulkanRenderer candidate;
#endif
};

namespace {

#if defined(LATTICEWAKE_SCENE3D_GPU_PRIMARY_V1_VULKAN)
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kRx6600DeviceKey = UINT64_C(5900580220546785679);
constexpr std::uint64_t kScene3dModuleHash = UINT64_C(4069627466605329498);
constexpr std::uint64_t kBalancedWorkloadHash =
    UINT64_C(12156704190724517220);
constexpr std::uint64_t kCpuTotalPathP95Ns = UINT64_C(6261354);
constexpr std::uint64_t kGpuCompileAmortizedTotalPathP95Ns =
    UINT64_C(112460353);

[[nodiscard]] constexpr std::uint64_t embedded_module_hash() noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::uint32_t word : embedded::kScene3dSpirvWordsV1) {
    for (std::size_t byte = 0; byte < sizeof(word); ++byte) {
      hash ^= static_cast<std::uint8_t>(word >> (byte * 8U));
      hash *= kFnvPrime;
    }
  }
  return hash;
}

static_assert(embedded_module_hash() == kScene3dModuleHash,
              "embedded Scene3D SPIR-V must match its placement receipt");

[[nodiscard]] render::scene3d::vulkan::PlacementEvidence
rx6600_fail_closed_placement_receipt() noexcept {
  using render::scene3d::vulkan::PlacementEvidence;
  PlacementEvidence evidence{};
  evidence.schema_version = 1;
  evidence.device_key = kRx6600DeviceKey;
  evidence.module_hash = kScene3dModuleHash;
  evidence.workload_hash = kBalancedWorkloadHash;
  evidence.tier = ResolutionTier::Balanced;
  evidence.camera = Camera3d{};
  evidence.sample_count = 100;
  evidence.cpu_total_path_p95_ns = kCpuTotalPathP95Ns;
  evidence.gpu_total_path_p95_ns = kGpuCompileAmortizedTotalPathP95Ns;
  evidence.exact_rgba_depth_parity = true;
  evidence.includes_compile_warmup_upload_sync_readback = true;
  return evidence;
}
#endif

}  // namespace

Scene3dGpuPrimaryV1::Scene3dGpuPrimaryV1() : impl_(std::make_unique<Impl>()) {}

Scene3dGpuPrimaryV1::~Scene3dGpuPrimaryV1() = default;

RenderResultV1 Scene3dGpuPrimaryV1::render(const Scene3dFrameV1& frame,
                                           ResolutionTier tier,
                                           const Camera3d& camera,
                                           const Scene3dTarget& target,
                                           CancellationView cancellation) {
#if defined(LATTICEWAKE_SCENE3D_GPU_PRIMARY_V1_VULKAN)
  const auto dispatched = render::scene3d::vulkan::render_with_fallback(
      impl_->candidate, cpu_, rx6600_fail_closed_placement_receipt(), frame,
      tier, camera, target, cancellation);
  return RenderResultV1{
      .receipt = dispatched.result,
      .spirv_dispatched =
          dispatched.path ==
          render::scene3d::vulkan::Scene3dRenderPath::VulkanCandidate};
#else
  return RenderResultV1{
      .receipt = cpu_.render(frame, tier, camera, target, cancellation),
      .spirv_dispatched = false};
#endif
}

}  // namespace latticewake::interop::gpu_primary::v1
