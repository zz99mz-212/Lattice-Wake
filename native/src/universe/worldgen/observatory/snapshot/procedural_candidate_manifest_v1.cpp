#include "universe/worldgen/observatory/snapshot/procedural_candidate_manifest_v1.hpp"

#include <type_traits>

namespace latticewake::universe::worldgen::observatory {
namespace {
constexpr std::uint64_t kFnvOffset = UINT64_C(1469598103934665603);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void mix(std::uint64_t &digest, std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    digest ^= (value >> shift) & UINT64_C(0xff);
    digest *= kFnvPrime;
  }
}

bool cancelled(const std::atomic_bool *flag) noexcept {
  return flag != nullptr && flag->load(std::memory_order_relaxed);
}

bool valid_view(ViewKindV1 view) noexcept {
  return view >= ViewKindV1::Exterior && view <= ViewKindV1::Accessibility;
}
} // namespace

std::uint64_t
compute_screenshot_plan_digest_v1(const ScreenshotPlanV1 &plan) noexcept {
  auto digest = kFnvOffset;
  mix(digest, plan.version);
  mix(digest, static_cast<std::uint8_t>(plan.capture_class));
  mix(digest, plan.camera_count);
  mix(digest, plan.still_count);
  mix(digest, plan.turntable_count);
  const auto camera_count =
      std::min<std::size_t>(plan.camera_count, plan.cameras.size());
  const auto still_count =
      std::min<std::size_t>(plan.still_count, plan.still_camera_ids.size());
  const auto turntable_count = std::min<std::size_t>(
      plan.turntable_count, plan.turntable_camera_ids.size());
  for (std::size_t i = 0; i < camera_count; ++i) {
    const auto &entry = plan.cameras[i];
    mix(digest, entry.camera_id);
    mix(digest, entry.revision);
    mix(digest, static_cast<std::uint8_t>(entry.view));
    mix(digest, entry.accessibility_equivalent);
    mix(digest, entry.width);
    mix(digest, entry.height);
    mix(digest, entry.selected_axis_mask);
  }
  for (std::size_t i = 0; i < still_count; ++i)
    mix(digest, plan.still_camera_ids[i]);
  for (std::size_t i = 0; i < turntable_count; ++i)
    mix(digest, plan.turntable_camera_ids[i]);
  return digest;
}

std::uint64_t compute_procedural_candidate_manifest_digest_v1(
    const ProceduralCandidateManifestV1 &manifest) noexcept {
  auto digest = kFnvOffset;
  mix(digest, manifest.version);
  mix(digest, static_cast<std::uint8_t>(manifest.capture_class));
  mix(digest, manifest.dimension);
  mix(digest, manifest.proposal_only);
  mix(digest, manifest.canonical_state);
  mix(digest, manifest.runtime_asset);
  mix(digest, manifest.catalog_promotion);
  mix(digest, manifest.generator_identity);
  mix(digest, manifest.generator_version);
  mix(digest, manifest.deterministic_fallback_identity);
  mix(digest, manifest.world_seed);
  mix(digest, manifest.world_candidate_digest);
  mix(digest, manifest.world_evidence_head);
  mix(digest, manifest.content_head);
  mix(digest, manifest.progression_policy_digest);
  mix(digest, manifest.schema_identity);
  mix(digest, manifest.mandatory_axis_mask);
  mix(digest, manifest.node_count);
  mix(digest, manifest.edge_count);
  mix(digest, manifest.placement_count);
  mix(digest, manifest.domains.climate);
  mix(digest, manifest.domains.terrain);
  mix(digest, manifest.domains.hydrology);
  mix(digest, manifest.domains.ecology);
  mix(digest, manifest.domains.embodiment);
  mix(digest, manifest.domains.enemy_roster);
  mix(digest, manifest.domains.mixed_encounter);
  mix(digest, manifest.domains.boss_graph);
  mix(digest, manifest.renderer_identity);
  mix(digest, manifest.shader_identity);
  mix(digest, manifest.material_identity);
  mix(digest, manifest.quality_identity);
  mix(digest, manifest.screenshot_plan_digest);
  return digest;
}

