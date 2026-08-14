#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "universe/coordinate.hpp"

namespace latticewake::projection {

constexpr std::uint32_t kProjectionFrameVersionV1 = 1;
constexpr std::size_t kProjectionAxisCount = 3;
constexpr std::size_t kMaximumProjectionSegments = 256;
constexpr std::size_t kMaximumProjectionActors = 128;
constexpr std::size_t kMaximumProjectionCues = 256;
constexpr std::size_t kMaximumPortalPreviews = 64;
constexpr std::size_t kProjectionTripleSlotBudgetBytes = 8U * 1024U * 1024U;

enum class KnowledgeFlagV1 : std::uint32_t {
  RecordDisclosed = UINT32_C(1) << 0U,
  PositionKnown = UINT32_C(1) << 1U,
  DestinationKnown = UINT32_C(1) << 2U,
  RiskKnown = UINT32_C(1) << 3U,
  TopologyKnown = UINT32_C(1) << 4U,
};

[[nodiscard]] constexpr std::uint32_t knowledge_bit(KnowledgeFlagV1 flag) noexcept {
  return static_cast<std::uint32_t>(flag);
}

struct SignedAxisV1 {
  std::uint8_t schema_axis = 0;
  std::int8_t sign = 0;
  std::uint64_t axis_id = 0;
  std::int64_t origin = 0;

  friend constexpr bool operator==(const SignedAxisV1&, const SignedAxisV1&) = default;
};

// Ordered, signed basis for the three spatial coordinates shown to a player.
// This is a camera/view choice and never changes canonical simulation state.
struct OrderedFrame3V1 {
  std::uint64_t camera_id = 0;
  std::uint64_t camera_revision = 0;
  std::array<SignedAxisV1, kProjectionAxisCount> axes{};

  friend constexpr bool operator==(const OrderedFrame3V1&, const OrderedFrame3V1&) = default;
};

// The source coordinate remains canonical. known_axis_mask controls which
// values may cross the projection boundary. edge_axis_plus_one is zero for a
// node and otherwise identifies the topology-resolved axis of exact Q32.32
// edge progress without reserving a sentinel that would dirty zeroed tails.
struct PointSourceV1 {
  universe::Coordinate coordinate{};
  std::uint16_t known_axis_mask = 0;
  std::uint8_t edge_axis_plus_one = 0;

  friend constexpr bool operator==(const PointSourceV1&, const PointSourceV1&) = default;
};

struct SegmentSourceV1 {
  std::uint64_t source_generation = 0;
  std::uint64_t segment_id = 0;
  std::uint64_t endpoint_a_node_id = 0;
  std::uint64_t endpoint_b_node_id = 0;
  std::uint32_t knowledge_flags = 0;
  PointSourceV1 endpoint_a{};
  PointSourceV1 endpoint_b{};

  friend constexpr bool operator==(const SegmentSourceV1&, const SegmentSourceV1&) = default;
};

enum class CollisionBasisV1 : std::uint8_t {
  Invalid = 0,
  None = 1,
  CanonicalSimulation = 2,
  ProjectedOverlap = 3,
};

struct ActorSourceV1 {
  std::uint64_t source_generation = 0;
  std::uint64_t actor_id = 0;
  std::uint64_t actor_type_id = 0;
  std::uint64_t canonical_collision_group_id = 0;
  std::uint64_t collision_authority_generation = 0;
  std::uint32_t knowledge_flags = 0;
  CollisionBasisV1 collision_basis = CollisionBasisV1::Invalid;
  PointSourceV1 position{};

  friend constexpr bool operator==(const ActorSourceV1&, const ActorSourceV1&) = default;
};

struct CueSourceV1 {
  std::uint64_t source_generation = 0;
  std::uint64_t cue_id = 0;
  std::uint64_t cue_type_id = 0;
  std::uint32_t knowledge_flags = 0;
  std::uint32_t severity_basis_points = 0;
  PointSourceV1 position{};

