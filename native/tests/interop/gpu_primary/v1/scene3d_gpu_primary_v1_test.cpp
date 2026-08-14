#include "interop/gpu_primary/v1/scene3d_gpu_primary_v1.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

using namespace latticewake::render::scene3d;

latticewake::projection::ProjectedPointV1 point(std::int64_t x, std::int64_t y,
                                                std::int64_t z) {
  latticewake::projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

Scene3dFrameV1 frame() {
  Scene3dFrameV1 result{};
  result.source_generation = 7;
  result.simulation_tick = 11;
  result.canonical_state_hash = 13;
  result.projection_hash = 17;
  result.segment_count = 1;
  result.segments[0].segment_id = 101;
  result.segments[0].endpoint_a = point(-8, -3, 0);
  result.segments[0].endpoint_b = point(8, -3, 0);
  result.actor_count = 1;
  result.actors[0].actor_id = 201;
  result.actors[0].actor_type_id = 1;
  result.actors[0].position = point(0, 0, 8);
  return result;
}

// This is the exact 304-record Balanced workload recorded in
// benchmarks/render/scene3d/rx6600_scene3d_negative_receipt.json.  Keep the
// construction here, rather than loading the mutable benchmark receipt, so a
// test run proves that the bridge rejects the same immutable frame shape that
// was measured on the named device.
Scene3dFrameV1 rx6600_receipted_workload() {
  Scene3dFrameV1 result{};
  result.source_generation = 101;
  result.simulation_tick = 1009;
  result.canonical_state_hash = 65537;
  result.projection_hash = 65539;
  result.segment_count = 128;
  for (std::size_t index = 0; index < result.segment_count; ++index) {
    auto& record = result.segments[index];
    record.segment_id = 1000U + static_cast<std::uint32_t>(index);
    const auto signed_index = static_cast<std::int64_t>(index);
    record.endpoint_a = point((signed_index * 7) % 48 - 24,
                              (signed_index * 11) % 36 - 18,
                              (signed_index * 13) % 48 - 20);
    record.endpoint_b = point((signed_index * 17) % 48 - 24,
                              (signed_index * 19) % 36 - 18,
                              (signed_index * 23) % 48 - 20);
  }
  result.actor_count = 96;
  for (std::size_t index = 0; index < result.actor_count; ++index) {
    auto& record = result.actors[index];
    record.actor_id = 2000U + static_cast<std::uint32_t>(index);
    record.actor_type_id = static_cast<std::uint32_t>(index % 7U);
    const auto signed_index = static_cast<std::int64_t>(index);
    record.position = point((signed_index * 29) % 52 - 26,
                            (signed_index * 31) % 40 - 20,
                            (signed_index * 37) % 52 - 22);
  }
  result.cue_count = 64;
  for (std::size_t index = 0; index < result.cue_count; ++index) {
    auto& record = result.cues[index];
    record.cue_id = 3000U + static_cast<std::uint32_t>(index);
    record.severity_basis_points =
        static_cast<std::uint32_t>((index % 5U) * 2500U);
    const auto signed_index = static_cast<std::int64_t>(index);
    record.position = point((signed_index * 41) % 44 - 22,
                            (signed_index * 43) % 32 - 16,
                            (signed_index * 47) % 48 - 20);
  }
  result.portal_preview_count = 16;
  for (std::size_t index = 0; index < result.portal_preview_count; ++index) {
    auto& record = result.portal_previews[index];
    record.preview_id = 4000U + static_cast<std::uint32_t>(index);
    const auto signed_index = static_cast<std::int64_t>(index);
    record.source = point((signed_index * 5) % 32 - 16,
                          (signed_index * 7) % 24 - 12,
                          (signed_index * 11) % 40 - 16);
  }
  return result;
}

struct Buffers final {
  explicit Buffers(ResolutionTier tier = ResolutionTier::Performance)
      : resolution(resolution_for(tier)),
        rgba(static_cast<std::size_t>(resolution.width) * resolution.height *
                 4U,
             UINT8_C(0xa5)),
        staging_rgba(rgba.size(), UINT8_C(0x5a)),
        depth(static_cast<std::size_t>(resolution.width) * resolution.height,
              UINT32_C(0xeeeeeeee)),
        staging_depth(depth.size(), UINT32_C(0xdddddddd)) {}

  [[nodiscard]] Scene3dTarget target() {
    const std::size_t row_bytes =
        static_cast<std::size_t>(resolution.width) * 4U;
    return {.rgba = rgba.data(),
            .rgba_bytes = rgba.size(),
            .rgba_row_stride = row_bytes,
            .staging_rgba = staging_rgba.data(),
            .staging_rgba_bytes = staging_rgba.size(),
            .staging_rgba_row_stride = row_bytes,
            .depth = depth.data(),
            .depth_count = depth.size(),
            .staging_depth = staging_depth.data(),
            .staging_depth_count = staging_depth.size(),
            .width = resolution.width,
            .height = resolution.height};
  }

  Resolution resolution{};
  std::vector<std::uint8_t> rgba{};
  std::vector<std::uint8_t> staging_rgba{};
  std::vector<std::uint32_t> depth{};
  std::vector<std::uint32_t> staging_depth{};
};

bool cancel(void*) noexcept { return true; }

}  // namespace

