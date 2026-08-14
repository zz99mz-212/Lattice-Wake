#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "universe/progression/high_dimensions/high_dimension_policy.hpp"

namespace latticewake::universe::worldgen::high_dimensions::v1 {

// HDW-V1 is an E1 CPU reference and integration seam. It is not live
// Simulation, save, projection, or campaign authority.
constexpr std::uint32_t kManifestVersionV1 = 1U;
constexpr std::uint32_t kChunkVersionV1 = 1U;
constexpr std::uint32_t kAdmissionVersionV1 = 1U;
constexpr std::uint64_t kGeneratorIdentityV1 =
    UINT64_C(0x4844572d43505531); // "HDW-CPU1"
constexpr std::uint32_t kGeneratorVersionV1 = 1U;
constexpr std::int64_t kChunkCellSpanV1 = 4;
constexpr std::size_t kMaximumPlanesV1 = 66U;
constexpr std::size_t kMaximumChunkNodesV1 = 13U;
constexpr std::size_t kMaximumChunkEdgesV1 = 12U;
constexpr std::size_t kMaximumChunkSeamsV1 = 12U;
constexpr std::size_t kMaximumHabitatPlacementsV1 = 3U;
constexpr std::size_t kMaximumResourcePlacementsV1 = 3U;
constexpr std::size_t kMaximumEventAnchorsV1 = 4U;
constexpr std::size_t kMaximumWitnessStepsV1 = 12U;
constexpr std::uint32_t kMaximumLogicalChunkBytesV1 = 32U * 1024U;

enum class AxisPurposeV1 : std::uint8_t {
  LongitudinalSpineOffset = 1,
  LateralBypassOffset = 2,
  ElevationOffset = 3,
  FoldDepthOffset = 4,
  PairedRouteLayerOffset = 5,
  OrderedCompositionLayerOffset = 6,
  AxialCutsetBypassOffset = 7,
  DisjointPlaneCoordinationOffset = 8,
  PinnedIntermediateFoldOffset = 9,
  EnergyTimeDetourOffset = 10,
  HostileCutsetCounterrouteOffset = 11,
  FinalClosureShellOffset = 12,
};

[[nodiscard]] constexpr std::string_view
axis_purpose_text(AxisPurposeV1 purpose) noexcept {
  switch (purpose) {
  case AxisPurposeV1::LongitudinalSpineOffset:
    return "signed lattice-cell distance along the readable traversal spine";
  case AxisPurposeV1::LateralBypassOffset:
    return "signed lattice-cell separation between lateral bypass lanes";
  case AxisPurposeV1::ElevationOffset:
    return "signed lattice-cell elevation relative to the world datum";
  case AxisPurposeV1::FoldDepthOffset:
    return "signed lattice-cell displacement normal to visible x1-x3 space";
  case AxisPurposeV1::PairedRouteLayerOffset:
    return "signed lattice-cell separation between paired hidden-route layers";
  case AxisPurposeV1::OrderedCompositionLayerOffset:
    return "signed lattice-cell layer separating non-commuting fold orders";
  case AxisPurposeV1::AxialCutsetBypassOffset:
    return "signed lattice-cell displacement around a changing axial cutset";
  case AxisPurposeV1::DisjointPlaneCoordinationOffset:
    return "signed lattice-cell layer coupling two disjoint plane routes";
  case AxisPurposeV1::PinnedIntermediateFoldOffset:
    return "signed lattice-cell offset of a required intermediate fold anchor";
  case AxisPurposeV1::EnergyTimeDetourOffset:
    return "signed lattice-cell detour offset trading transit time for energy";
  case AxisPurposeV1::HostileCutsetCounterrouteOffset:
    return "signed lattice-cell lane exposing a counterroute around hostile cutsets";
  case AxisPurposeV1::FinalClosureShellOffset:
    return "signed lattice-cell shell offset closing the final objective route";
  }
  return {};
}

enum AxisProjectionRelevanceV1 : std::uint16_t {
  AxisProjectionDirectBasisV1 = UINT16_C(1) << 0U,
  AxisProjectionCoordinateLabelV1 = UINT16_C(1) << 1U,
  AxisProjectionContourV1 = UINT16_C(1) << 2U,
  AxisProjectionRouteRibbonV1 = UINT16_C(1) << 3U,
  AxisProjectionPortalPreviewV1 = UINT16_C(1) << 4U,
  AxisProjectionLowFidelityTableV1 = UINT16_C(1) << 5U,
};

struct AxisOperationalManifestV1 final {
  std::uint8_t index = 0;
  std::uint64_t identity = 0;
  AxisPurposeV1 purpose = AxisPurposeV1::LongitudinalSpineOffset;
  AxisBounds session_bounds{};
  std::int64_t session_spawn_coordinate = 0;
  std::int64_t minimum_strategic_delta_cells = 1;
  std::uint16_t projection_relevance = 0;
  std::uint16_t objective_dependency_bit = 0;
  std::uint32_t canonical_bytes_per_node = 8U;
  std::uint32_t generation_work_units_per_node = 1U;