  friend constexpr bool operator==(const CueSourceV1&, const CueSourceV1&) = default;
};

struct PortalPreviewSourceV1 {
  std::uint64_t source_generation = 0;
  std::uint64_t preview_id = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t destination_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t expires_at_tick = 0;
  std::uint32_t risk_basis_points = 0;
  std::uint32_t knowledge_flags = 0;
  PointSourceV1 source{};
  PointSourceV1 destination{};

  friend constexpr bool operator==(const PortalPreviewSourceV1&,
                                   const PortalPreviewSourceV1&) = default;
};

// Fixed caller-owned admission batch. Counts above their capacity and any
// nonzero tail are rejected, so an old producer cannot smuggle stale records.
struct ProjectionSourceBatchV1 {
  std::size_t segment_count = 0;
  std::size_t actor_count = 0;
  std::size_t cue_count = 0;
  std::size_t portal_preview_count = 0;
  std::array<SegmentSourceV1, kMaximumProjectionSegments> segments{};
  std::array<ActorSourceV1, kMaximumProjectionActors> actors{};
  std::array<CueSourceV1, kMaximumProjectionCues> cues{};
  std::array<PortalPreviewSourceV1, kMaximumPortalPreviews> portal_previews{};
};

struct ProjectionBuildInputV1 {
  // Both pointed-to objects must remain immutable for the duration of build.
  const universe::AxisSchema* schema = nullptr;
  const ProjectionSourceBatchV1* source = nullptr;
  std::uint64_t source_generation = 0;
  std::uint64_t simulation_tick = 0;
  std::uint64_t canonical_state_hash = 0;
  OrderedFrame3V1 selected_frame{};
};

struct ProjectedScalarV1 {
  std::int64_t whole = 0;
  std::uint64_t fraction_units = 0;
  std::int8_t fraction_sign = 0;

  friend constexpr bool operator==(const ProjectedScalarV1&,
                                   const ProjectedScalarV1&) = default;
};

struct ProjectedPointV1 {
  std::array<ProjectedScalarV1, kProjectionAxisCount> visible{};
  std::array<std::int64_t, universe::kAxisCapacity> disclosed_axes{};
  std::uint16_t known_axis_mask = 0;
  std::uint16_t hidden_axis_mask = 0;
  std::uint16_t known_hidden_axis_mask = 0;
  std::uint8_t edge_axis_plus_one = 0;
  std::uint64_t source_edge_id = 0;
  std::uint64_t source_edge_units = 0;
  std::uint64_t known_hidden_signature = 0;

  friend constexpr bool operator==(const ProjectedPointV1&,
                                   const ProjectedPointV1&) = default;
};

struct ProjectedSegmentV1 {
  std::uint64_t segment_id = 0;
  std::uint64_t endpoint_a_node_id = 0;
  std::uint64_t endpoint_b_node_id = 0;
  std::uint32_t knowledge_flags = 0;
  ProjectedPointV1 endpoint_a{};
  ProjectedPointV1 endpoint_b{};

  friend constexpr bool operator==(const ProjectedSegmentV1&,
                                   const ProjectedSegmentV1&) = default;
};

struct ProjectedActorV1 {
  std::uint64_t actor_id = 0;
  std::uint64_t actor_type_id = 0;
  std::uint64_t canonical_collision_group_id = 0;
  std::uint32_t knowledge_flags = 0;
  CollisionBasisV1 collision_basis = CollisionBasisV1::Invalid;
  ProjectedPointV1 position{};

  friend constexpr bool operator==(const ProjectedActorV1&,
                                   const ProjectedActorV1&) = default;
};

struct ProjectedCueV1 {
  std::uint64_t cue_id = 0;
  std::uint64_t cue_type_id = 0;
  std::uint32_t knowledge_flags = 0;
  std::uint32_t severity_basis_points = 0;
  ProjectedPointV1 position{};

  friend constexpr bool operator==(const ProjectedCueV1&,
                                   const ProjectedCueV1&) = default;
};

struct ProjectedPortalPreviewV1 {
  std::uint64_t preview_id = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t destination_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t expires_at_tick = 0;
  std::uint32_t risk_basis_points = 0;
  std::uint32_t knowledge_flags = 0;
  ProjectedPointV1 source{};
  ProjectedPointV1 destination{};

