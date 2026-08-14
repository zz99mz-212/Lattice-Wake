#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace e = latticewake::sim::actors::embodiment;
namespace g = latticewake::actors::generation::embodiment;
namespace r = latticewake::sim::encounter::generation;

namespace {

[[noreturn]] void fail(const char *label, const r::EnemyRosterStatusV1 actual,
                       const r::EnemyRosterStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, const r::EnemyRosterStatusV1 actual,
            const r::EnemyRosterStatusV1 expected = r::EnemyRosterStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

g::GenerationRequestV1 embodiment_request(const std::uint64_t identity,
                                           const std::uint64_t seed) {
  g::GenerationRequestV1 request{};
  request.stable_identity = identity;
  request.explicit_seed = seed;
  request.receipts = {101U, 103U, 107U, 109U};
  request.culture_receipt_id = 113U;
  request.faction_receipt_id = 127U;
  request.role_receipt_id = 131U;
  request.ethical_disposition_receipt_id = 137U;
  return request;
}

r::EnemyRosterLawReceiptsV1 receipts() {
  return {101U, 103U, 127U, 139U, 149U, 151U, {}};
}

e::MultiBodyBossGraphV1 boss_graph(const std::uint64_t roster_identity) {
  e::MultiBodyBossGraphV1 graph{};
  graph.encounter_identity = roster_identity;
  graph.component_count = 3U;
  graph.link_count = 3U;
  graph.components[0] = {701U, roster_identity, 1U, 0x0003U, 0U, {}};
  graph.components[1] = {702U, roster_identity, 2U, 0x000CU, 0U, {}};
  graph.components[2] = {703U, roster_identity, 3U, 0x0030U, 0U, {}};
  graph.links[0] = {0U, 1U, e::BossLinkKindV1::Energy, 0U, 8U, 0U};
  graph.links[1] = {0U, 2U, e::BossLinkKindV1::Command, 0U, 8U, 0U};
  graph.links[2] = {1U, 2U, e::BossLinkKindV1::Heat, 0U, 4U, 0U};
  e::seal_multi_body_boss(graph);
  return graph;
}

r::EnemyRosterEntryV1 entry(const std::uint64_t identity, const std::uint64_t seed,
                             const r::EnemyTierV1 tier, const std::uint8_t index,
                             const std::uint64_t roster_identity) {
  g::GenerationResultV1 generated{};
  if (g::generate_embodiment(embodiment_request(identity, seed), generated) != e::EmbodimentStatus::Ready) std::exit(2);
  r::EnemyRosterEntryV1 value{};
  value.stable_enemy_identity = identity;
  value.embodiment = generated.manifest;
  value.embodiment_admission = generated.admission;
  value.tier = tier;
  value.doctrine = static_cast<r::EnemyDoctrineV1>(index % 16U);
  value.team_role = static_cast<r::EnemyTeamRoleV1>(index % 16U);
  value.sensory_profile = static_cast<r::SensoryProfileV1>(index % 8U);
  value.primary_counter = static_cast<r::PlayerCounterClassV1>(index % 8U);
  value.secondary_counter = static_cast<r::PlayerCounterClassV1>((index + 1U) % 8U);
  value.field_interaction = static_cast<r::FieldInteractionV1>(index % 8U);
  value.dimensional_strategy = static_cast<r::DimensionalStrategyV1>(index % 8U);
  value.squad_index = static_cast<std::uint8_t>(index % 4U);
  if (tier == r::EnemyTierV1::MultiBodyBoss) {
    value.has_multi_body_graph = 1U;
    value.multi_body_graph = boss_graph(roster_identity);
  }
  return value;
}

r::EnemyRosterRequestV1 valid_request() {
  r::EnemyRosterRequestV1 request{};
  request.roster_identity = 601U;
  request.explicit_seed = 607U;
  request.receipts = receipts();
  request.entry_count = 7U;
  request.entries[0] = entry(201U, 211U, r::EnemyTierV1::Ordinary, 0U, request.roster_identity);
  request.entries[1] = entry(202U, 223U, r::EnemyTierV1::Elite, 1U, request.roster_identity);
  request.entries[2] = entry(203U, 227U, r::EnemyTierV1::EnemyChampion, 2U, request.roster_identity);
  request.entries[2].primary_counter = r::PlayerCounterClassV1::TeamCoordination;
  request.entries[2].secondary_counter = r::PlayerCounterClassV1::ObservationAndDeception;
  request.entries[3] = entry(204U, 229U, r::EnemyTierV1::Echo, 3U, request.roster_identity);
  request.entries[4] = entry(205U, 233U, r::EnemyTierV1::RivalSquad, 4U, request.roster_identity);
  request.entries[5] = entry(206U, 239U, r::EnemyTierV1::Miniboss, 5U, request.roster_identity);
  request.entries[6] = entry(207U, 241U, r::EnemyTierV1::MultiBodyBoss, 6U, request.roster_identity);
  return request;
}

void expect_unchanged(const char *label, const r::EnemyRosterGenerationResultV1 &actual,
                      const r::EnemyRosterGenerationResultV1 &expected) {
  if (std::memcmp(&actual, &expected, sizeof(actual)) != 0) {
    std::cerr << label << ": output changed\n";
    std::exit(3);
  }
}

void positive_controls() {
  const auto request = valid_request();
  r::EnemyRosterGenerationResultV1 first{};
  expect("generate", r::generate_enemy_roster(request, first));
  expect("validate", r::validate_enemy_roster(first.roster));
  if (first.admission.entry_count != 7U || first.admission.boss_count != 1U ||
      first.roster.mechanical_signature_count < 3U || first.roster.doctrine_role_count < 3U ||
      first.roster.sensory_profile_count < 2U || first.roster.counter_class_count < 3U) std::exit(4);
  r::EnemyRosterGenerationResultV1 second{};
  expect("deterministic", r::generate_enemy_roster(request, second));
  if (std::memcmp(&first, &second, sizeof(first)) != 0) std::exit(5);
  expect("legal component action", r::admit_enemy_roster_boss_action(first.roster, 6U, 1U, 0x0004U));
  expect("illegal component action", r::admit_enemy_roster_boss_action(first.roster, 6U, 1U, 0x0002U),
         r::EnemyRosterStatusV1::InvalidBossAction);
  expect("non-boss action", r::admit_enemy_roster_boss_action(first.roster, 0U, 0U, 1U),
         r::EnemyRosterStatusV1::InvalidBossAction);
}

void atomic_and_receipt_controls() {
  auto request = valid_request();
  r::EnemyRosterGenerationResultV1 output{};
  expect("baseline", r::generate_enemy_roster(request, output));
  const auto sentinel = output;
  request.cancellation_requested = 1U;
  expect("cancelled", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::Cancelled);
  expect_unchanged("cancelled atomic", output, sentinel);
  request.cancellation_requested = 2U;
  expect("invalid cancellation", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidCancellation);
  expect_unchanged("invalid cancellation atomic", output, sentinel);
  request = valid_request();
  request.receipts.objective_receipt_id = 0U;
  expect("missing objective", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidReceipt);
  expect_unchanged("receipt atomic", output, sentinel);
  request = valid_request();
  request.entries[0].embodiment_admission.manifest_digest ^= 1U;
  expect("forged admission", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidAdmission);
  expect_unchanged("admission atomic", output, sentinel);
  request = valid_request();
  request.reserved0[0] = 1U;
  expect("reserved request", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidCount);
  expect_unchanged("reserved atomic", output, sentinel);
}

void diversity_negative_controls() {
  auto request = valid_request();
  r::EnemyRosterGenerationResultV1 output{};
  request.entries[3] = request.entries[0];
  expect("exact duplicate", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::DuplicateEntry);

  request = valid_request();
  // Scalar health/damage knobs are absent; a same-signature role pair is a
  // near clone even if its stable identity and seed differ.
  request.entries[3] = request.entries[0];
  request.entries[3].stable_enemy_identity = 999U;
  request.entries[3].embodiment.stable_identity = 999U;
  request.entries[3].embodiment_admission.stable_identity = 999U;
  request.entries[3].sensory_profile = r::SensoryProfileV1::FieldResonance;
  request.entries[3].doctrine = r::EnemyDoctrineV1::Guard;
  e::seal_embodiment(request.entries[3].embodiment);
  if (e::admit_embodiment(request.entries[3].embodiment, request.entries[3].embodiment_admission) != e::EmbodimentStatus::Ready) std::exit(6);
  expect("near clone", r::generate_enemy_roster(request, output),
         r::EnemyRosterStatusV1::NearCloneRejected);

  request = valid_request();
  request.entries[2] = request.entries[1];
  request.entries[2].stable_enemy_identity = 998U;
  request.entries[2].embodiment.stable_identity = 998U;
  request.entries[2].embodiment_admission.stable_identity = 998U;
  request.entries[2].tier = r::EnemyTierV1::EnemyChampion;
  request.entries[2].doctrine = r::EnemyDoctrineV1::Guard;
  request.entries[2].field_interaction = r::FieldInteractionV1::Acoustic;
  request.entries[2].primary_counter = request.entries[1].secondary_counter;
  request.entries[2].secondary_counter = request.entries[1].primary_counter;
  e::seal_embodiment(request.entries[2].embodiment);
  if (e::admit_embodiment(request.entries[2].embodiment, request.entries[2].embodiment_admission) != e::EmbodimentStatus::Ready) std::exit(7);
  expect("elite champion diversity", r::generate_enemy_roster(request, output),
         r::EnemyRosterStatusV1::InsufficientEliteChampionDiversity);

  request = valid_request();
  for (std::size_t index = 0; index < 4U; ++index) {
    request.entries[index].tier = r::EnemyTierV1::Ordinary;
    request.entries[index].doctrine = r::EnemyDoctrineV1::Pursuit;
    request.entries[index].team_role = r::EnemyTeamRoleV1::Vanguard;
    request.entries[index].sensory_profile = r::SensoryProfileV1::Optical;
    request.entries[index].primary_counter = r::PlayerCounterClassV1::CoverAndOcclusion;
    request.entries[index].secondary_counter = r::PlayerCounterClassV1::MobilityAndPositioning;
  }
  request.entry_count = 4U;
  expect("roster diversity", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InsufficientRosterDiversity);
}

void boss_negative_controls() {
  auto request = valid_request();
  r::EnemyRosterGenerationResultV1 output{};
  request.entries[6].multi_body_graph.components[2].retired = 1U;
  e::seal_multi_body_boss(request.entries[6].multi_body_graph);
  expect("retired graph", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidBossGraph);
  request = valid_request();
  request.entries[6].multi_body_graph.encounter_identity = 9999U;
  e::seal_multi_body_boss(request.entries[6].multi_body_graph);
  expect("wrong boss parent", r::generate_enemy_roster(request, output), r::EnemyRosterStatusV1::InvalidBossGraph);
}

} // namespace

int main() {
  positive_controls();
  atomic_and_receipt_controls();
  diversity_negative_controls();
  boss_negative_controls();
  return 0;
}