  friend constexpr bool operator==(const AxisOperationalManifestV1 &,
                                   const AxisOperationalManifestV1 &) = default;
};

struct PlaneManifestV1 final {
  std::uint64_t identity = 0;
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  bool queryable = false;
  bool traversal_eligible = false;
  std::uint32_t canonical_bytes = 116U;
  std::uint32_t query_work_units = 1U;
  // Canonical bounded address at which this plane is the chunk's mandatory
  // seam realization. The address is a generation witness, not resident state.
  std::array<std::int64_t, kAxisCapacity> witness_chunk_minimum_cell{};

  friend constexpr bool operator==(const PlaneManifestV1 &,
                                   const PlaneManifestV1 &) = default;
};

struct LawManifestV1 final {
  std::uint32_t version = 1U;
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;
  // Time remains canonical ticks, not a spatial axis. Causality remains event
  // precedence, not a spatial axis. Both are immutable inputs to generation.
  std::uint64_t time_law_generation = 0;
  std::uint64_t causality_law_generation = 0;
  std::uint64_t boundary_law_generation = 0;
  std::uint64_t matter_law_generation = 0;
  std::uint64_t canonical_tick_unit_identity = 0;
  std::int64_t ordinary_corridor_delta_cells = 1;
  std::int8_t seam_rotation_quarter_turns = 1;
  std::uint32_t maximum_risk_basis_points = 10000U;
  std::uint64_t minimum_transit_ticks = 1U;
  std::uint64_t minimum_cooldown_ticks = 1U;
  bool axes_are_spatial_only = true;
  bool seam_non_plane_coordinates_are_preserved = true;
  bool causal_predecessor_must_not_be_later = true;
  bool gpu_canonical_authority_forbidden = true;