  friend constexpr bool operator==(const ProjectedPortalPreviewV1&,
                                   const ProjectedPortalPreviewV1&) = default;
};

struct ProjectionPayloadV1 {
  std::uint32_t version = kProjectionFrameVersionV1;
  std::uint32_t structure_size = 0;
  std::uint64_t source_generation = 0;
  std::uint64_t simulation_tick = 0;
  // Passed through for correlation only. Projection/view hashing never writes
  // or reinterprets the canonical simulation hash.
  std::uint64_t canonical_state_hash = 0;
  std::uint64_t projection_hash = 0;
  universe::AxisSchema schema{};
  OrderedFrame3V1 selected_frame{};
  std::size_t segment_count = 0;
  std::size_t actor_count = 0;
  std::size_t cue_count = 0;
  std::size_t portal_preview_count = 0;
  std::array<ProjectedSegmentV1, kMaximumProjectionSegments> segments{};
  std::array<ProjectedActorV1, kMaximumProjectionActors> actors{};
  std::array<ProjectedCueV1, kMaximumProjectionCues> cues{};
  std::array<ProjectedPortalPreviewV1, kMaximumPortalPreviews> portal_previews{};
};

enum class ProjectionStatusV1 : std::uint8_t {
  Valid = 0,
  MissingInput,
  InvalidSchema,
  MissingGeneration,
  ReservedGeneration,
  MissingCanonicalHash,
  MissingFrameIdentity,
  AxisOutOfRange,
  RepeatedAxis,
  AxisIdentityMismatch,
  InvalidAxisSign,
  CapacityExceeded,
  DirtyTail,
  MissingRecordIdentity,
  DuplicateRecordIdentity,
  StaleGeneration,
  InvalidKnowledgeFlags,
  UndisclosedRecord,
  PositionNotKnown,
  InvalidCoordinate,
  InvalidEdgeAxis,
  ArithmeticOverflow,
  ProjectedOverlapIsNotCollision,
  InvalidCollisionProvenance,
  ExpiredPortalPreview,
  OutputAlreadyPublished,
  PublicationInProgress,
  Unpublished,
  StalePublication,
};

class ProjectionFrameV1 final {
 public:
  ProjectionFrameV1() noexcept = default;
  ProjectionFrameV1(const ProjectionFrameV1&) = delete;
  ProjectionFrameV1& operator=(const ProjectionFrameV1&) = delete;

 private:
  friend ProjectionStatusV1 build_projection_frame_v1(
      const ProjectionBuildInputV1&, ProjectionFrameV1&) noexcept;
  friend ProjectionStatusV1 acquire_projection_frame_v1(
      const ProjectionFrameV1&, std::uint64_t, const ProjectionPayloadV1*&) noexcept;

  std::atomic<std::uint64_t> publication_stamp_{0};
  ProjectionPayloadV1 payload_{};
};

// Builds on caller-owned storage and publishes exactly once. A validation pass
// runs before reserving the output. The reserved stamp then keeps concurrent
// readers away while the already-zeroed fixed payload is filled; the release
// store of source_generation is the single publication event.
[[nodiscard]] ProjectionStatusV1 build_projection_frame_v1(
    const ProjectionBuildInputV1& input, ProjectionFrameV1& output) noexcept;

// Acquires an immutable view only when the exact expected generation is
// published. The owner of frame must outlive the returned pointer.
[[nodiscard]] ProjectionStatusV1 acquire_projection_frame_v1(
    const ProjectionFrameV1& frame, std::uint64_t expected_generation,
    const ProjectionPayloadV1*& payload) noexcept;

static_assert(3U * sizeof(ProjectionFrameV1) <= kProjectionTripleSlotBudgetBytes,
              "three source-local projection slots must fit the 8 MiB hypothesis");
static_assert(sizeof(ProjectionPayloadV1) <=
                  static_cast<std::size_t>(UINT32_MAX),
              "v1 structure_size must represent the complete payload");

}  // namespace latticewake::projection