int main() {
  const Scene3dFrameV1 source = frame();
  const Camera3d camera{};
  Buffers expected{};
  CpuScene3dRenderer cpu{};
  const Scene3dReceipt cpu_result = cpu.render(
      source, ResolutionTier::Performance, camera, expected.target());
  assert(cpu_result.ok());

  latticewake::interop::gpu_primary::v1::Scene3dGpuPrimaryV1 bridge{};
  Buffers actual{};
  const auto result = bridge.render(source, ResolutionTier::Performance, camera,
                                    actual.target());
  assert(result.receipt.ok());
  assert(!result.spirv_dispatched);
  assert(result.receipt.stats.rgba_hash == cpu_result.stats.rgba_hash);
  assert(actual.rgba == expected.rgba);
  assert(actual.depth == expected.depth);

  // The sole checked-in RX6600 receipt measured this exact workload at
  // 960x540 / Balanced. It established output parity, but its
  // compile-amortized GPU p95 (112460353 ns) is slower than the CPU p95
  // (6261354 ns), so the bridge must keep it on CPU even where the workload
  // itself is not stale.
  constexpr ResolutionTier kReceiptedTier = ResolutionTier::Balanced;
  const Scene3dFrameV1 receipted = rx6600_receipted_workload();
  assert(receipted.segment_count + receipted.actor_count +
             receipted.cue_count + receipted.portal_preview_count ==
         304U);
  Buffers receipted_expected{kReceiptedTier};
  const Scene3dReceipt receipted_cpu = cpu.render(
      receipted, kReceiptedTier, camera, receipted_expected.target());
  assert(receipted_cpu.ok());
  Buffers receipted_actual{kReceiptedTier};
  const auto receipted_result = bridge.render(
      receipted, kReceiptedTier, camera, receipted_actual.target());
  assert(receipted_result.receipt.ok());
  assert(!receipted_result.spirv_dispatched);
  assert(receipted_result.receipt.stats.rgba_hash ==
         receipted_cpu.stats.rgba_hash);
  assert(receipted_actual.rgba == receipted_expected.rgba);
  assert(receipted_actual.depth == receipted_expected.depth);

  Buffers cancelled{};
  const auto before_rgba = cancelled.rgba;
  const auto before_depth = cancelled.depth;
  const auto cancelled_result =
      bridge.render(source, ResolutionTier::Performance, camera,
                    cancelled.target(), CancellationView{cancel, nullptr});
  assert(cancelled_result.receipt.error == Scene3dError::Cancelled);
  assert(!cancelled_result.spirv_dispatched);
  assert(cancelled.rgba == before_rgba);
  assert(cancelled.depth == before_depth);

  std::cout << "Scene3D GPU-primary v1 host tests passed\n";
  return 0;
}
