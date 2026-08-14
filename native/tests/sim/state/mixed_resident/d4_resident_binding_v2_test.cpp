#include "sim/state/mixed_resident/d4_resident_binding_v2.hpp"

#include <array>
#include <cstdlib>
#include <cstdint>

namespace {

using latticewake::sim::actors::ActorAdmission;
using latticewake::sim::actors::ActorDefinition;
using latticewake::sim::actors::ActorId;
using latticewake::sim::actors::ActorResources;
using latticewake::sim::actors::ActorRoster;
using latticewake::sim::actors::ArchetypeClass;
using latticewake::sim::actors::ArchetypeIdentity;
using latticewake::sim::actors::FixedResource;
using latticewake::sim::actors::ResourcePool;
using latticewake::sim::actors::StableActorIdentity;
using latticewake::sim::actors::Team;
using namespace latticewake::sim::state::mixed_resident;

template <typename Value>
concept HasHealthMember = requires(Value value) { value.health; };

template <typename Value>
concept HasResourcesMember = requires(Value value) { value.resources; };

template <typename Value>
concept HasPositionMember = requires(Value value) { value.position; };

static_assert(!HasHealthMember<D4ResidentBindingLaneV2>);
static_assert(!HasResourcesMember<D4ResidentBindingLaneV2>);
static_assert(!HasPositionMember<D4ResidentBindingLaneV2>);

[[noreturn]] void fail() { std::abort(); }

void expect(bool condition) {
  if (!condition) fail();
}

[[nodiscard]] ResourcePool pool(std::int32_t current,
                                std::int32_t maximum) {
  return {.current = FixedResource{current},
          .maximum = FixedResource{maximum}};
}

[[nodiscard]] ArchetypeClass actor_class(std::size_t lane) {
  if (lane == 0U) return ArchetypeClass::Player;
  if (lane == 1U || lane == 3U) return ArchetypeClass::Champion;
  if (lane == 2U || lane == 4U) return ArchetypeClass::Ghost;
  return ArchetypeClass::Boss;
}

[[nodiscard]] Team actor_team(std::size_t lane) {
  if (lane == 0U) return Team::Player;
  if (lane == 1U) return Team::Allied;
  return Team::Hostile;
}

struct Fixture final {
  ActorRoster roster{77U};
  std::array<ActorId, kD4ResidentBindingActiveCountV2> actors{};
  D4ResidentBindingSetV2 binding{};

  explicit Fixture(bool defeat_first = false) {
    binding.heads = {.configuration_head = 11U,
                     .content_catalog_head = 12U,
                     .faction_catalog_head = 13U,
                     .doctrine_catalog_head = 14U,
                     .embodiment_catalog_head = 15U,
                     .status_catalog_head = 16U};
    binding.universe_id = 21U;
    binding.world_id = 22U;
    binding.axis_schema_digest = 23U;
    binding.actor_content_generation = 77U;
    binding.active_lane_count =
        static_cast<std::uint8_t>(kD4ResidentBindingActiveCountV2);

    for (std::size_t lane = 0U; lane < actors.size(); ++lane) {
      const StableActorIdentity identity{
          .universe_generation = 100U,
          .spawn_serial = static_cast<std::uint64_t>(lane + 1U)};
      const ActorDefinition definition{
          .content_generation = 77U,
          .identity = identity,
          .archetype = ArchetypeIdentity{
              .classification = actor_class(lane),
              .stable_id = static_cast<std::uint32_t>(1000U + lane),
              .generation = 9U},
          .team = actor_team(lane),
          .resources = ActorResources{
              .vitality = pool(defeat_first && lane == 0U ? 0 : 900, 1000),
              .stability = pool(800, 1000),
              .lattice_energy = pool(700, 1000),
              .supplies = pool(600, 1000)}};
      expect(roster.try_create(definition, actors[lane]) ==
             ActorAdmission::None);

      auto& resident = binding.lanes[lane];
      resident.actor = actors[lane];
      resident.stable_identity = identity;
      resident.faction_binding_identity = 200U + lane;
      resident.content_binding_head = 300U + lane;
      resident.faction_binding_head = 400U + lane;
      resident.doctrine_binding_head = 500U + lane;
      resident.embodiment_binding_head = 600U + lane;
      resident.role = static_cast<ResidentRoleV1>(lane);
      resident.team = lane == 0U ? ResidentTeamV1::Wayfarer
                      : lane == 1U ? ResidentTeamV1::Allied
                      : lane <= 4U ? ResidentTeamV1::Hostile
                                   : ResidentTeamV1::Boss;
      resident.lane = static_cast<std::uint8_t>(lane);
      resident.transit_slot = static_cast<std::uint8_t>(lane);
      if (lane >= 5U) {
        resident.boss_parent_identity = 701U;
        resident.boss_phase_head = 702U;
        resident.boss_phase_generation = 3U;
        resident.boss_component_ordinal =
            static_cast<std::uint8_t>(lane - 5U);
      }
    }
    seal_d4_resident_binding_v2(binding);
  }
};

void expect_structural_failure(D4ResidentBindingSetV2 candidate,
                               D4ResidentBindingStatusV2 expected) {
  seal_d4_resident_binding_v2(candidate);
  expect(validate_d4_resident_binding_v2(candidate) == expected);
}

}  // namespace

