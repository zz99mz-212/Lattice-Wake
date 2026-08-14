#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

#include "sim/actors/actor.hpp"
#include "sim/combat/combat.hpp"
#include "sim/combat/canonical_encoding.hpp"

namespace {

using latticewake::sim::actors::ActorAdmission;
using latticewake::sim::actors::ActorDefinition;
using latticewake::sim::actors::ActorId;
using latticewake::sim::actors::ActorRoster;
using latticewake::sim::actors::ActorView;
using latticewake::sim::actors::ArchetypeClass;
using latticewake::sim::actors::Team;
using latticewake::sim::combat::BleedingAdmission;
using latticewake::sim::combat::CombatLedger;
using latticewake::sim::combat::CombatReceipt;
using latticewake::sim::combat::CombatRejection;
using latticewake::sim::combat::CombatResolver;
using latticewake::sim::combat::CombatTimeBasis;
using latticewake::sim::combat::CombatTrailEvent;
using latticewake::sim::combat::DamageRequest;
using latticewake::sim::combat::DamageType;
using latticewake::sim::combat::HealingRequest;
using latticewake::sim::combat::TimeAdvanceRequest;
using latticewake::sim::combat::TrailEventKind;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

ActorDefinition definition(Team team, std::uint32_t id) {
  return ActorDefinition{.content_generation = 7,
                         .identity = {.universe_generation = 1, .spawn_serial = id},
                         .archetype = {.classification = ArchetypeClass::Player, .stable_id = id, .generation = 1},
                         .team = team,
                         .resources = {.vitality = {.current = {10000}, .maximum = {10000}},
                                       .stability = {.current = {10000}, .maximum = {10000}},
                                       .lattice_energy = {.current = {0}, .maximum = {0}},
                                       .supplies = {.current = {0}, .maximum = {0}}}};
}

struct Fixture {
  ActorRoster roster{7};
  ActorId source{};
  ActorId target{};
  CombatLedger ledger{};
  CombatResolver resolver{};

