#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "universe/worldgen/world_generator.hpp"

namespace latticewake::universe::worldgen::observatory {

constexpr std::uint32_t kProceduralCandidateManifestVersionV1 = 1U;
constexpr std::size_t kMaximumObservatoryCamerasV1 = 24U;
constexpr std::size_t kMaximumObservatoryStillsV1 = 48U;
constexpr std::size_t kMaximumObservatoryTurntablesV1 = 2U;

enum class CaptureClassV1 : std::uint8_t {
  CandidateReview = 1,
};

enum class ViewKindV1 : std::uint8_t {
  Exterior = 1,
  Interior,
  Traversal,
  Combat,
  Silhouette,
  Scale,
  HiddenAxis,
  Hydrology,
  Weather,
  DayNight,
  Damage,
  Accessibility,
};

enum class ObservatoryStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidRequest,
  WorldAdmissionRejected,
  StaleAuthority,
  UnsupportedView,
  CapacityExceeded,
  DuplicateIdentity,
  MissingAccessibilityEquivalent,
  NonCanonicalDigest,
};

struct OptionalDomainReceiptsV1 final {
  std::uint64_t climate = 0;
  std::uint64_t terrain = 0;
  std::uint64_t hydrology = 0;
  std::uint64_t ecology = 0;
  std::uint64_t embodiment = 0;
  std::uint64_t enemy_roster = 0;
  std::uint64_t mixed_encounter = 0;
  std::uint64_t boss_graph = 0;
};

struct CameraPlanEntryV1 final {
  std::uint32_t camera_id = 0;
  std::uint16_t revision = 0;
  ViewKindV1 view = ViewKindV1::Exterior;
  std::uint8_t accessibility_equivalent = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint16_t selected_axis_mask = 0;
  std::uint16_t reserved = 0;
};

struct ScreenshotPlanV1 final {
  std::uint32_t version = kProceduralCandidateManifestVersionV1;
  CaptureClassV1 capture_class = CaptureClassV1::CandidateReview;
  std::uint8_t camera_count = 0;
  std::uint8_t still_count = 0;
  std::uint8_t turntable_count = 0;
  std::array<CameraPlanEntryV1, kMaximumObservatoryCamerasV1> cameras{};
  std::array<std::uint32_t, kMaximumObservatoryStillsV1> still_camera_ids{};
  std::array<std::uint32_t, kMaximumObservatoryTurntablesV1>
      turntable_camera_ids{};
  std::uint64_t plan_digest = 0;
};

struct ProceduralCandidateManifestV1 final {
  std::uint32_t version = kProceduralCandidateManifestVersionV1;
  CaptureClassV1 capture_class = CaptureClassV1::CandidateReview;
  std::uint8_t dimension = 0;
  std::uint8_t proposal_only = 1;
  std::uint8_t canonical_state = 0;
  std::uint8_t runtime_asset = 0;
  std::uint8_t catalog_promotion = 0;
  std::uint64_t generator_identity = 0;
  std::uint64_t generator_version = 0;
  std::uint64_t deterministic_fallback_identity = 0;
  std::uint64_t world_seed = 0;
  std::uint64_t world_candidate_digest = 0;
  std::uint64_t world_evidence_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t progression_policy_digest = 0;
  std::uint64_t schema_identity = 0;
  std::uint16_t mandatory_axis_mask = 0;
  std::uint16_t node_count = 0;
  std::uint16_t edge_count = 0;
  std::uint8_t placement_count = 0;
  std::uint8_t reserved = 0;
  OptionalDomainReceiptsV1 domains{};
  std::uint64_t renderer_identity = 0;
  std::uint64_t shader_identity = 0;
  std::uint64_t material_identity = 0;
  std::uint64_t quality_identity = 0;
  std::uint64_t screenshot_plan_digest = 0;
  std::uint64_t manifest_digest = 0;
};

struct ProceduralCandidateRequestV1 final {
  const WorldCandidate *candidate = nullptr;
  const WorldAdmission *admission = nullptr;
  const content::catalog::Catalog *catalog = nullptr;
  ProgressionProof progression{};
  std::uint64_t generator_identity = 0;
  std::uint64_t generator_version = 0;
  std::uint64_t deterministic_fallback_identity = 0;
  OptionalDomainReceiptsV1 domains{};
  std::uint64_t renderer_identity = 0;
  std::uint64_t shader_identity = 0;
  std::uint64_t material_identity = 0;
  std::uint64_t quality_identity = 0;
  ScreenshotPlanV1 screenshot_plan{};
  const std::atomic_bool *cancel_requested = nullptr;
};

[[nodiscard]] std::uint64_t
compute_screenshot_plan_digest_v1(const ScreenshotPlanV1 &plan) noexcept;
[[nodiscard]] std::uint64_t compute_procedural_candidate_manifest_digest_v1(
    const ProceduralCandidateManifestV1 &manifest) noexcept;
[[nodiscard]] ObservatoryStatusV1 validate_screenshot_plan_v1(
    const ScreenshotPlanV1 &plan,
    const OptionalDomainReceiptsV1 &domains) noexcept;
[[nodiscard]] ObservatoryStatusV1 build_procedural_candidate_manifest_v1(
    const ProceduralCandidateRequestV1 &request,
    ProceduralCandidateManifestV1 &output) noexcept;
[[nodiscard]] ObservatoryStatusV1 validate_procedural_candidate_manifest_v1(
    const ProceduralCandidateManifestV1 &manifest) noexcept;

} // namespace latticewake::universe::worldgen::observatory