ObservatoryStatusV1 validate_screenshot_plan_v1(
    const ScreenshotPlanV1 &plan,
    const OptionalDomainReceiptsV1 &domains) noexcept {
  if (plan.version != kProceduralCandidateManifestVersionV1 ||
      plan.capture_class != CaptureClassV1::CandidateReview)
    return ObservatoryStatusV1::InvalidRequest;
  if (plan.camera_count == 0U || plan.camera_count > kMaximumObservatoryCamerasV1 ||
      plan.still_count > kMaximumObservatoryStillsV1 ||
      plan.turntable_count > kMaximumObservatoryTurntablesV1)
    return ObservatoryStatusV1::CapacityExceeded;
  for (std::size_t i = 0; i < plan.camera_count; ++i) {
    const auto &entry = plan.cameras[i];
    if (entry.camera_id == 0U || entry.revision == 0U ||
        !valid_view(entry.view) || entry.width == 0U || entry.height == 0U ||
        entry.width > 1280U || entry.height > 720U ||
        entry.selected_axis_mask == 0U || entry.reserved != 0U)
      return ObservatoryStatusV1::InvalidRequest;
    if (entry.accessibility_equivalent == 0U)
      return ObservatoryStatusV1::MissingAccessibilityEquivalent;
    if ((entry.view == ViewKindV1::Hydrology && domains.hydrology == 0U) ||
        ((entry.view == ViewKindV1::Weather || entry.view == ViewKindV1::DayNight) &&
         domains.climate == 0U))
      return ObservatoryStatusV1::UnsupportedView;
    for (std::size_t prior = 0; prior < i; ++prior)
      if (plan.cameras[prior].camera_id == entry.camera_id)
        return ObservatoryStatusV1::DuplicateIdentity;
  }
  const auto has_camera = [&plan](std::uint32_t id) noexcept {
    for (std::size_t i = 0; i < plan.camera_count; ++i)
      if (plan.cameras[i].camera_id == id) return true;
    return false;
  };
  for (std::size_t i = 0; i < plan.still_count; ++i)
    if (!has_camera(plan.still_camera_ids[i]))
      return ObservatoryStatusV1::InvalidRequest;
  for (std::size_t i = 0; i < plan.turntable_count; ++i)
    if (!has_camera(plan.turntable_camera_ids[i]))
      return ObservatoryStatusV1::InvalidRequest;
  for (std::size_t i = plan.camera_count; i < plan.cameras.size(); ++i) {
    const auto &entry = plan.cameras[i];
    if (entry.camera_id != 0U || entry.revision != 0U ||
        entry.view != ViewKindV1::Exterior ||
        entry.accessibility_equivalent != 0U || entry.width != 0U ||
        entry.height != 0U || entry.selected_axis_mask != 0U ||
        entry.reserved != 0U)
      return ObservatoryStatusV1::InvalidRequest;
  }
  for (std::size_t i = plan.still_count; i < plan.still_camera_ids.size(); ++i)
    if (plan.still_camera_ids[i] != 0U)
      return ObservatoryStatusV1::InvalidRequest;
  for (std::size_t i = plan.turntable_count;
       i < plan.turntable_camera_ids.size(); ++i)
    if (plan.turntable_camera_ids[i] != 0U)
      return ObservatoryStatusV1::InvalidRequest;
  if (plan.plan_digest != compute_screenshot_plan_digest_v1(plan))
    return ObservatoryStatusV1::NonCanonicalDigest;
  return ObservatoryStatusV1::Ready;
}

