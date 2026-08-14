#pragma once

#include <memory>

#include "render/scene3d/scene3d_renderer.hpp"

namespace latticewake::interop::gpu_primary::v1 {

struct RenderResultV1 final {
  render::scene3d::Scene3dReceipt receipt{};
  bool spirv_dispatched{};
};

// Single-owner presentation consumer. The CPU renderer is the correctness
// baseline. When compiled with the optional Vulkan candidate, its device and
// shader live for this object's lifetime rather than being rebuilt per frame.
class Scene3dGpuPrimaryV1 final {
 public:
  Scene3dGpuPrimaryV1();
  ~Scene3dGpuPrimaryV1();

  Scene3dGpuPrimaryV1(const Scene3dGpuPrimaryV1&) = delete;
  Scene3dGpuPrimaryV1& operator=(const Scene3dGpuPrimaryV1&) = delete;

  [[nodiscard]] RenderResultV1 render(
      const render::scene3d::Scene3dFrameV1& frame,
      render::scene3d::ResolutionTier tier,
      const render::scene3d::Camera3d& camera,
      const render::scene3d::Scene3dTarget& target,
      render::scene3d::CancellationView cancellation = {});

 private:
  struct Impl;
  render::scene3d::CpuScene3dRenderer cpu_{};
  std::unique_ptr<Impl> impl_{};
};

}  // namespace latticewake::interop::gpu_primary::v1