int main() {
  Fixture fixture{};
  expect(validate_d4_resident_binding_v2(fixture.binding) ==
         D4ResidentBindingStatusV2::Ready);
  const auto receipt = validate_d4_resident_binding_against_roster_v2(
      fixture.binding, fixture.roster);
  expect(receipt.status == D4ResidentBindingStatusV2::Ready);
  expect(receipt.binding_digest == fixture.binding.canonical_digest);
  expect(receipt.roster_digest != 0U);
  expect(receipt.work_units == kD4ResidentBindingValidationWorkV2);
  expect(receipt.canonical_size != 0U && receipt.canonical_digest != 0U);

  auto duplicate_actor = fixture.binding;
  duplicate_actor.lanes[1U].actor = duplicate_actor.lanes[0U].actor;
  expect_structural_failure(duplicate_actor,
                            D4ResidentBindingStatusV2::DuplicateActor);

  auto duplicate_identity = fixture.binding;
  duplicate_identity.lanes[1U].stable_identity =
      duplicate_identity.lanes[0U].stable_identity;
  expect_structural_failure(duplicate_identity,
                            D4ResidentBindingStatusV2::DuplicateIdentity);

  auto duplicate_faction = fixture.binding;
  duplicate_faction.lanes[1U].faction_binding_identity =
      duplicate_faction.lanes[0U].faction_binding_identity;
  expect_structural_failure(duplicate_faction,
                            D4ResidentBindingStatusV2::DuplicateFactionIdentity);

  auto duplicate_transit = fixture.binding;
  duplicate_transit.lanes[1U].transit_slot =
      duplicate_transit.lanes[0U].transit_slot;
  expect_structural_failure(duplicate_transit,
                            D4ResidentBindingStatusV2::DuplicateTransitSlot);

  auto unsupported = fixture.binding;
  unsupported.version = kD4ResidentBindingVersionV2 + 1U;
  expect_structural_failure(unsupported,
                            D4ResidentBindingStatusV2::UnsupportedVersion);

  auto invalid_count = fixture.binding;
  --invalid_count.active_lane_count;
  expect_structural_failure(invalid_count,
                            D4ResidentBindingStatusV2::InvalidCount);

  auto invalid_authority = fixture.binding;
  invalid_authority.heads.status_catalog_head = 0U;
  expect_structural_failure(invalid_authority,
                            D4ResidentBindingStatusV2::InvalidAuthority);

  auto invalid_lane = fixture.binding;
  invalid_lane.lanes[2U].faction_binding_identity = 0U;
  expect_structural_failure(invalid_lane,
                            D4ResidentBindingStatusV2::InvalidLane);

  auto bad_role = fixture.binding;
  bad_role.lanes[2U].role = ResidentRoleV1::EnemyChampion;
  expect_structural_failure(bad_role,
                            D4ResidentBindingStatusV2::InvalidRoleOrTeam);

  auto bad_boss = fixture.binding;
  bad_boss.lanes[6U].boss_phase_generation = 4U;
  expect_structural_failure(bad_boss,
                            D4ResidentBindingStatusV2::InvalidBossBinding);

  auto bad_boss_parent = fixture.binding;
  ++bad_boss_parent.lanes[6U].boss_parent_identity;
  expect_structural_failure(bad_boss_parent,
                            D4ResidentBindingStatusV2::InvalidBossBinding);

  auto self_parent_boss = fixture.binding;
  self_parent_boss.lanes[5U].boss_parent_identity =
      self_parent_boss.lanes[5U].stable_identity.spawn_serial;
  self_parent_boss.lanes[6U].boss_parent_identity =
      self_parent_boss.lanes[5U].stable_identity.spawn_serial;
  expect_structural_failure(self_parent_boss,
                            D4ResidentBindingStatusV2::InvalidBossBinding);

  auto dirty_tail = fixture.binding;
  dirty_tail.lanes[7U].content_binding_head = 1U;
  expect_structural_failure(dirty_tail,
                            D4ResidentBindingStatusV2::InvalidLane);

  auto reserved = fixture.binding;
  reserved.reserved[0U] = 1U;
  expect_structural_failure(reserved,
                            D4ResidentBindingStatusV2::ReservedNonZero);

  auto stale_digest = fixture.binding;
  ++stale_digest.world_id;
  expect(validate_d4_resident_binding_v2(stale_digest) ==
         D4ResidentBindingStatusV2::NonCanonicalDigest);

  auto coherent_wrong_actor = fixture.binding;
  const auto actor_zero = coherent_wrong_actor.lanes[0U].actor;
  const auto identity_zero = coherent_wrong_actor.lanes[0U].stable_identity;
  coherent_wrong_actor.lanes[0U].actor = coherent_wrong_actor.lanes[1U].actor;
  coherent_wrong_actor.lanes[0U].stable_identity =
      coherent_wrong_actor.lanes[1U].stable_identity;
  coherent_wrong_actor.lanes[1U].actor = actor_zero;
  coherent_wrong_actor.lanes[1U].stable_identity = identity_zero;
  seal_d4_resident_binding_v2(coherent_wrong_actor);
  expect(validate_d4_resident_binding_v2(coherent_wrong_actor) ==
         D4ResidentBindingStatusV2::Ready);
  expect(validate_d4_resident_binding_against_roster_v2(
             coherent_wrong_actor, fixture.roster)
             .status == D4ResidentBindingStatusV2::RosterMismatch);

  const auto low_work = validate_d4_resident_binding_against_roster_v2(
      fixture.binding, fixture.roster,
      static_cast<std::uint16_t>(kD4ResidentBindingValidationWorkV2 - 1U));
  expect(low_work.status == D4ResidentBindingStatusV2::WorkCeilingExceeded);
  expect(low_work.work_units == 0U && low_work.roster_digest == 0U);

  const auto cancelled = validate_d4_resident_binding_against_roster_v2(
      fixture.binding, fixture.roster, kD4ResidentBindingValidationWorkV2,
      true);
  expect(cancelled.status == D4ResidentBindingStatusV2::Cancelled);
  expect(cancelled.work_units == 0U && cancelled.roster_digest == 0U);

  auto wrong_content_generation = fixture.binding;
  ++wrong_content_generation.actor_content_generation;
  seal_d4_resident_binding_v2(wrong_content_generation);
  expect(validate_d4_resident_binding_against_roster_v2(
             wrong_content_generation, fixture.roster)
             .status == D4ResidentBindingStatusV2::RosterMismatch);

  Fixture defeated{true};
  const auto defeated_receipt =
      validate_d4_resident_binding_against_roster_v2(
          defeated.binding, defeated.roster);
  expect(defeated_receipt.status == D4ResidentBindingStatusV2::Ready);
  expect(defeated_receipt.binding_digest ==
         defeated.binding.canonical_digest);
  expect(defeated_receipt.roster_digest != 0U);

  Fixture retired{};
  expect(retired.roster.try_retire(retired.actors[3U]) ==
         ActorAdmission::None);
  expect(validate_d4_resident_binding_against_roster_v2(
             retired.binding, retired.roster)
             .status == D4ResidentBindingStatusV2::RosterMismatch);
  return 0;
}