  Fixture() {
    static_cast<void>(roster.try_create(definition(Team::Player, 1), source));
    static_cast<void>(roster.try_create(definition(Team::Hostile, 2), target));
  }
};

DamageRequest damage(ActorId source, ActorId target, std::uint64_t causation = 10) {
  return DamageRequest{.causation_id = causation,
                       .source = source,
                       .target = target,
                       .type = DamageType::Spectral,
                       .time_basis = CombatTimeBasis::ProperTime,
                       .vitality_damage = {3000},
                       .stability_damage = {1000},
                       .mitigation_permille = 250,
                       .bleeding = {.intensity = {300},
                                    .duration_ticks = 10,
                                    .time_basis = CombatTimeBasis::ProperTime}};
}

bool target_is_unchanged(const Fixture& fixture, std::size_t events, std::uint64_t next_event,
                         std::int32_t vitality, std::int32_t stability, std::size_t status_count) {
  ActorView target;
  return fixture.roster.try_view(fixture.target, target) && fixture.ledger.event_count() == events &&
         fixture.ledger.next_event_id() == next_event && target.resources.vitality.current.milli_units == vitality &&
         target.resources.stability.current.milli_units == stability && target.status_count == status_count;
}

void test_damage_bleeding_healing_and_defeat() {
  Fixture fixture;
  const CombatReceipt receipt = fixture.resolver.apply_damage(fixture.roster, fixture.ledger,
                                                               damage(fixture.source, fixture.target));
  expect(receipt.committed && receipt.primary_event_id == 1 && receipt.secondary_event_id == 2 &&
             fixture.ledger.event_count() == 2,
         "damage and bleeding admit ordered trail evidence");
  ActorView target;
  static_cast<void>(fixture.roster.try_view(fixture.target, target));
  expect(target.resources.vitality.current.milli_units == 7750 &&
             target.resources.stability.current.milli_units == 9250 && target.status_count == 1,
         "mitigation uses deterministic fixed-point resource loss");
  CombatTrailEvent damage_event;
  CombatTrailEvent bleed_event;
  expect(fixture.ledger.try_event(0, damage_event) && fixture.ledger.try_event(1, bleed_event) &&
             damage_event.source == fixture.source && damage_event.target == fixture.target &&
             damage_event.damage_type == DamageType::Spectral && damage_event.vitality_effect.milli_units == 2250 &&
             bleed_event.kind == TrailEventKind::BleedingStarted &&
             bleed_event.time_basis == CombatTimeBasis::ProperTime &&
             bleed_event.predecessor_event_id == receipt.primary_event_id && bleed_event.remaining_ticks == 10,
         "damage evidence records source target type mitigation and predecessor without cosmetic gore data");

  const CombatReceipt healing = fixture.resolver.apply_healing(
      fixture.roster, fixture.ledger,
      HealingRequest{.causation_id = 11,
                     .predecessor_event_id = receipt.secondary_event_id,
                     .source = fixture.source,
                     .target = fixture.target,
                     .time_basis = CombatTimeBasis::ProperTime,
                     .vitality_healing = {1000}});
  static_cast<void>(fixture.roster.try_view(fixture.target, target));
  expect(healing.committed && target.resources.vitality.current.milli_units == 8750 &&
             target.status_count == 1 && fixture.ledger.event_count() == 3 &&
             fixture.ledger.try_event(0, damage_event) && damage_event.event_id == receipt.primary_event_id,
         "healing restores vitality but cannot erase admitted damage/bleeding evidence");

  const CombatReceipt elapsed = fixture.resolver.advance_time(
      fixture.roster, fixture.ledger,
      TimeAdvanceRequest{.causation_id = 12,
                        .predecessor_event_id = healing.primary_event_id,
                        .target = fixture.target,
                        .time_basis = CombatTimeBasis::ProperTime,
                        .elapsed_ticks = 4});
  CombatTrailEvent elapsed_event;
  static_cast<void>(fixture.roster.try_view(fixture.target, target));
  expect(elapsed.committed && fixture.ledger.try_event(3, elapsed_event) &&
             elapsed_event.kind == TrailEventKind::BleedingAdvanced &&
             elapsed_event.time_basis == CombatTimeBasis::ProperTime && elapsed_event.remaining_ticks == 6 &&
             target.statuses[0].remaining_ticks == 6,
         "bleeding advances only through admitted proper time and emits tracking evidence");

  DamageRequest lethal = damage(fixture.source, fixture.target, 13);
  lethal.bleeding = {};
  lethal.mitigation_permille = 0;
  lethal.vitality_damage = {10000};
  const CombatReceipt defeated = fixture.resolver.apply_damage(fixture.roster, fixture.ledger, lethal);
  static_cast<void>(fixture.roster.try_view(fixture.target, target));
  expect(defeated.committed && target.defeated && target.resources.vitality.current.milli_units == 0,
         "lethal canonical damage marks an actor defeated");
}

void test_rejections_are_atomic_and_bounded() {
  Fixture fixture;
  const auto baseline_events = fixture.ledger.event_count();
  const auto baseline_next = fixture.ledger.next_event_id();
  auto invalid = damage(fixture.source, fixture.target);
  invalid.vitality_damage = {-1};
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, invalid).rejection == CombatRejection::InvalidAmount &&
             target_is_unchanged(fixture, baseline_events, baseline_next, 10000, 10000, 0),
         "negative damage exploit rejects without mutation");
  invalid = damage(fixture.source, fixture.target);
  invalid.mitigation_permille = 1001;
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, invalid).rejection == CombatRejection::InvalidMitigation &&
             target_is_unchanged(fixture, baseline_events, baseline_next, 10000, 10000, 0),
         "invalid mitigation rejects atomically");
  invalid = damage(fixture.source, fixture.target);
  invalid.time_basis = static_cast<CombatTimeBasis>(99);
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, invalid).rejection == CombatRejection::InvalidTimeBasis &&
             target_is_unchanged(fixture, baseline_events, baseline_next, 10000, 10000, 0),
         "invalid time basis rejects atomically");
  invalid = damage(fixture.source, fixture.target);
  invalid.predecessor_event_id = 44;
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, invalid).rejection == CombatRejection::InvalidPredecessor &&
             target_is_unchanged(fixture, baseline_events, baseline_next, 10000, 10000, 0),
         "missing predecessor rejects atomically");
  invalid = damage(fixture.source, ActorId{.slot = fixture.target.slot, .generation = fixture.target.generation + 1});
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, invalid).rejection == CombatRejection::InvalidActor &&
             target_is_unchanged(fixture, baseline_events, baseline_next, 10000, 10000, 0),
         "invalid stable ID generation rejects atomically");

  std::uint64_t next_event = 77;
  expect(!latticewake::sim::combat::detail::try_reserve_event_ids(
              std::numeric_limits<std::uint64_t>::max(), 2, next_event) && next_event == 77,
         "event ID overflow rejects without wrapping or mutating output");

  const auto first = fixture.resolver.apply_damage(fixture.roster, fixture.ledger,
                                                    damage(fixture.source, fixture.target));
  expect(first.committed, "control damage commits before duplicate tests");
  const auto after_first_events = fixture.ledger.event_count();
  const auto after_first_next = fixture.ledger.next_event_id();
  const auto duplicate_event = fixture.resolver.apply_damage(fixture.roster, fixture.ledger,
                                                              damage(fixture.source, fixture.target));
  expect(duplicate_event.rejection == CombatRejection::DuplicateCausationId &&
             target_is_unchanged(fixture, after_first_events, after_first_next, 7750, 9250, 1),
         "duplicate causal event rejects without modifying evidence or actor");
  auto duplicate_status = damage(fixture.source, fixture.target, 20);
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, duplicate_status).rejection ==
             CombatRejection::DuplicateStatus &&
             target_is_unchanged(fixture, after_first_events, after_first_next, 7750, 9250, 1),
         "duplicate bleeding status rejects atomically");

  for (std::uint64_t id = 30; fixture.ledger.event_count() < latticewake::sim::combat::kMaximumTrailEvents; ++id) {
    DamageRequest fill = damage(fixture.source, fixture.target, id);
    fill.bleeding = {};
    fill.vitality_damage = {1};
    fill.stability_damage = {0};
    fill.mitigation_permille = 0;
    const auto result = fixture.resolver.apply_damage(fixture.roster, fixture.ledger, fill);
    expect(result.committed, "valid event consumes fixed trail capacity deterministically");
  }
  const auto full_events = fixture.ledger.event_count();
  const auto full_next = fixture.ledger.next_event_id();
  DamageRequest overflow = damage(fixture.source, fixture.target, 99);
  overflow.bleeding = {};
  overflow.vitality_damage = {1};
  overflow.stability_damage = {0};
  expect(fixture.resolver.apply_damage(fixture.roster, fixture.ledger, overflow).rejection ==
             CombatRejection::TrailCapacityExhausted &&
             target_is_unchanged(fixture, full_events, full_next, 7750 - 30, 9250, 1),
         "trail capacity exhaustion fails closed without hidden allocation");
}