  friend constexpr bool operator==(const LawManifestV1 &,
                                   const LawManifestV1 &) = default;
};

enum class HabitatKindV1 : std::uint8_t {
  SpawnRefuge = 1,
  FoldWaystation = 2,
  ObjectiveObservatory = 3,
};
enum class ResourceKindV1 : std::uint8_t {
  TransitEnergy = 1,
  RecoveryMatter = 2,
  InstrumentCharge = 3,
};
enum class EventKindV1 : std::uint8_t {
  PreviewWindow = 1,
  CutsetShift = 2,
  RecoveryWindow = 3,
  ObjectiveUnlock = 4,
};

struct HabitatArchetypeManifestV1 final {
  std::uint64_t identity = 0;
  HabitatKindV1 kind = HabitatKindV1::SpawnRefuge;
  std::uint16_t required_axis_mask = 0;
  bool safe_spawn_guarantee = false;
  bool survival_recovery_guarantee = false;
  bool projection_instrument_guarantee = false;
  std::uint32_t canonical_bytes_per_placement = 24U;
  std::uint32_t generation_work_units = 1U;
  friend constexpr bool operator==(const HabitatArchetypeManifestV1 &,
                                   const HabitatArchetypeManifestV1 &) = default;
};

struct ResourceArchetypeManifestV1 final {
  std::uint64_t identity = 0;
  ResourceKindV1 kind = ResourceKindV1::TransitEnergy;
  // Yield is an integer count of the stable unit identity; it is never a
  // floating presentation value.
  std::uint64_t unit_identity = 0;
  std::uint32_t minimum_yield = 0;
  std::uint32_t maximum_yield = 0;
  std::uint64_t minimum_renewal_ticks = 0;
  std::uint64_t maximum_renewal_ticks = 0;
  bool reachable_from_spawn = false;
  std::uint32_t canonical_bytes_per_placement = 32U;
  std::uint32_t generation_work_units = 1U;
  friend constexpr bool operator==(const ResourceArchetypeManifestV1 &,
                                   const ResourceArchetypeManifestV1 &) = default;
};

struct EventArchetypeManifestV1 final {
  std::uint64_t identity = 0;
  EventKindV1 kind = EventKindV1::PreviewWindow;
  EventKindV1 required_predecessor_kind = EventKindV1::PreviewWindow;
  bool predecessor_required = false;
  bool preview_required = true;
  std::uint64_t minimum_tick_offset = 0;
  std::uint64_t maximum_tick_offset = 0;
  std::uint16_t affected_axis_mask = 0;
  std::uint32_t canonical_bytes_per_anchor = 40U;
  std::uint32_t generation_work_units = 1U;
  friend constexpr bool operator==(const EventArchetypeManifestV1 &,
                                   const EventArchetypeManifestV1 &) = default;
};

struct ContentCatalogManifestV1 final {
  std::uint32_t version = 1U;
  std::uint64_t habitat_catalog_head = 0;
  std::uint64_t resource_catalog_head = 0;
  std::uint64_t event_catalog_head = 0;
  std::uint8_t habitat_archetype_count = 3U;
  std::uint8_t resource_archetype_count = 3U;
  std::uint8_t event_archetype_count = 4U;
  std::array<HabitatArchetypeManifestV1, 3U> habitats{};
  std::array<ResourceArchetypeManifestV1, 3U> resources{};
  std::array<EventArchetypeManifestV1, 4U> events{};

  friend constexpr bool operator==(const ContentCatalogManifestV1 &,
                                   const ContentCatalogManifestV1 &) = default;
};

struct StreamingContractV1 final {
  std::int64_t chunk_cell_span = kChunkCellSpanV1;
  std::uint16_t maximum_nodes_per_transaction = kMaximumChunkNodesV1;
  std::uint16_t maximum_edges_per_transaction = kMaximumChunkEdgesV1;
  std::uint16_t maximum_seams_per_transaction = kMaximumChunkSeamsV1;
  std::uint32_t maximum_logical_resident_bytes = kMaximumLogicalChunkBytesV1;
  bool publish_only_after_admission = true;
  bool cancellation_before_publish_is_atomic = true;
  bool cpu_reference_is_authoritative = true;
  bool lower_fidelity_projection_supported = true;
  bool addresses_are_generated_without_global_enumeration = true;
  bool generator_imposes_no_resident_chunk_collection_cap = true;
  bool fixed_width_address_overflow_is_rejected = true;

  friend constexpr bool operator==(const StreamingContractV1 &,
                                   const StreamingContractV1 &) = default;
};

struct SessionPolicyBridgeV1 final {
  std::uint64_t predecessor_schema_digest = 0;
  std::uint64_t successor_schema_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t policy_evidence_head = 0;
  std::uint64_t session_start_node_identity = 0;
  std::uint64_t session_objective_node_identity = 0;
  std::uint8_t added_axis_index = 0;
  std::uint64_t added_axis_identity = 0;
  std::int64_t added_axis_spawn_coordinate = 0;
  std::int64_t added_axis_objective_coordinate = 0;

  friend constexpr bool operator==(const SessionPolicyBridgeV1 &,
                                   const SessionPolicyBridgeV1 &) = default;
};

struct HighDimensionWorldManifestV1 final {
  std::uint32_t version = kManifestVersionV1;
  std::uint8_t dimension = 0;
  AxisSchema session_entry_schema{};
  progression::high_dimensions::EscalationMechanic mechanic =
      progression::high_dimensions::EscalationMechanic::OrderedSeamComposition;
  std::uint16_t required_objective_axis_mask = 0;
  std::uint8_t axis_count = 0;
  std::array<AxisOperationalManifestV1, kAxisCapacity> axes{};
  std::uint8_t plane_count = 0;
  std::array<PlaneManifestV1, kMaximumPlanesV1> planes{};
  LawManifestV1 laws{};
  ContentCatalogManifestV1 catalogs{};
  StreamingContractV1 streaming{};
  SessionPolicyBridgeV1 session_bridge{};
  std::uint64_t generator_identity = kGeneratorIdentityV1;
  std::uint32_t generator_version = kGeneratorVersionV1;
  // The digest covers every field above. The manifest is an immutable
  // generation input, never canonical simulation state.
  std::uint64_t manifest_digest = 0;

