#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "projection/projection_frame.hpp"
#include "render/core/render_core.hpp"
#include "sim/tick/simulation.hpp"

namespace latticewake::render::adapters {

constexpr std::uint32_t kD4SliceWidth = 320;
constexpr std::uint32_t kD4SliceHeight = 180;
constexpr std::size_t kD4SliceRgbaBytes =
    static_cast<std::size_t>(kD4SliceWidth) * kD4SliceHeight * 4U;
// Two topology records, one portal, two actors, and every disclosed
// Pattern/Text/Audio cue in the bounded D4 projection snapshot.
constexpr std::size_t kMaximumD4SliceDrawRecords =
    sim::kMaximumD4ProjectionTopologyEdgesV1 + 1U +
    sim::kMaximumD4ProjectionActorsV1 +
    sim::kMaximumD4ProjectionClimateEventsV1 *
        sim::kMaximumD4ProjectionClimateCuesPerEventV1;
// The publication seam allocates exactly one bounded source batch. It copies
// admitted sparse records; it never allocates a lattice or world volume.
constexpr std::size_t kD4ProjectionPublicationCandidateBytes =
    sizeof(projection::ProjectionSourceBatchV1);

enum class D4ProjectionPublicationStatus : std::uint8_t {
  Published = 0,
  ProjectionSnapshotUnavailable,
  Cancelled,
  AllocationFailure,
  InvalidSourceRecord,
  ProjectionRejected,
  ProjectionUnavailable,
  SourceChanged,
};

struct D4ProjectionPublicationReceipt final {
  D4ProjectionPublicationStatus status{
      D4ProjectionPublicationStatus::ProjectionSnapshotUnavailable};
  projection::ProjectionStatusV1 projection_status{
      projection::ProjectionStatusV1::Unpublished};
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  std::uint64_t canonical_hash{};
  std::uint64_t projection_hash{};
  std::size_t segment_count{};
  std::size_t actor_count{};
  std::size_t climate_event_count{};
  std::size_t climate_mechanical_effect_count{};
  std::size_t climate_cue_count{};
  std::size_t portal_preview_count{};
  std::size_t candidate_storage_bytes{};

  [[nodiscard]] bool ok() const noexcept {
    return status == D4ProjectionPublicationStatus::Published;
  }
};

enum class D4SliceAdapterStatus : std::uint8_t {
  Rendered = 0,
  InvalidTarget,
  // Retained numeric spelling for callers compiled against the former
  // reconstruction path. New code reports the versioned snapshot surface.
  BaseStateUnavailable,
  ProjectionSnapshotUnavailable = BaseStateUnavailable,
  IncoherentSource,
  // Retained for existing callers; the v1 snapshot now contains the immutable
  // climate disclosures and should make this status unreachable in D4.
  ClimateProjectionUnavailable,
  IncompatibleEnvironment,
  GenerationExhausted,
  InvalidSourceRecord,
  ProjectionRejected,
  ProjectionUnavailable,
  DrawConversionRejected,
  AllocationFailure,
  RenderRejected,
  SourceChanged,
};

struct D4SliceRenderReceipt final {
  D4SliceAdapterStatus status{D4SliceAdapterStatus::InvalidTarget};
  projection::ProjectionStatusV1 projection_status{
      projection::ProjectionStatusV1::Unpublished};
  core::CoreError render_error{core::CoreError::None};
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  std::uint64_t canonical_hash{};
  std::uint64_t projection_hash{};
  std::uint64_t rgba_hash{};
  std::size_t segment_count{};
  std::size_t actor_count{};
  std::size_t climate_cue_count{};
  std::size_t portal_preview_count{};
  std::size_t draw_record_count{};
  std::array<core::DrawRecord, kMaximumD4SliceDrawRecords> draw_records{};
  std::array<std::uint64_t, sim::integration::kD4ResidentActorCount>
      actor_hidden_signatures{};
  std::array<std::uint16_t, sim::integration::kD4ResidentActorCount>
      actor_known_hidden_axis_masks{};
  std::array<projection::CollisionBasisV1,
             sim::integration::kD4ResidentActorCount>
      actor_collision_bases{};
  std::uint64_t portal_preview_id{};
  std::uint64_t portal_destination_head{};
  std::uint64_t portal_law_head{};
  std::uint64_t portal_expires_at_tick{};

  [[nodiscard]] bool ok() const noexcept {
    return status == D4SliceAdapterStatus::Rendered;
  }
};

// Copies the immutable D4 simulation snapshot into the generic projection
// contract. The Simulation owner must serialize this call with ticks/imports,
// and the caller must provide a fresh one-shot ProjectionFrameV1. Validation,
// cancellation, allocation failure, or an initial/final source-stamp mismatch
// leaves output unpublished (or preserves an already-published output).
// source_generation is the snapshot's tick+1 presentation stamp, never an
// additional simulation clock. On success consumers acquire the exact stamp
// with projection::acquire_projection_frame_v1.
[[nodiscard]] D4ProjectionPublicationReceipt build_d4_projection_frame_v1(
    const sim::Simulation& simulation,
    const projection::OrderedFrame3V1& selected_frame,
    projection::ProjectionFrameV1& output,
    core::CancellationView cancellation = {}) noexcept;

// Source-local Safe-tier integration. The Simulation owner must serialize this
// call with every tick/import. The adapter receives no mutable simulation
// object and keeps projection, drawing, and pixels outside canonical state.
class D4SliceRenderAdapter final {
 public:
  explicit D4SliceRenderAdapter(core::RenderLimits limits = {});
  D4SliceRenderAdapter(const D4SliceRenderAdapter&) = delete;
  D4SliceRenderAdapter& operator=(const D4SliceRenderAdapter&) = delete;

  [[nodiscard]] D4SliceRenderReceipt render(
      const sim::Simulation& simulation,
      const projection::OrderedFrame3V1& selected_frame,
      const core::ImageTarget& target,
      core::CancellationView cancellation = {}) noexcept;

 private:
  core::CpuReferenceRenderer renderer_;
  std::vector<std::uint8_t> private_rgba_{};
};

// Exact comfort-first frame for the fixed D4 vertical slice. It is a view
// choice only; changing it must never affect Simulation::canonical_hash().
[[nodiscard]] projection::OrderedFrame3V1 default_d4_slice_frame(
    std::uint64_t camera_id = 1,
    std::uint64_t camera_revision = 1) noexcept;

}  // namespace latticewake::render::adapters