ObservatoryStatusV1 build_procedural_candidate_manifest_v1(
    const ProceduralCandidateRequestV1 &request,
    ProceduralCandidateManifestV1 &output) noexcept {
  if (cancelled(request.cancel_requested)) return ObservatoryStatusV1::Cancelled;
  if (request.candidate == nullptr || request.admission == nullptr ||
      request.catalog == nullptr || request.generator_identity == 0U ||
      request.generator_version == 0U ||
      request.deterministic_fallback_identity == 0U ||
      request.renderer_identity == 0U || request.quality_identity == 0U)
    return ObservatoryStatusV1::InvalidRequest;
  if (!world_admission_matches(*request.admission, *request.candidate,
                               *request.catalog, request.progression))
    return ObservatoryStatusV1::WorldAdmissionRejected;
  const auto plan_status =
      validate_screenshot_plan_v1(request.screenshot_plan, request.domains);
  if (plan_status != ObservatoryStatusV1::Ready) return plan_status;
  const auto admitted_axis_mask = static_cast<std::uint16_t>(
      (UINT16_C(1) << request.candidate->schema.dimension) - UINT16_C(1));
  for (std::size_t i = 0; i < request.screenshot_plan.camera_count; ++i)
    if ((request.screenshot_plan.cameras[i].selected_axis_mask &
         static_cast<std::uint16_t>(~admitted_axis_mask)) != 0U)
      return ObservatoryStatusV1::InvalidRequest;
  if (cancelled(request.cancel_requested)) return ObservatoryStatusV1::Cancelled;

  ProceduralCandidateManifestV1 candidate{};
  candidate.dimension = request.candidate->schema.dimension;
  candidate.generator_identity = request.generator_identity;
  candidate.generator_version = request.generator_version;
  candidate.deterministic_fallback_identity =
      request.deterministic_fallback_identity;
  candidate.world_seed = request.candidate->world_seed;
  candidate.world_candidate_digest = request.candidate->candidate_digest;
  candidate.world_evidence_head = request.admission->evidence_head;
  candidate.content_head = request.candidate->content_head;
  candidate.progression_policy_digest =
      request.candidate->progression_policy_digest;
  candidate.schema_identity = request.candidate->schema.schema_digest;
  candidate.mandatory_axis_mask = request.candidate->mandatory_axis_mask;
  candidate.node_count = request.candidate->node_count;
  candidate.edge_count = request.candidate->edge_count;
  candidate.placement_count = request.candidate->placement_count;
  candidate.domains = request.domains;
  candidate.renderer_identity = request.renderer_identity;
  candidate.shader_identity = request.shader_identity;
  candidate.material_identity = request.material_identity;
  candidate.quality_identity = request.quality_identity;
  candidate.screenshot_plan_digest = request.screenshot_plan.plan_digest;
  candidate.manifest_digest =
      compute_procedural_candidate_manifest_digest_v1(candidate);
  if (candidate.manifest_digest == 0U)
    return ObservatoryStatusV1::NonCanonicalDigest;
  if (cancelled(request.cancel_requested)) return ObservatoryStatusV1::Cancelled;
  output = candidate;
  return ObservatoryStatusV1::Ready;
}

ObservatoryStatusV1 validate_procedural_candidate_manifest_v1(
    const ProceduralCandidateManifestV1 &manifest) noexcept {
  if (manifest.version != kProceduralCandidateManifestVersionV1 ||
      manifest.capture_class != CaptureClassV1::CandidateReview ||
      manifest.dimension < 4U || manifest.dimension > 12U ||
      manifest.proposal_only != 1U || manifest.canonical_state != 0U ||
      manifest.runtime_asset != 0U || manifest.catalog_promotion != 0U ||
      manifest.generator_identity == 0U || manifest.generator_version == 0U ||
      manifest.deterministic_fallback_identity == 0U ||
      manifest.world_seed == 0U || manifest.world_candidate_digest == 0U ||
      manifest.world_evidence_head == 0U || manifest.content_head == 0U ||
      manifest.schema_identity == 0U || manifest.mandatory_axis_mask == 0U ||
      manifest.node_count == 0U ||
      manifest.node_count > kMaximumCandidateNodes ||
      manifest.edge_count > kMaximumCandidateEdges ||
      manifest.placement_count == 0U ||
      manifest.placement_count > kMaximumPlacements || manifest.reserved != 0U ||
      manifest.renderer_identity == 0U || manifest.quality_identity == 0U ||
      manifest.screenshot_plan_digest == 0U)
    return ObservatoryStatusV1::InvalidRequest;
  if (manifest.manifest_digest !=
      compute_procedural_candidate_manifest_digest_v1(manifest))
    return ObservatoryStatusV1::NonCanonicalDigest;
  return ObservatoryStatusV1::Ready;
}

static_assert(std::is_trivially_copyable_v<ProceduralCandidateManifestV1>);
static_assert(std::is_trivially_copyable_v<ScreenshotPlanV1>);
static_assert(sizeof(ProceduralCandidateManifestV1) <= 512U);
static_assert(sizeof(ScreenshotPlanV1) <= 1024U);

} // namespace latticewake::universe::worldgen::observatory
