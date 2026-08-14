#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/actors/embodiment/embodiment_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace e = latticewake::sim::actors::embodiment;
namespace g = latticewake::actors::generation::embodiment;

namespace {

[[noreturn]] void fail(const char *label, const e::EmbodimentStatus actual,
                       const e::EmbodimentStatus expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, const e::EmbodimentStatus actual,
            const e::EmbodimentStatus expected = e::EmbodimentStatus::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

g::GenerationRequestV1 request(const std::uint64_t identity,
                                const std::uint64_t seed) {
  g::GenerationRequestV1 value{};
  value.stable_identity = identity;
  value.explicit_seed = seed;
  value.receipts = {19U, 23U, 29U, 31U};
  value.culture_receipt_id = 37U;
  value.faction_receipt_id = 41U;
  value.role_receipt_id = 43U;
  value.ethical_disposition_receipt_id = 47U;
  return value;
}

void expect_unchanged(const char *label, const g::GenerationResultV1 &left,
                      const g::GenerationResultV1 &right) {
  if (std::memcmp(&left, &right, sizeof(left)) != 0) {
    std::cerr << label << ": output changed on failed request\n";
    std::exit(2);
  }
}

e::MultiBodyBossGraphV1 boss_graph() {
  e::MultiBodyBossGraphV1 graph{};
  graph.encounter_identity = 9001U;
  graph.component_count = 3U;
  graph.link_count = 3U;
  graph.components[0] = {101U, 9001U, 1U, 0x0003U, 0U, {}};
  graph.components[1] = {102U, 9001U, 2U, 0x000CU, 0U, {}};
  graph.components[2] = {103U, 9001U, 3U, 0x0030U, 0U, {}};
  graph.links[0] = {0U, 1U, e::BossLinkKindV1::Energy, 0U, 8U, 0U};
  graph.links[1] = {0U, 2U, e::BossLinkKindV1::Command, 0U, 8U, 0U};
  graph.links[2] = {1U, 2U, e::BossLinkKindV1::Heat, 0U, 4U, 0U};
  e::seal_multi_body_boss(graph);
  return graph;
}

void generation_controls() {
  const auto valid_request = request(101U, 202U);
  g::GenerationResultV1 first{};
  expect("generate first", g::generate_embodiment(valid_request, first));
  expect("generated manifest", e::validate_embodiment(first.manifest));
  if (first.admission.stable_identity != valid_request.stable_identity ||
      first.admission.mechanical_domain_count != 10U ||
      first.admission.retained_bytes != sizeof(e::EmbodimentManifestV1)) std::exit(3);

  g::GenerationResultV1 second{};
  expect("deterministic duplicate", g::generate_embodiment(valid_request, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) std::exit(4);

  auto mutated_request = valid_request;
  mutated_request.explicit_seed = 203U;
  g::GenerationResultV1 different{};
  expect("different seed", g::generate_embodiment(mutated_request, different));
  if (first.manifest.canonical_digest == different.manifest.canonical_digest) std::exit(5);

  const g::GenerationResultV1 sentinel = first;
  auto bad = valid_request;
  bad.cancellation_requested = 1U;
  expect("cancelled", g::generate_embodiment(bad, first), e::EmbodimentStatus::Cancelled);
  expect_unchanged("cancelled atomic", first, sentinel);
  bad.cancellation_requested = 2U;
  expect("invalid cancel", g::generate_embodiment(bad, first), e::EmbodimentStatus::InvalidCancellation);
  expect_unchanged("invalid cancel atomic", first, sentinel);
  bad = valid_request;
  bad.receipts.habitat_receipt_id = 0U;
  expect("missing receipt", g::generate_embodiment(bad, first), e::EmbodimentStatus::InvalidIdentity);
  expect_unchanged("missing receipt atomic", first, sentinel);
  bad = valid_request;
  bad.reserved[0] = 1U;
  expect("reserved request", g::generate_embodiment(bad, first), e::EmbodimentStatus::ReservedNonZero);
  expect_unchanged("reserved request atomic", first, sentinel);
}

void manifest_negative_controls() {
  g::GenerationResultV1 generated{};
  expect("generate valid", g::generate_embodiment(request(401U, 503U), generated));
  auto bad = generated.manifest;
  bad.segments[1].parent_segment_id = 9999U;
  e::seal_embodiment(bad);
  expect("disconnected", e::validate_embodiment(bad), e::EmbodimentStatus::DisconnectedTopology);

  bad = generated.manifest;
  bad.support_medium = e::SupportMediumV1::Atmosphere;
  bad.locomotion_count = 1U;
  bad.locomotion[0] = e::LocomotionModeV1::Walk;
  bad.locomotion[1] = e::LocomotionModeV1::Walk;
  e::seal_embodiment(bad);
  expect("atmosphere mismatch", e::validate_embodiment(bad), e::EmbodimentStatus::UnsupportedMedium);

  bad = generated.manifest;
  bad.dimensional_access.hidden_axis_sense_mask = 0x8000U;
  e::seal_embodiment(bad);
  expect("hidden axis mismatch", e::validate_embodiment(bad), e::EmbodimentStatus::InvalidDimensionalAccess);

  bad = generated.manifest;
  bad.canonical_digest ^= 1U;
  expect("digest tamper", e::validate_embodiment(bad), e::EmbodimentStatus::NonCanonicalDigest);

  const auto immutable = generated.manifest;
  e::EmbodimentAdmissionReceiptV1 receipt{};
  expect("admit valid", e::admit_embodiment(immutable, receipt));
  const auto receipt_sentinel = receipt;
  bad = immutable;
  bad.equipment_interfaces[0] = 0U;
  e::seal_embodiment(bad);
  expect("equipment invalid", e::admit_embodiment(bad, receipt), e::EmbodimentStatus::InvalidEquipment);
  if (std::memcmp(&receipt, &receipt_sentinel, sizeof(receipt)) != 0) std::exit(6);
}

void diversity_and_independence_controls() {
  g::GenerationResultV1 left{};
  g::GenerationResultV1 right{};
  expect("left", g::generate_embodiment(request(611U, 701U), left));
  // Faction, role, culture, and ethical disposition are copied independent of
  // morphology. Holding the embodied seed/identity fixed must not change a
  // mechanical signature when any of these social receipts changes.
  auto same_body_different_culture = request(611U, 701U);
  same_body_different_culture.culture_receipt_id = 8001U;
  same_body_different_culture.faction_receipt_id = 8002U;
  same_body_different_culture.role_receipt_id = 8003U;
  same_body_different_culture.ethical_disposition_receipt_id = 8004U;
  expect("culture independent", g::generate_embodiment(same_body_different_culture, right));
  if (e::mechanical_distance(left.manifest, right.manifest) != 0U) std::exit(7);
  const std::array<e::EmbodimentManifestV1, 1> admitted{left.manifest};
  expect("near clone", e::reject_near_clone(right.manifest, admitted.data(), admitted.size(), 3U),
         e::EmbodimentStatus::NearCloneRejected);

  auto materially_different = request(613U, 707U);
  g::GenerationResultV1 third{};
  expect("third", g::generate_embodiment(materially_different, third));
  if (e::mechanical_distance(left.manifest, third.manifest) == 0U) std::exit(8);
  expect("valid diversity check", e::reject_near_clone(third.manifest, admitted.data(), admitted.size(), 1U));
}

void boss_controls() {
  const auto valid = boss_graph();
  expect("valid boss", e::validate_multi_body_boss(valid));
  expect("legal boss action", e::admit_boss_component_action(valid, 1U, 0x0004U));
  expect("action outside authority", e::admit_boss_component_action(valid, 1U, 0x0002U),
         e::EmbodimentStatus::InvalidBossAction);
  auto bad = valid;
  bad.components[1].retired = 1U;
  e::seal_multi_body_boss(bad);
  expect("retired link rejects", e::validate_multi_body_boss(bad), e::EmbodimentStatus::InvalidBossGraph);
  auto retired = valid;
  retired.components[2].retired = 1U;
  retired.link_count = 2U;
  retired.links[0] = {0U, 1U, e::BossLinkKindV1::Energy, 0U, 8U, 0U};
  retired.links[1] = {0U, 1U, e::BossLinkKindV1::Command, 0U, 8U, 0U};
  retired.links[2] = {};
  e::seal_multi_body_boss(retired);
  expect("valid retired component", e::validate_multi_body_boss(retired));
  expect("retired action", e::admit_boss_component_action(retired, 2U, 0x0010U),
         e::EmbodimentStatus::InvalidBossAction);
  bad = valid;
  bad.links[1].kind = e::BossLinkKindV1::Energy;
  e::seal_multi_body_boss(bad);
  expect("missing command", e::validate_multi_body_boss(bad), e::EmbodimentStatus::InvalidBossGraph);
  bad = valid;
  bad.components[2].stable_component_identity = bad.components[1].stable_component_identity;
  e::seal_multi_body_boss(bad);
  expect("duplicate component", e::validate_multi_body_boss(bad), e::EmbodimentStatus::InvalidBossGraph);
}

} // namespace

int main() {
  generation_controls();
  manifest_negative_controls();
  diversity_and_independence_controls();
  boss_controls();
  return 0;
}
