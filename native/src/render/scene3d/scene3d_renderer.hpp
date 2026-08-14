#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "projection/projection_frame.hpp"

// A deliberately small, CPU-only presentation consumer for projection frames.
// It owns neither a simulation nor a projection publication: a caller acquires
// a published ProjectionFrameV1 and this module copies the disclosed records.
namespace latticewake::render::scene3d {

constexpr std::size_t kMaximumSceneRecords =
    projection::kMaximumProjectionSegments + projection::kMaximumProjectionActors +
    projection::kMaximumProjectionCues + projection::kMaximumPortalPreviews;
constexpr std::uint32_t kMaximumFragmentsPerPixel = 8;

enum class Scene3dError : std::uint8_t {
  None = 0,
  FrameUnavailable,
  InvalidFrame,
  InvalidCamera,
  InvalidTier,
  TargetMismatch,
  BufferTooSmall,
  Cancelled,
  WorkBudgetExceeded,
};

enum class ResolutionTier : std::uint8_t {
  Full = 0,          // 1280 x 720: full procedural silhouettes and particles.
  Balanced = 1,      // 960 x 540: intended consumer default.
  Performance = 2,   // 640 x 360: lower geometry/particle detail.
  Accessibility = 3, // 640 x 360: high-contrast procedural patterns.
};

enum class CameraProjection : std::uint8_t { Orthographic = 0, Perspective = 1 };
enum class CameraView : std::uint8_t {
  ForwardComfort = 0,   // visible X/Y plane, Z is depth.
  IsometricComfort = 1, // fixed, no-roll isometric view.
};

struct Resolution final {
  std::uint32_t width{};
  std::uint32_t height{};
};

[[nodiscard]] constexpr Resolution resolution_for(ResolutionTier tier) noexcept {
  switch (tier) {
    case ResolutionTier::Full:
      return {1280, 720};
    case ResolutionTier::Balanced:
      return {960, 540};
    case ResolutionTier::Performance:
    case ResolutionTier::Accessibility:
      return {640, 360};
  }
  return {};
}

// The deliberately narrow range prevents sudden wide-angle distortion,
// camera roll, and near-plane motion sickness. Orientation is selected from
// two fixed comfort views, so canonical coordinates never become a free-look
// camera-control side channel.
struct Camera3d final {
  CameraProjection projection{CameraProjection::Perspective};
  CameraView view{CameraView::ForwardComfort};
  std::uint16_t field_of_view_degrees{70}; // valid range: [55, 90]
  std::uint16_t near_plane_units{1};       // valid range: [1, 8]
  std::uint16_t far_plane_units{96};       // valid range: [16, 256]
  std::uint16_t orthographic_span_units{64}; // valid range: [16, 96]
};

// All buffers are caller-owned. The renderer writes only the staging buffers
// until success, then copies whole rows/depth planes to the visible target.
// Thus malformed input and cancellation cannot partly present a scene.
struct Scene3dTarget final {
  std::uint8_t* rgba{};
  std::size_t rgba_bytes{};
  std::size_t rgba_row_stride{};
  std::uint8_t* staging_rgba{};
  std::size_t staging_rgba_bytes{};
  std::size_t staging_rgba_row_stride{};
  std::uint32_t* depth{};
  std::size_t depth_count{};
  std::uint32_t* staging_depth{};
  std::size_t staging_depth_count{};
  std::uint32_t width{};
  std::uint32_t height{};
};

using CancelQuery = bool (*)(void*) noexcept;
struct CancellationView final {
  CancelQuery query{};
  void* context{};
  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

// A presentation-owned immutable snapshot. It deliberately copies the exact
// projection records rather than retaining a pointer to ProjectionFrameV1.
struct Scene3dFrameV1 final {
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  std::uint64_t canonical_state_hash{}; // correlation only, never interpreted.
  std::uint64_t projection_hash{};
  projection::OrderedFrame3V1 selected_frame{};
  std::size_t segment_count{};
  std::size_t actor_count{};
  std::size_t cue_count{};
  std::size_t portal_preview_count{};
  std::array<projection::ProjectedSegmentV1, projection::kMaximumProjectionSegments>
      segments{};
  std::array<projection::ProjectedActorV1, projection::kMaximumProjectionActors>
      actors{};
  std::array<projection::ProjectedCueV1, projection::kMaximumProjectionCues> cues{};
  std::array<projection::ProjectedPortalPreviewV1,
             projection::kMaximumPortalPreviews>
      portal_previews{};
};

[[nodiscard]] Scene3dError copy_projection_payload_v1(
    const projection::ProjectionPayloadV1& source, Scene3dFrameV1& destination) noexcept;
[[nodiscard]] Scene3dError snapshot_projection_frame_v1(
    const projection::ProjectionFrameV1& source, std::uint64_t expected_generation,
    Scene3dFrameV1& destination) noexcept;

struct Scene3dStats final {
  std::size_t submitted_records{};
  std::size_t visible_records{};
  std::size_t culled_records{};
  std::size_t shaded_fragments{};
  std::size_t projected_overlap_count{};
  std::uint64_t rgba_hash{};
  bool reduced_fidelity{};
  bool accessibility_patterns{};
  std::uint8_t visible_components_consumed{};
};

struct Scene3dReceipt final {
  Scene3dError error{Scene3dError::None};
  Scene3dStats stats{};
  [[nodiscard]] bool ok() const noexcept { return error == Scene3dError::None; }
};

// This is metadata, not a runnable shader. A SPIR-V path must remain disabled
// until it has bitwise CPU-frame parity and device measurements.
struct SpirvParityGate final {
  std::uint32_t contract_version{1};
  bool shader_present{false};
  bool parity_verified{false};
  bool dispatch_permitted{false};
};
inline constexpr SpirvParityGate kSpirvParityGateV1{};

// Fixed capacity avoids allocations while rendering. It is presentation-only
// bookkeeping and intentionally exposes no canonical object pointer.
struct Scene3dSortItem final {
  std::uint32_t depth{};
  std::uint16_t index{};
  std::uint8_t kind{};
};

class CpuScene3dRenderer final {
 public:
  // O(P log P + pixels * bounded fragments): P is at most 704 copied records;
  // each primitive is capped in screen area and depth-tested in caller storage.
  [[nodiscard]] Scene3dReceipt render(const Scene3dFrameV1& frame,
                                      ResolutionTier tier, const Camera3d& camera,
                                      const Scene3dTarget& target,
                                      CancellationView cancellation = {}) noexcept;

 private:
  std::array<Scene3dSortItem, kMaximumSceneRecords> items_{};
};

} // namespace latticewake::render::scene3d
