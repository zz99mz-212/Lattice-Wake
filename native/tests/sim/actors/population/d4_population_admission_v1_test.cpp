#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "actors/population/population_lifecycle_v1.hpp"
#include "sim/actors/actor.hpp"
#include "sim/actors/population/d4_population_admission_v1.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace e = latticewake::sim::actors::embodiment;
namespace g = latticewake::actors::generation::embodiment;
namespace l = latticewake::actors::population;
namespace p = latticewake::sim::actors::population;
namespace r = latticewake::sim::encounter::generation;
namespace a = latticewake::sim::actors;

namespace {

[[noreturn]] void fail(const char *label, const p::D4PopulationAdmissionStatusV1 actual,
                       const p::D4PopulationAdmissionStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, const p::D4PopulationAdmissionStatusV1 actual,
            const p::D4PopulationAdmissionStatusV1 expected = p::D4PopulationAdmissionStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

void expect_population(const char *label, const l::PopulationStatusV1 actual) {
  if (actual != l::PopulationStatusV1::Ready) {
    std::cerr << label << ": population=" << static_cast<unsigned>(actual) << '\n';
    std::exit(2);
  }
}

l::PopulationLawReceiptsV1 population_receipts() { return {11U, 13U, 17U, 19U, {}}; }

l::PopulationInitializeRequestV1 initialization() {
  l::PopulationInitializeRequestV1 value{};
  value.population_identity = 23U;
  value.receipts = population_receipts();
  value.initial_matter_units = 200U;
  value.initial_energy_units = 200U;
  return value;
}

l::ResidentCandidateV1 resident(const std::uint64_t identity, const std::uint64_t seed,
                                const std::uint64_t event_identity, const std::uint64_t start_time,
                                const l::ResidentRoleV1 role) {
  g::GenerationRequestV1 request{};
  request.stable_identity = identity;
  request.explicit_seed = seed;
  request.receipts = {11U, 13U, 41U, 43U};
  request.culture_receipt_id = 31U;
  request.faction_receipt_id = 37U;
  request.role_receipt_id = 47U;
  request.ethical_disposition_receipt_id = 53U;
  g::GenerationResultV1 generated{};
  if (g::generate_embodiment(request, generated) != e::EmbodimentStatus::Ready) std::exit(3);
  l::ResidentCandidateV1 value{};
  value.stable_identity = identity;
  value.embodiment = generated.manifest;
  value.embodiment_admission = generated.admission;
  value.culture_receipt_id = 31U;
  value.faction_receipt_id = 37U;
  value.role_receipt_id = 47U;
  value.ethical_disposition_receipt_id = 53U;
  value.role = role;
  value.origin.grammar = generated.manifest.origin;
  value.origin.causal_event_identity = event_identity;
  value.origin.habitat_receipt_id = 13U;
  value.origin.commenced_proper_time = start_time;
  value.origin.mature_after_proper_time = start_time + 3U;
  value.origin.matter_cost_units = 10U;
  value.origin.energy_cost_units = 9U;
  return value;
}

r::EnemyRosterGenerationResultV1 enemy_roster(const l::ResidentCandidateV1 &enemy) {
  r::EnemyRosterRequestV1 request{};
  request.roster_identity = 811U;
  request.explicit_seed = 813U;
  request.receipts = {11U, 13U, 37U, 817U, 821U, 823U, {}};
  request.entry_count = 1U;
  auto &entry = request.entries[0];
  entry.stable_enemy_identity = enemy.stable_identity;
  entry.embodiment = enemy.embodiment;
  entry.embodiment_admission = enemy.embodiment_admission;
  entry.tier = r::EnemyTierV1::Echo;
  entry.doctrine = r::EnemyDoctrineV1::Pursuit;
  entry.team_role = r::EnemyTeamRoleV1::Vanguard;
  entry.sensory_profile = r::SensoryProfileV1::Optical;
  entry.primary_counter = r::PlayerCounterClassV1::CoverAndOcclusion;
  entry.secondary_counter = r::PlayerCounterClassV1::MobilityAndPositioning;
  r::EnemyRosterGenerationResultV1 output{};
  if (r::generate_enemy_roster(request, output) != r::EnemyRosterStatusV1::Ready) std::exit(4);
  return output;
}

l::PopulationEventV1 event(const std::uint64_t identity, const std::uint64_t sequence,
                            const std::uint64_t time, const l::PopulationEventKindV1 kind,
                            const std::uint64_t resident_identity) {
  l::PopulationEventV1 value{};
  value.event_identity = identity;
  value.event_sequence = sequence;
  value.proper_time = time;
  value.kind = kind;
  value.target_resident_identity = resident_identity;
  return value;
}

struct Fixture final {
  l::PopulationLifecycleStateV1 population{};
  r::EnemyRosterGenerationResultV1 roster{};
  a::ActorRoster actors{911U};
  a::ActorId wayfarer{};
  a::ActorId echo{};
};

a::ActorDefinition actor_definition(const std::uint64_t serial, const a::Team team,
                                    const a::ArchetypeClass archetype) {
  a::ActorDefinition value{};
  value.content_generation = 911U;
  value.identity = {23U, serial};
  value.archetype = {archetype, static_cast<std::uint32_t>(serial), 1U};
  value.team = team;
  value.resources.vitality = {{1000}, {1000}};
  value.resources.stability = {{1000}, {1000}};
  value.resources.lattice_energy = {{1000}, {1000}};
  value.resources.supplies = {{1000}, {1000}};
  return value;
}

Fixture fixture() {
  Fixture value{};
  expect_population("initialize", l::initialize_population(initialization(), value.population));
  auto civilian = resident(401U, 407U, 101U, 1U, l::ResidentRoleV1::WayfarerChampion);
  auto enemy = resident(501U, 503U, 102U, 2U, l::ResidentRoleV1::Echo);
  value.roster = enemy_roster(enemy);
  enemy.enemy_roster.roster = value.roster.roster;
  enemy.enemy_roster.admission = value.roster.admission;
  l::PopulationLifecycleStateV1 next{};
  l::PopulationEventReceiptV1 receipt{};
  auto birth = event(101U, 1U, 1U, l::PopulationEventKindV1::BeginOrigin, civilian.stable_identity);
  birth.candidate = civilian;
  expect_population("civilian birth", l::apply_population_event(value.population, birth, next, receipt));
  value.population = next;
  birth = event(102U, 2U, 2U, l::PopulationEventKindV1::BeginOrigin, enemy.stable_identity);
  birth.candidate = enemy;
  expect_population("enemy birth", l::apply_population_event(value.population, birth, next, receipt));
  value.population = next;
  auto mature = event(103U, 3U, 4U, l::PopulationEventKindV1::Mature, civilian.stable_identity);
  expect_population("civilian mature", l::apply_population_event(value.population, mature, next, receipt));
  value.population = next;
  mature = event(104U, 4U, 5U, l::PopulationEventKindV1::Mature, enemy.stable_identity);
  expect_population("enemy mature", l::apply_population_event(value.population, mature, next, receipt));
  value.population = next;
  if (value.actors.try_create(actor_definition(401U, a::Team::Player, a::ArchetypeClass::Champion), value.wayfarer) !=
          a::ActorAdmission::None ||
      value.actors.try_create(actor_definition(501U, a::Team::Hostile, a::ArchetypeClass::Champion), value.echo) !=
          a::ActorAdmission::None) std::exit(5);
  return value;
}

p::D4PopulationAdmissionRequestV1 request(Fixture &value) {
  p::D4PopulationAdmissionRequestV1 result{};
  result.population = &value.population;
  result.roster = &value.roster.roster;
  result.roster_receipt = &value.roster.admission;
  result.actor_roster = &value.actors;
  result.binding_count = 2U;
  result.lanes[0] = {value.wayfarer, {23U, 401U}, 701U, 17U, {}};
  result.lanes[1] = {value.echo, {23U, 501U}, 703U, 19U, {}};
  result.bindings[0] = {0U, 0xFFU, 0U, 0U, {}};
  result.bindings[1] = {1U, 0U, 1U, 1U, {}};
  return result;
}

void positive_and_exclusion_controls() {
  auto value = fixture();
  auto input = request(value);
  p::D4PopulationAdmissionResultV1 output{};
  expect("admit", p::admit_d4_population(input, output));
  expect("validate", p::validate_d4_population_result(output));
  if (output.receipt.binding_count != 2U || output.bindings[0].roster_entry_index != 0xFFU ||
      output.bindings[1].roster_entry_index != 0U || output.bindings[1].roster_tier != r::EnemyTierV1::Echo ||
      output.bindings[1].resident_role != l::ResidentRoleV1::Echo ||
      output.bindings[1].event_head != value.population.last_event_identity ||
      output.bindings[1].transit_state_head != 703U || sizeof(output.bindings[0]) > 256U ||
      sizeof(output) > 1024U) std::exit(6);
  // Inventory is ActorRoster-owned mutable state.  The candidate must not
  // capture it; changing inventory preserves the same compact admission.
  const auto baseline = output;
  if (value.actors.try_add_inventory(value.echo, {71U, 911U}) != a::ActorAdmission::None) std::exit(7);
  expect("inventory excluded", p::admit_d4_population(input, output));
  if (std::memcmp(&baseline, &output, sizeof(output)) != 0) std::exit(8);
}

void hostile_and_receipt_negative_controls() {
  auto value = fixture();
  auto input = request(value);
  p::D4PopulationAdmissionResultV1 output{};
  expect("baseline", p::admit_d4_population(input, output));
  const auto sentinel = output;
  input.cancellation_requested = 1U;
  expect("cancel", p::admit_d4_population(input, output), p::D4PopulationAdmissionStatusV1::Cancelled);
  if (std::memcmp(&output, &sentinel, sizeof(output)) != 0) std::exit(9);
  input.cancellation_requested = 2U;
  expect("invalid cancellation", p::admit_d4_population(input, output),
         p::D4PopulationAdmissionStatusV1::InvalidCancellation);
  if (std::memcmp(&output, &sentinel, sizeof(output)) != 0) std::exit(10);
  input = request(value);
  auto forged = value.roster.admission;
  forged.roster_digest ^= 1U;
  input.roster_receipt = &forged;
  expect("forged receipt", p::admit_d4_population(input, output),
         p::D4PopulationAdmissionStatusV1::InvalidRosterReceipt);
  if (std::memcmp(&output, &sentinel, sizeof(output)) != 0) std::exit(11);
  input = request(value);
  input.bindings[1].roster_entry_index = 0xFFU;
  expect("omitted roster mapping", p::admit_d4_population(input, output),
         p::D4PopulationAdmissionStatusV1::InvalidRoster);
  // A separately valid roster with the same entry is still stale if it has
  // been re-generated under another explicit seed.  Population membership is
  // pinned to the exact sealed roster, not merely the visible enemy tuple.
  r::EnemyRosterRequestV1 regenerated_request{};
  regenerated_request.roster_identity = value.roster.roster.roster_identity;
  regenerated_request.explicit_seed = 919U;
  regenerated_request.receipts = value.roster.roster.receipts;
  regenerated_request.entry_count = 1U;
  regenerated_request.entries[0] = value.roster.roster.entries[0];
  r::EnemyRosterGenerationResultV1 regenerated{};
  if (r::generate_enemy_roster(regenerated_request, regenerated) != r::EnemyRosterStatusV1::Ready) std::exit(12);
  input = request(value);
  input.roster = &regenerated.roster;
  input.roster_receipt = &regenerated.admission;
  expect("redigested roster", p::admit_d4_population(input, output),
         p::D4PopulationAdmissionStatusV1::InvalidRoster);
  input = request(value);
  input.pending_event_count = 1U;
  input.pending_event_identity = value.population.last_event_identity + 1U;
  input.pending_event_sequence = value.population.last_event_sequence + 1U;
  expect("pending event", p::admit_d4_population(input, output));
  if (output.receipt.pending_event_count != 1U) std::exit(13);
}

void lane_lifecycle_and_mapping_negative_controls() {
  auto value = fixture();
  auto input = request(value);
  p::D4PopulationAdmissionResultV1 output{};
  expect("baseline lane", p::admit_d4_population(input, output));
  input.lanes[1].actor_id = value.wayfarer;
  expect("rebound lane", p::admit_d4_population(input, output), p::D4PopulationAdmissionStatusV1::InvalidLane);
  input = request(value);
  input.bindings[1].transit_lane = 0U;
  input.bindings[1].issuer_lane = 0U;
  expect("duplicate lane", p::admit_d4_population(input, output), p::D4PopulationAdmissionStatusV1::DuplicateMapping);
  input = request(value);
  l::PopulationLifecycleStateV1 next{};
  l::PopulationEventReceiptV1 receipt{};
  auto dormant = event(105U, 5U, 9U, l::PopulationEventKindV1::EnterDormancy, 501U);
  expect_population("dormant", l::apply_population_event(value.population, dormant, next, receipt));
  value.population = next;
  expect("dormant rejects", p::admit_d4_population(input, output), p::D4PopulationAdmissionStatusV1::InvalidLifecycle);
  value = fixture();
  input = request(value);
  if (value.actors.try_retire(value.echo) != a::ActorAdmission::None) std::exit(14);
  expect("retired actor", p::admit_d4_population(input, output), p::D4PopulationAdmissionStatusV1::InvalidActor);
}

void output_tamper_controls() {
  auto value = fixture();
  auto input = request(value);
  p::D4PopulationAdmissionResultV1 output{};
  expect("output baseline", p::admit_d4_population(input, output));
  auto tampered = output;
  tampered.bindings[1].doctrine ^= 1U;
  expect("binding digest", p::validate_d4_population_result(tampered),
         p::D4PopulationAdmissionStatusV1::NonCanonicalDigest);
  tampered = output;
  tampered.receipt.pending_event_count = 1U;
  expect("pending receipt", p::validate_d4_population_result(tampered),
         p::D4PopulationAdmissionStatusV1::NonCanonicalDigest);
}

} // namespace

int main() {
  positive_and_exclusion_controls();
  hostile_and_receipt_negative_controls();
  lane_lifecycle_and_mapping_negative_controls();
  output_tamper_controls();
  return 0;
}
