#include "universe/worldgen/observatory/snapshot/procedural_candidate_manifest_v1.hpp"

#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>

#include "content/catalog/d4_fixture.hpp"

namespace catalog = latticewake::content::catalog;
namespace worldgen = latticewake::universe::worldgen;
namespace obs = latticewake::universe::worldgen::observatory;
using namespace latticewake::universe;

namespace {
[[noreturn]] void fail(const char *label) {
  std::cerr << "FAILED: " << label << '\n';
  std::exit(1);
}
void check(bool condition, const char *label) {
  if (!condition) fail(label);
}

struct Fixture final {
  catalog::Catalog content{};
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
  obs::ScreenshotPlanV1 plan{};

  Fixture() {
    check(catalog::admit(catalog::make_d4_fixture(), content) ==
              catalog::AdmissionStatus::Valid,
          "catalog");
    std::array<std::uint64_t, kAxisCapacity> ids{};
    std::array<AxisBounds, kAxisCapacity> bounds{};
    for (std::size_t i = 0; i < 4U; ++i) {
      ids[i] = 1001U + i;
      bounds[i] = {-4, 4};
    }
    SchemaStatus schema_status{};
    const auto schema = make_axis_schema(4U, 7004U, 8004U, 4U, 1U, 2U,
                                         ids, bounds, schema_status);
    check(schema_status == SchemaStatus::Valid, "schema");
    const worldgen::WorldGenerationRequest request{
        .schema = schema,
        .world_seed = UINT64_C(0x1234000000000004),
        .budget = {.maximum_nodes =
                       static_cast<std::uint16_t>(worldgen::kMaximumCandidateNodes),
                   .maximum_edges =
                       static_cast<std::uint16_t>(worldgen::kMaximumCandidateEdges),
                   .maximum_placements =
                       static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                   .maximum_work_units = 10000U}};
    check(worldgen::generate_world_candidate(request, content, {}, candidate) ==
              worldgen::WorldgenStatus::Valid,
          "generate");
    check(worldgen::admit_world_candidate(candidate, content, {}, admission) ==
              worldgen::WorldgenStatus::Valid,
          "admit");

    plan.camera_count = 3U;
    plan.still_count = 3U;
    plan.turntable_count = 1U;
    plan.cameras[0] = {1U, 1U, obs::ViewKindV1::Exterior, 1U, 1280U, 720U,
                       candidate.mandatory_axis_mask, 0U};
    plan.cameras[1] = {2U, 1U, obs::ViewKindV1::Traversal, 1U, 1280U, 720U,
                       candidate.mandatory_axis_mask, 0U};
    plan.cameras[2] = {3U, 1U, obs::ViewKindV1::Accessibility, 1U, 1280U,
                       720U, candidate.mandatory_axis_mask, 0U};
    plan.still_camera_ids[0] = 1U;
    plan.still_camera_ids[1] = 2U;
    plan.still_camera_ids[2] = 3U;
    plan.turntable_camera_ids[0] = 1U;
    plan.plan_digest = obs::compute_screenshot_plan_digest_v1(plan);
  }

  obs::ProceduralCandidateRequestV1 request() const {
    return {.candidate = &candidate,
            .admission = &admission,
            .catalog = &content,
            .progression = {},
            .generator_identity = 101U,
            .generator_version = 1U,
            .deterministic_fallback_identity = 102U,
            .domains = {.embodiment = 201U,
                        .enemy_roster = 202U,
                        .mixed_encounter = 203U,
                        .boss_graph = 204U},
            .renderer_identity = 301U,
            .shader_identity = 302U,
            .material_identity = 303U,
            .quality_identity = 304U,
            .screenshot_plan = plan};
  }
};

void positive_and_deterministic() {
  Fixture f{};
  obs::ProceduralCandidateManifestV1 first{};
  auto request = f.request();
  check(obs::build_procedural_candidate_manifest_v1(request, first) ==
            obs::ObservatoryStatusV1::Ready,
        "build");
  check(obs::validate_procedural_candidate_manifest_v1(first) ==
            obs::ObservatoryStatusV1::Ready,
        "validate");
  check(first.dimension == 4U && first.proposal_only == 1U &&
            first.canonical_state == 0U && first.runtime_asset == 0U &&
            first.catalog_promotion == 0U,
        "authority flags");
  obs::ProceduralCandidateManifestV1 second{};
  check(obs::build_procedural_candidate_manifest_v1(request, second) ==
            obs::ObservatoryStatusV1::Ready &&
            std::memcmp(&first, &second, sizeof(first)) == 0,
        "deterministic");

  auto impossible = first;
  impossible.node_count = 0U;
  impossible.manifest_digest =
      obs::compute_procedural_candidate_manifest_digest_v1(impossible);
  check(obs::validate_procedural_candidate_manifest_v1(impossible) ==
            obs::ObservatoryStatusV1::InvalidRequest,
        "redigested impossible manifest");
}

void rejection_is_atomic() {
  Fixture f{};
  obs::ProceduralCandidateManifestV1 output{};
  auto request = f.request();
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::Ready,
        "baseline");
  const auto sentinel = output;

  auto stale = f.admission;
  ++stale.candidate_digest;
  request.admission = &stale;
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::WorldAdmissionRejected &&
            std::memcmp(&output, &sentinel, sizeof(output)) == 0,
        "stale atomic");

  request = f.request();
  request.screenshot_plan.cameras[0].view = obs::ViewKindV1::Hydrology;
  request.screenshot_plan.plan_digest =
      obs::compute_screenshot_plan_digest_v1(request.screenshot_plan);
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::UnsupportedView &&
            std::memcmp(&output, &sentinel, sizeof(output)) == 0,
        "hydrology claim atomic");

  request = f.request();
  request.screenshot_plan.cameras[1].camera_id = 1U;
  request.screenshot_plan.plan_digest =
      obs::compute_screenshot_plan_digest_v1(request.screenshot_plan);
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::DuplicateIdentity,
        "duplicate camera");

  request = f.request();
  request.screenshot_plan.cameras[2].accessibility_equivalent = 0U;
  request.screenshot_plan.plan_digest =
      obs::compute_screenshot_plan_digest_v1(request.screenshot_plan);
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::MissingAccessibilityEquivalent,
        "accessibility");

  request = f.request();
  request.screenshot_plan.cameras[3].camera_id = 99U;
  request.screenshot_plan.plan_digest =
      obs::compute_screenshot_plan_digest_v1(request.screenshot_plan);
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::InvalidRequest,
        "noncanonical inactive camera");

  std::atomic_bool cancel{true};
  request = f.request();
  request.cancel_requested = &cancel;
  check(obs::build_procedural_candidate_manifest_v1(request, output) ==
            obs::ObservatoryStatusV1::Cancelled &&
            std::memcmp(&output, &sentinel, sizeof(output)) == 0,
        "cancel atomic");
}
} // namespace

int main() {
  positive_and_deterministic();
  rejection_is_atomic();
  std::cout << "procedural_candidate_manifest_v1_test: ok\n";
}