void test_universe_time_status_is_explicit_and_independent() {
  Fixture fixture;
  auto universe_bleed = damage(fixture.source, fixture.target, 70);
  universe_bleed.bleeding.time_basis = CombatTimeBasis::UniverseTime;
  universe_bleed.bleeding.duration_ticks = 3;
  const auto admitted = fixture.resolver.apply_damage(fixture.roster, fixture.ledger, universe_bleed);
  CombatTrailEvent started;
  expect(admitted.committed && fixture.ledger.try_event(1, started) &&
             started.time_basis == CombatTimeBasis::UniverseTime && started.remaining_ticks == 3,
         "universe-time bleeding persists its explicit clock basis in trail evidence");
  const auto wrong_clock = fixture.resolver.advance_time(
      fixture.roster, fixture.ledger,
      TimeAdvanceRequest{.causation_id = 71,
                         .predecessor_event_id = admitted.secondary_event_id,
                         .target = fixture.target,
                         .time_basis = CombatTimeBasis::ProperTime,
                         .elapsed_ticks = 1});
  expect(!wrong_clock.committed && wrong_clock.rejection == CombatRejection::NoBleedingStatus,
         "proper time cannot advance a universe-time bleeding status");
  const auto elapsed = fixture.resolver.advance_time(
      fixture.roster, fixture.ledger,
      TimeAdvanceRequest{.causation_id = 72,
                         .predecessor_event_id = admitted.secondary_event_id,
                         .target = fixture.target,
                         .time_basis = CombatTimeBasis::UniverseTime,
                         .elapsed_ticks = 1});
  CombatTrailEvent advanced;
  expect(elapsed.committed && fixture.ledger.try_event(2, advanced) &&
             advanced.time_basis == CombatTimeBasis::UniverseTime && advanced.remaining_ticks == 2,
         "universe time advances only matching status and records its basis");
}

void test_source_local_combat_canonical_encoding() {
  Fixture fixture;
  const auto admitted = fixture.resolver.apply_damage(fixture.roster, fixture.ledger,
                                                       damage(fixture.source, fixture.target));
  expect(admitted.committed, "control trail event admits for local encoding");
  latticewake::sim::combat::CombatCanonicalBytes first;
  latticewake::sim::combat::CombatCanonicalBytes second;
  expect(latticewake::sim::combat::try_encode_combat_ledger(fixture.ledger, first) &&
             latticewake::sim::combat::try_encode_combat_ledger(fixture.ledger, second) &&
             first.size == second.size && first.bytes == second.bytes,
         "combat trail field encoding is deterministic and explicit about event ordering");
}

}  // namespace

int main() {
  test_damage_bleeding_healing_and_defeat();
  test_rejections_are_atomic_and_bounded();
  test_universe_time_status_is_explicit_and_independent();
  test_source_local_combat_canonical_encoding();
  if (failures == 0) std::cout << "combat contract focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