  friend constexpr bool operator==(const HighDimensionWorldManifestV1 &,
                                   const HighDimensionWorldManifestV1 &) = default;
};

enum class SubstrateStatusV1 : std::uint8_t {
  Valid = 0,
  UnsupportedVersion,
  UnsupportedDimension,
  InvalidPolicy,
  InvalidAdmission,
  InvalidManifest,
  DecorativeAxis,
  InvalidPlaneCatalog,
  InvalidGenerationKey,
  StaleLawOrCatalog,
  InvalidChunkAddress,
  InvalidBudget,
  CapacityExceeded,
  WorkBudgetExceeded,
  Cancelled,
  ArithmeticOverflow,
  IdentityAlias,
  UnstableRecordOrder,
  InvalidTopology,
  InvalidSeam,
  InvalidContentPlacement,
  ObjectiveDisconnected,
  AxisAblationFailed,
  DigestMismatch,
};

[[nodiscard]] SubstrateStatusV1 admit_world_manifest(
    const progression::high_dimensions::HighDimensionPolicy &policy,
    const progression::high_dimensions::HighDimensionAdmission &admission,
    HighDimensionWorldManifestV1 &output) noexcept;
[[nodiscard]] SubstrateStatusV1
validate_world_manifest(const HighDimensionWorldManifestV1 &manifest) noexcept;
[[nodiscard]] std::uint64_t compute_manifest_digest(
    const HighDimensionWorldManifestV1 &manifest) noexcept;

struct ChunkAddressV1 final {
  // Address of the lexically lowest canonical cell owned by this chunk.
  // No resident collection or authored table caps the number of addresses;
  // int64 range and checked arithmetic are the representation boundary.
  std::array<std::int64_t, kAxisCapacity> minimum_cell{};

  friend constexpr bool operator==(const ChunkAddressV1 &,
                                   const ChunkAddressV1 &) = default;
};

struct GenerationKeyV1 final {
  std::uint32_t version = 1U;
  std::uint64_t universe_seed = 0;
  std::uint64_t universe_identity = 0;
  std::uint64_t world_identity = 0;
  std::uint64_t world_ordinal = 0;
  std::uint64_t generator_identity = kGeneratorIdentityV1;
  std::uint32_t generator_version = kGeneratorVersionV1;
  std::uint8_t dimension = 0;
  std::uint64_t axis_schema_digest = 0;
  std::uint64_t topology_epoch = 0;
  ChunkAddressV1 chunk{};
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t habitat_catalog_head = 0;
  std::uint64_t resource_catalog_head = 0;
  std::uint64_t event_catalog_head = 0;
  std::uint32_t accepted_candidate_index = 0;

  friend constexpr bool operator==(const GenerationKeyV1 &,
                                   const GenerationKeyV1 &) = default;
};

[[nodiscard]] std::uint64_t
compute_generation_key_digest(const GenerationKeyV1 &key) noexcept;

struct ChunkBudgetV1 final {
  std::uint16_t maximum_nodes = kMaximumChunkNodesV1;
  std::uint16_t maximum_edges = kMaximumChunkEdgesV1;
  std::uint16_t maximum_seams = kMaximumChunkSeamsV1;
  std::uint8_t maximum_habitats = kMaximumHabitatPlacementsV1;
  std::uint8_t maximum_resources = kMaximumResourcePlacementsV1;
  std::uint8_t maximum_events = kMaximumEventAnchorsV1;
  std::uint64_t maximum_work_units = 4096U;
};

struct GenerationControlV1 final {
  const std::atomic_bool *cancel_requested = nullptr;
  // Testable deterministic cancellation boundary; zero disables it.
  std::uint64_t cancel_after_work_units = 0;
  // Scheduling is explicitly noncanonical. Different hints must produce the
  // same bytes and digest.
  std::uint16_t worker_count_hint = 1U;
};

struct ChunkRequestV1 final {
  std::uint32_t version = kChunkVersionV1;
  GenerationKeyV1 key{};
  ChunkBudgetV1 budget{};
};

struct SparseNodeV1 final {
  std::uint64_t identity = 0;
  std::array<std::int64_t, kAxisCapacity> cell{};
  std::uint16_t axial_adjacency_mask = 0;

