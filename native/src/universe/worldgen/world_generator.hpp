#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "content/catalog/catalog.hpp"
#include "universe/coordinate.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"
#include "universe/progression/mandatory_axis_policy.hpp"
#include "universe/topology/sparse_topology.hpp"

namespace latticewake::universe::worldgen {

// WORLDGEN-001 is a streamed resident-chunk contract, not a campaign or
// universe population cap. Larger hardware admits more independent chunks;
// no algorithm allocates or iterates the bounds hypervolume.
constexpr std::uint32_t kWorldCandidateVersion = 1U;
constexpr std::uint32_t kWorldAdmissionVersion = 1U;
constexpr std::size_t kMaximumCandidateNodes = kMaximumResidentNodes;
constexpr std::size_t kMaximumCandidateEdges = kMaximumResidentEdges;
constexpr std::size_t kRequiredPlacementCount = 7U;
constexpr std::size_t kMaximumPlacements = 16U;
constexpr std::size_t kMaximumWorldCanonicalBytes = 32U * 1024U;

struct GenerationBudget final {
  std::uint16_t maximum_nodes = 0;
  std::uint16_t maximum_edges = 0;
  std::uint8_t maximum_placements = 0;
  // Deterministic work deadline. A value of zero means no deadline. This is
  // intentionally not wall time, so identical requests cross the same budget
  // boundary on every device.
  std::uint64_t maximum_work_units = 0;

  friend constexpr bool operator==(const GenerationBudget &,
                                   const GenerationBudget &) = default;
};

struct GenerationControl final {
  // The caller owns this flag for the duration of the synchronous operation.
  // It is sampled at deterministic work boundaries and never serialized.
  const std::atomic_bool *cancel_requested = nullptr;
  std::uint64_t maximum_work_units = 0;
};

struct ProgressionProof final {
  // Exactly one proof is required for D5-D12. D4 has no predecessor-axis
  // transition and requires both pointers to be null.
  const progression::MandatoryAxisPolicy *d5_policy = nullptr;
  const progression::high_dimensions::HighDimensionPolicy *high_policy =
      nullptr;
};

struct WorldGenerationRequest final {
  std::uint32_t version = kWorldCandidateVersion;
  AxisSchema schema{};
  std::uint64_t world_seed = 0;
  GenerationBudget budget{};
};

enum class PlacementKind : std::uint8_t {
  Unknown = 0,
  Fountain,
  Shelter,
  AlliedChampion,
  GhostNest,
  BossArena,
  QuestObjective,
  WeatherZone,
};

struct ContentPlacement final {
  PlacementKind kind = PlacementKind::Unknown;
  std::uint64_t node_id = 0;
  content::catalog::EntryCategory expected_category =
      content::catalog::EntryCategory::Unknown;
  content::catalog::FixedText content_id{};

  friend constexpr bool operator==(const ContentPlacement &,
                                   const ContentPlacement &) = default;
};

struct WorldGenerationWork final {
  std::uint64_t work_units = 0;
  std::uint32_t random_draws = 0;
  std::uint32_t content_records_examined = 0;
  std::uint16_t node_candidates = 0;
  std::uint16_t edge_candidates = 0;
  std::uint16_t topology_operations = 0;

  friend constexpr bool operator==(const WorldGenerationWork &,
                                   const WorldGenerationWork &) = default;
};

// A successful generator returns this value with a self-authenticating digest.
// Consumers treat it as immutable: any mutation invalidates admission.
struct WorldCandidate final {
  std::uint32_t version = kWorldCandidateVersion;
  AxisSchema schema{};
  std::uint64_t world_seed = 0;
  std::uint64_t topology_domain_seed = 0;
  std::uint64_t content_domain_seed = 0;
  std::uint64_t content_head = 0;
  std::uint64_t progression_policy_digest = 0;
  GenerationBudget budget{};
  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  std::uint16_t mandatory_axis_mask = 0;
  std::uint16_t node_count = 0;
  std::array<TopologyNode, kMaximumCandidateNodes> nodes{};
  std::uint16_t edge_count = 0;
  std::array<OrdinaryEdge, kMaximumCandidateEdges> edges{};
  std::uint8_t placement_count = 0;
  std::array<ContentPlacement, kMaximumPlacements> placements{};
  WorldGenerationWork generation_work{};
  // Masked to zero by canonical encoding.
  std::uint64_t candidate_digest = 0;
};

struct WorldCanonicalBytes final {
  std::size_t size = 0;
  std::array<std::byte, kMaximumWorldCanonicalBytes> bytes{};

  friend constexpr bool operator==(const WorldCanonicalBytes &,
                                   const WorldCanonicalBytes &) = default;
};

struct WorldAdmission final {
  std::uint32_t version = 0;
  std::uint64_t candidate_digest = 0;
  std::uint64_t evidence_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t progression_policy_digest = 0;
  std::uint16_t mandatory_axis_mask = 0;
  std::uint16_t node_count = 0;
  std::uint16_t edge_count = 0;
  std::uint16_t reachable_nodes = 0;
  std::uint32_t examined_adjacencies = 0;
  std::uint8_t axis_ablation_proofs = 0;
  std::uint64_t validation_work_units = 0;
  std::uint32_t logical_resident_bytes = 0;
  WorldCanonicalBytes canonical_candidate{};

  friend constexpr bool operator==(const WorldAdmission &,
                                   const WorldAdmission &) = default;
};

enum class WorldgenStatus : std::uint8_t {
  Valid = 0,
  UnsupportedVersion,
  InvalidSchema,
  MissingSeed,
  InvalidBudget,
  Cancelled,
  DeadlineExceeded,
  InvalidContentCatalog,
  MissingContentIdentity,
  MissingProgressionProof,
  UnexpectedProgressionProof,
  ProgressionProofRejected,
  ProgressionSchemaMismatch,
  CoordinateRangeTooSmall,
  CapacityExceeded,
  DirtyInactiveRecord,
  UnstableRecordOrder,
  TopologyRejected,
  ObjectiveUnreachable,
  MandatoryAxisAblationFailed,
  InvalidPlacement,
  CanonicalEncodingOverflow,
  CandidateDigestMismatch,
};

// Generation and admission are transactional: output is assigned only on
// success. The catalog is an immutable content consumer and never gains
// simulation authority through this API.
[[nodiscard]] WorldgenStatus
generate_world_candidate(const WorldGenerationRequest &request,
                         const content::catalog::Catalog &catalog,
                         const ProgressionProof &progression,
                         WorldCandidate &output,
                         const GenerationControl &control = {}) noexcept;

[[nodiscard]] WorldgenStatus admit_world_candidate(
    const WorldCandidate &candidate, const content::catalog::Catalog &catalog,
    const ProgressionProof &progression, WorldAdmission &output,
    const GenerationControl &control = {}) noexcept;

[[nodiscard]] bool encode_world_candidate(const WorldCandidate &candidate,
                                          WorldCanonicalBytes &output) noexcept;
[[nodiscard]] std::uint64_t
compute_world_candidate_digest(const WorldCandidate &candidate) noexcept;
[[nodiscard]] bool
world_admission_matches(const WorldAdmission &admission,
                        const WorldCandidate &candidate,
                        const content::catalog::Catalog &catalog,
                        const ProgressionProof &progression) noexcept;

} // namespace latticewake::universe::worldgen
