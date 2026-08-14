#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"
#include "sim/actors/lifecycle/lifecycle_v1.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace e = latticewake::sim::actors::embodiment;
namespace g = latticewake::actors::generation::embodiment;
namespace p = latticewake::actors::population;

namespace {

[[noreturn]] void fail(const char *label, p::PopulationStatusV1 actual,
                       p::PopulationStatusV1 expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, p::PopulationStatusV1 actual,
            p::PopulationStatusV1 expected = p::PopulationStatusV1::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

void expect_unchanged(const char *label, const p::PopulationLifecycleStateV1 &actual,
                      const p::PopulationLifecycleStateV1 &expected,
                      const p::PopulationEventReceiptV1 &receipt,
                      const p::PopulationEventReceiptV1 &receipt_expected) {
  if (std::memcmp(&actual, &expected, sizeof(actual)) != 0 ||
      std::memcmp(&receipt, &receipt_expected, sizeof(receipt)) != 0) {
    std::cerr << label << ": rejected event changed output\n";
    std::exit(2);
  }
}

p::PopulationLawReceiptsV1 receipts() { return {11U, 13U, 17U, 19U, {}}; }

p::PopulationInitializeRequestV1 initial_request() {
  p::PopulationInitializeRequestV1 request{};
  request.population_identity = 23U;
  request.receipts = receipts();
  request.initial_matter_units = 200U;
  request.initial_energy_units = 200U;
  request.aggregate_cell_count = 1U;
  request.aggregates[0] = {29U, 13U, 31U, 37U, 41U, 4U, 40U, 30U, {}};
  return request;
}

p::ResidentCandidateV1 resident(const std::uint64_t identity, const std::uint64_t seed,
                                const std::uint64_t event_identity, const std::uint64_t time,
                                const std::uint32_t matter = 10U, const std::uint32_t energy = 9U) {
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
  p::ResidentCandidateV1 value{};
  value.stable_identity = identity;
  value.embodiment = generated.manifest;
  value.embodiment_admission = generated.admission;
  value.culture_receipt_id = 31U;
  value.faction_receipt_id = 37U;
  value.role_receipt_id = 47U;
  value.ethical_disposition_receipt_id = 53U;
  value.role = p::ResidentRoleV1::Civilian;
  value.origin.grammar = generated.manifest.origin;
  value.origin.causal_event_identity = event_identity;
  value.origin.habitat_receipt_id = 13U;
  value.origin.commenced_proper_time = time;
  value.origin.mature_after_proper_time = time + 3U;
  value.origin.matter_cost_units = matter;
  value.origin.energy_cost_units = energy;
  return value;
}

p::ResidentCandidateV1 enemy_resident(const std::uint64_t identity,
                                      const std::uint64_t seed,
                                      const std::uint64_t event_identity,
                                      const std::uint64_t time) {
  auto value = resident(identity, seed, event_identity, time);
  value.role = p::ResidentRoleV1::Echo;
  latticewake::sim::encounter::generation::EnemyRosterRequestV1 request{};
  request.roster_identity = 811U;
  request.explicit_seed = 813U;
  request.receipts = {11U, 13U, 37U, 817U, 821U, 823U, {}};
  request.entry_count = 1U;
  auto &entry = request.entries[0];
  entry.stable_enemy_identity = identity;
  entry.embodiment = value.embodiment;
  entry.embodiment_admission = value.embodiment_admission;
  entry.tier = latticewake::sim::encounter::generation::EnemyTierV1::Echo;
  entry.doctrine = latticewake::sim::encounter::generation::EnemyDoctrineV1::Pursuit;
  entry.team_role = latticewake::sim::encounter::generation::EnemyTeamRoleV1::Vanguard;
  entry.sensory_profile = latticewake::sim::encounter::generation::SensoryProfileV1::Optical;
  entry.primary_counter = latticewake::sim::encounter::generation::PlayerCounterClassV1::CoverAndOcclusion;
  entry.secondary_counter = latticewake::sim::encounter::generation::PlayerCounterClassV1::MobilityAndPositioning;
  latticewake::sim::encounter::generation::EnemyRosterGenerationResultV1 generated{};
  if (latticewake::sim::encounter::generation::generate_enemy_roster(request, generated) !=
      latticewake::sim::encounter::generation::EnemyRosterStatusV1::Ready) std::exit(12);
  value.enemy_roster.roster = generated.roster;
  value.enemy_roster.admission = generated.admission;
  return value;
}

p::PopulationEventV1 event(const std::uint64_t identity, const std::uint64_t sequence,
                           const std::uint64_t time, const p::PopulationEventKindV1 kind,
                           const std::uint64_t target) {
  p::PopulationEventV1 value{};
  value.event_identity = identity;
  value.event_sequence = sequence;
  value.proper_time = time;
  value.kind = kind;
  value.target_resident_identity = target;
  return value;
}

void initialization_controls() {
  const auto request = initial_request();
  p::PopulationLifecycleStateV1 state{};
  expect("initializes", p::initialize_population(request, state));
  expect("initial validates", p::validate_population_state(state));
  if (state.available_matter_units != 160U || state.available_energy_units != 170U) std::exit(4);
  const auto sentinel = state;
  auto cancelled = request;
  cancelled.cancellation_requested = 1U;
  expect("init cancelled", p::initialize_population(cancelled, state), p::PopulationStatusV1::Cancelled);
  if (std::memcmp(&state, &sentinel, sizeof(state)) != 0) std::exit(5);
  cancelled.cancellation_requested = 2U;
  expect("init invalid cancellation", p::initialize_population(cancelled, state),
         p::PopulationStatusV1::InvalidCancellation);
  if (std::memcmp(&state, &sentinel, sizeof(state)) != 0) std::exit(6);
}

void origin_maturity_and_atomicity_controls() {
  p::PopulationLifecycleStateV1 state{};
  expect("init", p::initialize_population(initial_request(), state));
  p::PopulationEventReceiptV1 receipt{};
  auto birth = event(101U, 1U, 1U, p::PopulationEventKindV1::BeginOrigin, 401U);
  birth.candidate = resident(401U, 407U, 101U, 1U);
  p::PopulationLifecycleStateV1 next{};
  expect("causal birth", p::apply_population_event(state, birth, next, receipt));
  state = next;
  if (state.resident_record_count != 1U || state.residents[0].lifecycle != p::ResidentLifecycleV1::Developing)
    std::exit(7);
  const auto state_sentinel = state;
  const auto receipt_sentinel = receipt;
  auto early = event(102U, 2U, 2U, p::PopulationEventKindV1::Mature, 401U);
  // Failed calls leave caller-owned output unchanged; use explicit sentinels.
  next = state_sentinel;
  receipt = receipt_sentinel;
  expect("instant mature output atomic", p::apply_population_event(state, early, next, receipt),
         p::PopulationStatusV1::InstantMaturity);
  expect_unchanged("instant mature explicit atomic", next, state_sentinel, receipt, receipt_sentinel);
  auto mature = event(103U, 2U, 4U, p::PopulationEventKindV1::Mature, 401U);
  expect("lawful maturity", p::apply_population_event(state, mature, next, receipt));
  state = next;
  if (state.residents[0].lifecycle != p::ResidentLifecycleV1::Active) std::exit(8);
  auto duplicate = mature;
  duplicate.event_sequence = 3U;
  expect("duplicate causal identity", p::apply_population_event(state, duplicate, next, receipt),
         p::PopulationStatusV1::DuplicateEvent);
  auto backdated = event(104U, 1U, 4U, p::PopulationEventKindV1::EnterDormancy, 401U);
  expect("backdated sequence", p::apply_population_event(state, backdated, next, receipt),
         p::PopulationStatusV1::BackdatedEvent);
  auto orphan = event(104U, 3U, 5U, p::PopulationEventKindV1::BeginOrigin, 402U);
  orphan.candidate = resident(402U, 409U, 104U, 5U);
  orphan.candidate.origin.parent_or_predecessor_identity = 999U;
  expect("orphan parent", p::apply_population_event(state, orphan, next, receipt),
         p::PopulationStatusV1::OrphanedEvent);
}

void lifecycle_and_reconciliation_controls() {
  p::PopulationLifecycleStateV1 state{};
  expect("init recon", p::initialize_population(initial_request(), state));
  p::PopulationEventReceiptV1 receipt{};
  p::PopulationLifecycleStateV1 next{};
  auto birth = event(201U, 1U, 1U, p::PopulationEventKindV1::BeginOrigin, 501U);
  birth.candidate = resident(501U, 503U, 201U, 1U);
  expect("birth recon", p::apply_population_event(state, birth, next, receipt)); state = next;
  auto mature = event(202U, 2U, 4U, p::PopulationEventKindV1::Mature, 501U);
  expect("mature recon", p::apply_population_event(state, mature, next, receipt)); state = next;
  auto injury = event(203U, 3U, 5U, p::PopulationEventKindV1::Injury, 501U);
  injury.vitality_delta_units = 30U;
  expect("injury", p::apply_population_event(state, injury, next, receipt)); state = next;
  auto repair = event(204U, 4U, 6U, p::PopulationEventKindV1::Repair, 501U);
  repair.vitality_delta_units = 15U; repair.repair_matter_units = 2U; repair.repair_energy_units = 1U;
  expect("repair", p::apply_population_event(state, repair, next, receipt)); state = next;
  auto migrate = event(205U, 5U, 7U, p::PopulationEventKindV1::Migrate, 501U);
  migrate.destination_habitat_receipt_id = 59U;
  expect("migrate", p::apply_population_event(state, migrate, next, receipt)); state = next;
  auto wake = event(206U, 6U, 8U, p::PopulationEventKindV1::Wake, 501U);
  expect("migrate completes", p::apply_population_event(state, wake, next, receipt)); state = next;
  // Coarsening only admits to a matching habitat/culture/faction aggregate.
  auto wrong_coarsen = event(207U, 7U, 9U, p::PopulationEventKindV1::CoarsenResident, 501U);
  wrong_coarsen.aggregate_cell_index = 0U;
  expect("mismatched coarsen", p::apply_population_event(state, wrong_coarsen, next, receipt),
         p::PopulationStatusV1::RefinementDrift);
  auto migrate_back = event(207U, 7U, 9U, p::PopulationEventKindV1::Migrate, 501U);
  migrate_back.destination_habitat_receipt_id = 13U;
  expect("return migration", p::apply_population_event(state, migrate_back, next, receipt)); state = next;
  auto settle = event(208U, 8U, 10U, p::PopulationEventKindV1::Wake, 501U);
  expect("return settles", p::apply_population_event(state, settle, next, receipt)); state = next;
  const auto matter_before = state.total_matter_units;
  const auto energy_before = state.total_energy_units;
  auto coarsen = event(209U, 9U, 11U, p::PopulationEventKindV1::CoarsenResident, 501U);
  coarsen.aggregate_cell_index = 0U;
  expect("coarsen conserves", p::apply_population_event(state, coarsen, next, receipt)); state = next;
  if (state.residents[0].lifecycle != p::ResidentLifecycleV1::Coarsened ||
      state.total_matter_units != matter_before || state.total_energy_units != energy_before) std::exit(9);
  auto resurrect = event(210U, 10U, 12U, p::PopulationEventKindV1::BeginOrigin, 501U);
  resurrect.candidate = resident(501U, 503U, 210U, 12U);
  expect("coarsened identity cannot return", p::apply_population_event(state, resurrect, next, receipt),
         p::PopulationStatusV1::RetiredResurrection);
  auto refine = event(210U, 10U, 12U, p::PopulationEventKindV1::RefineAggregate, 502U);
  refine.aggregate_cell_index = 0U;
  refine.candidate = resident(502U, 509U, 210U, 12U, 10U, 9U);
  refine.candidate.origin.parent_or_predecessor_identity = state.aggregates[0].causal_provenance_event_identity;
  expect("refine new identity", p::apply_population_event(state, refine, next, receipt)); state = next;
  if (state.resident_record_count != 2U || state.total_matter_units != matter_before ||
      state.total_energy_units != energy_before) std::exit(10);
  auto huge = event(211U, 11U, 13U, p::PopulationEventKindV1::BeginOrigin, 503U);
  huge.candidate = resident(503U, 521U, 211U, 13U, 500U, 500U);
  expect("resource negative", p::apply_population_event(state, huge, next, receipt),
         p::PopulationStatusV1::ResourceNegative);
}

void replacement_and_receipt_controls() {
  p::PopulationLifecycleStateV1 state{};
  expect("init replacement", p::initialize_population(initial_request(), state));
  p::PopulationEventReceiptV1 receipt{};
  p::PopulationLifecycleStateV1 next{};
  auto birth = event(301U, 1U, 1U, p::PopulationEventKindV1::BeginOrigin, 601U);
  birth.candidate = resident(601U, 607U, 301U, 1U);
  expect("birth replace", p::apply_population_event(state, birth, next, receipt)); state = next;
  auto retire = event(302U, 2U, 2U, p::PopulationEventKindV1::Retire, 601U);
  expect("retire", p::apply_population_event(state, retire, next, receipt)); state = next;
  auto replacement = event(303U, 3U, 3U, p::PopulationEventKindV1::BeginReplacementOrigin, 602U);
  replacement.candidate = resident(602U, 613U, 303U, 3U);
  replacement.candidate.origin.parent_or_predecessor_identity = 601U;
  expect("replacement after retirement", p::apply_population_event(state, replacement, next, receipt));
  auto bad_enemy = enemy_resident(701U, 709U, 304U, 4U);
  // Substituting a sealed roster whose sole member is another identity rejects.
  bad_enemy.enemy_roster = enemy_resident(702U, 719U, 304U, 4U).enemy_roster;
  if (p::validate_population_state(state) != p::PopulationStatusV1::Ready) std::exit(11);
  p::PopulationEventV1 enemy_event = event(304U, 3U, 4U, p::PopulationEventKindV1::BeginOrigin, 701U);
  enemy_event.candidate = bad_enemy;
  expect("enemy receipt required", p::apply_population_event(state, enemy_event, next, receipt),
         p::PopulationStatusV1::InvalidEnemyRosterReceipt);
}

void hardened_negative_controls() {
  p::PopulationLifecycleStateV1 state{};
  expect("hardened init", p::initialize_population(initial_request(), state));
  p::PopulationLifecycleStateV1 next = state;
  p::PopulationEventReceiptV1 receipt{};
  const auto receipt_sentinel = receipt;
  auto birth = event(401U, 1U, 1U, p::PopulationEventKindV1::BeginOrigin, 801U);
  birth.candidate = resident(801U, 809U, 401U, 1U);
  birth.cancellation_requested = 1U;
  expect("event cancellation", p::apply_population_event(state, birth, next, receipt), p::PopulationStatusV1::Cancelled);
  expect_unchanged("event cancellation atomic", next, state, receipt, receipt_sentinel);
  birth.cancellation_requested = 2U;
  expect("invalid event cancellation", p::apply_population_event(state, birth, next, receipt),
         p::PopulationStatusV1::InvalidCancellation);
  expect_unchanged("invalid event cancellation atomic", next, state, receipt, receipt_sentinel);
  birth.cancellation_requested = 0U;
  birth.candidate.origin.habitat_receipt_id = 59U;
  expect("origin habitat law binding", p::apply_population_event(state, birth, next, receipt),
         p::PopulationStatusV1::InvalidReceipt);
  birth.candidate.origin.habitat_receipt_id = 13U;
  expect("hardened birth", p::apply_population_event(state, birth, next, receipt)); state = next;
  auto mature = event(402U, 2U, 4U, p::PopulationEventKindV1::Mature, 801U);
  expect("hardened mature", p::apply_population_event(state, mature, next, receipt)); state = next;
  auto injury = event(403U, 3U, 5U, p::PopulationEventKindV1::Injury, 801U);
  injury.vitality_delta_units = 40U;
  expect("hardened injury", p::apply_population_event(state, injury, next, receipt)); state = next;
  auto free_repair = event(404U, 4U, 6U, p::PopulationEventKindV1::Repair, 801U);
  free_repair.vitality_delta_units = 10U;
  expect("nonzero repair costs", p::apply_population_event(state, free_repair, next, receipt),
         p::PopulationStatusV1::InvalidTransition);
  auto excessive_repair = free_repair;
  excessive_repair.repair_matter_units = 1U;
  excessive_repair.repair_energy_units = 1U;
  excessive_repair.vitality_delta_units = 100U;
  expect("repair cannot exceed maximum vitality", p::apply_population_event(state, excessive_repair, next, receipt),
         p::PopulationStatusV1::ResourceNegative);
  auto invalid_tail = state;
  invalid_tail.residents[1].reserved0[0] = 1U;
  p::seal_population_state(invalid_tail);
  expect("inactive resident canonical", p::validate_population_state(invalid_tail), p::PopulationStatusV1::InvalidCount);
  // Aggregate refinement needs the recorded aggregate causal predecessor,
  // rather than permitting a fresh identity to appear without a cause.
  auto aggregate_refine = event(404U, 4U, 6U, p::PopulationEventKindV1::RefineAggregate, 802U);
  aggregate_refine.aggregate_cell_index = 0U;
  aggregate_refine.candidate = resident(802U, 827U, 404U, 6U);
  expect("aggregate missing provenance", p::apply_population_event(state, aggregate_refine, next, receipt),
         p::PopulationStatusV1::OrphanedEvent);
  aggregate_refine.candidate.origin.parent_or_predecessor_identity = state.aggregates[0].causal_provenance_event_identity;
  expect("aggregate provenance admits", p::apply_population_event(state, aggregate_refine, next, receipt));
}

} // namespace

int main() {
  initialization_controls();
  origin_maturity_and_atomicity_controls();
  lifecycle_and_reconciliation_controls();
  replacement_and_receipt_controls();
  hardened_negative_controls();
  return 0;
}