  friend constexpr bool operator==(const SparseNodeV1 &,
                                   const SparseNodeV1 &) = default;
};

struct AxialEdgeV1 final {
  std::uint64_t identity = 0;
  std::uint64_t endpoint_a = 0;
  std::uint64_t endpoint_b = 0;
  std::uint8_t axis = 0;
  std::int8_t sign_from_a = 1;
  std::uint32_t traversal_cost = 1U;

  friend constexpr bool operator==(const AxialEdgeV1 &,
                                   const AxialEdgeV1 &) = default;
};

struct PlaneSeamV1 final {
  std::uint64_t identity = 0;
  std::uint64_t inverse_identity = 0;
  std::uint64_t source_node_identity = 0;
  std::uint64_t destination_node_identity = 0;
  std::uint64_t plane_identity = 0;
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  // +1: y[a]=-x[b]+t[a], y[b]=x[a]+t[b].
  // -1: y[a]=x[b]+t[a], y[b]=-x[a]+t[b].
  std::int8_t quarter_turn = 1;
  std::int64_t translation_a = 0;
  std::int64_t translation_b = 0;
  std::uint64_t energy_cost = 0;
  std::uint64_t transit_ticks = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t risk_basis_points = 0;
  std::uint64_t allowed_actor_mask = 0;
  OccupancyPolicy occupancy_policy = OccupancyPolicy::Reject;
  AiAffordance ai_affordance = AiAffordance::PreviewAndUse;
  std::uint64_t preview_schema_id = 0;
  std::uint64_t preview_lifetime_ticks = 0;
  std::uint8_t cutset_id = 0;

  friend constexpr bool operator==(const PlaneSeamV1 &,
                                   const PlaneSeamV1 &) = default;
};

struct HabitatPlacementV1 final {
  std::uint64_t identity = 0;
  HabitatKindV1 kind = HabitatKindV1::SpawnRefuge;
  std::uint64_t node_identity = 0;
  std::uint16_t supported_axis_mask = 0;
  std::uint32_t resident_bytes = 24U;
  friend constexpr bool operator==(const HabitatPlacementV1 &,
                                   const HabitatPlacementV1 &) = default;
};
struct ResourcePlacementV1 final {
  std::uint64_t identity = 0;
  ResourceKindV1 kind = ResourceKindV1::TransitEnergy;
  std::uint64_t node_identity = 0;
  std::uint32_t bounded_yield = 0;
  std::uint64_t renewal_ticks = 0;
  std::uint32_t resident_bytes = 32U;
  friend constexpr bool operator==(const ResourcePlacementV1 &,
                                   const ResourcePlacementV1 &) = default;
};
struct EventAnchorV1 final {
  std::uint64_t identity = 0;
  EventKindV1 kind = EventKindV1::PreviewWindow;
  std::uint64_t node_identity = 0;
  std::uint64_t earliest_tick_offset = 0;
  std::uint64_t predecessor_identity = 0;
  std::uint16_t affected_axis_mask = 0;
  std::uint32_t resident_bytes = 40U;
  friend constexpr bool operator==(const EventAnchorV1 &,
                                   const EventAnchorV1 &) = default;
};

struct SolvabilityWitnessV1 final {
  std::uint64_t spawn_node_identity = 0;
  std::uint64_t objective_node_identity = 0;
  std::uint8_t step_count = 0;
  std::array<std::uint64_t, kMaximumWitnessStepsV1> edge_identities{};
  std::uint16_t touched_axis_mask = 0;
  std::uint16_t objective_dependency_mask = 0;
  std::uint64_t total_traversal_cost = 0;

  friend constexpr bool operator==(const SolvabilityWitnessV1 &,
                                   const SolvabilityWitnessV1 &) = default;
};

struct PlaneRealizationWitnessV1 final {
  std::uint64_t plane_identity = 0;
  std::uint64_t forward_seam_identity = 0;
  std::uint64_t inverse_seam_identity = 0;
  std::array<std::int64_t, kAxisCapacity> chunk_minimum_cell{};

  friend constexpr bool operator==(const PlaneRealizationWitnessV1 &,
                                   const PlaneRealizationWitnessV1 &) = default;
};

struct SparseChunkV1 final {
  std::uint32_t version = kChunkVersionV1;
  std::uint64_t manifest_digest = 0;
  GenerationKeyV1 key{};
  std::uint64_t key_digest = 0;
  std::uint16_t node_count = 0;
  std::array<SparseNodeV1, kMaximumChunkNodesV1> nodes{};
  std::uint16_t edge_count = 0;
  std::array<AxialEdgeV1, kMaximumChunkEdgesV1> edges{};
  std::uint16_t seam_count = 0;
  std::array<PlaneSeamV1, kMaximumChunkSeamsV1> seams{};
  std::uint8_t habitat_count = 0;
  std::array<HabitatPlacementV1, kMaximumHabitatPlacementsV1> habitats{};
  std::uint8_t resource_count = 0;
  std::array<ResourcePlacementV1, kMaximumResourcePlacementsV1> resources{};
  std::uint8_t event_count = 0;
  std::array<EventAnchorV1, kMaximumEventAnchorsV1> events{};
  SolvabilityWitnessV1 solvability{};
  PlaneRealizationWitnessV1 plane_realization{};
  // Binds this address to the lexically-lower-face ownership convention. A
  // particular shared face is derived by shared_boundary_digest().
  std::uint64_t chunk_ownership_digest = 0;
  std::uint64_t generation_work_units = 0;
  std::uint32_t logical_resident_bytes = 0;
  std::uint64_t chunk_digest = 0;

  friend constexpr bool operator==(const SparseChunkV1 &,
                                   const SparseChunkV1 &) = default;
};

struct ChunkAdmissionV1 final {
  std::uint32_t version = kAdmissionVersionV1;
  std::uint64_t manifest_digest = 0;
  std::uint64_t key_digest = 0;
  std::uint64_t chunk_digest = 0;
  std::uint64_t evidence_head = 0;
  std::uint16_t reachable_node_count = 0;
  std::uint8_t axis_ablation_proof_count = 0;
  std::uint8_t inverse_seam_pair_count = 0;
  std::uint32_t logical_resident_bytes = 0;
  std::uint64_t validation_work_units = 0;

  friend constexpr bool operator==(const ChunkAdmissionV1 &,
                                   const ChunkAdmissionV1 &) = default;
};

[[nodiscard]] SubstrateStatusV1 generate_chunk(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkRequestV1 &request, SparseChunkV1 &output,
    const GenerationControlV1 &control = {}) noexcept;
[[nodiscard]] SubstrateStatusV1 admit_chunk(
    const HighDimensionWorldManifestV1 &manifest, const SparseChunkV1 &chunk,
    ChunkAdmissionV1 &output,
    const GenerationControlV1 &control = {}) noexcept;
[[nodiscard]] std::uint64_t
compute_chunk_digest(const SparseChunkV1 &chunk) noexcept;

// Resolves a catalog plane to its canonical bounded realization address.
// Every traversal-eligible plane must have exactly one such witness.
[[nodiscard]] SubstrateStatusV1 plane_witness_address(
    const HighDimensionWorldManifestV1 &manifest, std::uint64_t plane_identity,
    ChunkAddressV1 &output) noexcept;

// Resolves the plane that a valid chunk address is required to realize. This
// is pure address arithmetic and does not enumerate chunks or planes.
[[nodiscard]] SubstrateStatusV1 required_plane_for_address(
    const HighDimensionWorldManifestV1 &manifest,
    const ChunkAddressV1 &address, std::uint64_t &plane_identity) noexcept;

// Adjacent chunks share a digest without loading either chunk. Lexically lower
// address owns the boundary. Non-adjacent/foreign keys fail closed.
[[nodiscard]] SubstrateStatusV1 shared_boundary_digest(
    const GenerationKeyV1 &left, const GenerationKeyV1 &right,
    std::uint8_t axis, std::uint64_t &output) noexcept;

} // namespace latticewake::universe::worldgen::high_dimensions::v1
