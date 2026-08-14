#include <array>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "sim/actors/actor.hpp"
#include "sim/actors/canonical_encoding.hpp"

namespace {

using latticewake::sim::actors::ActorAdmission;
using latticewake::sim::actors::ActorDefinition;
using latticewake::sim::actors::ActorId;
using latticewake::sim::actors::ActorRoster;
using latticewake::sim::actors::ActorView;
using latticewake::sim::actors::ArchetypeClass;
using latticewake::sim::actors::FixedResource;
using latticewake::sim::actors::InventoryEntry;
using latticewake::sim::actors::Team;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

ActorDefinition definition(std::uint64_t generation = 7, std::uint32_t stable_id = 42) {
  return ActorDefinition{.content_generation = generation,
                         .identity = {.universe_generation = 1, .spawn_serial = stable_id},
                         .archetype = {.classification = ArchetypeClass::Player,
                                       .stable_id = stable_id,
                                       .generation = 3},
                         .team = Team::Player,
                         .resources = {.vitality = {.current = {10000}, .maximum = {10000}},
                                       .stability = {.current = {9000}, .maximum = {10000}},
                                       .lattice_energy = {.current = {5000}, .maximum = {5000}},
                                       .supplies = {.current = {2}, .maximum = {4}}}};
}

void test_identity_content_and_view_boundary() {
  ActorRoster roster(7);
  ActorId first{99, 99};
  expect(roster.try_create(definition(), first) == ActorAdmission::None, "valid data-driven definition admits");
  expect(first.slot == 0 && first.generation == 1 && roster.contains(first), "actor ID is stable and generational");
  ActorView view;
  expect(roster.try_view(first, view) && view.content_generation == 7 &&
             view.identity.universe_generation == 1 && view.identity.spawn_serial == 42 &&
             view.archetype.stable_id == 42 && view.archetype.generation == 3 && view.team == Team::Player,
         "view pins content and archetype generation with team");

  // Consumers receive a copy.  A renderer/AI/UI cannot mutate canonical actor
  // resources by changing the returned view.
  view.resources.vitality.current.milli_units = 1;
  ActorView reread;
  expect(roster.try_view(first, reread) && reread.resources.vitality.current.milli_units == 10000,
         "presentation-owned copy cannot mutate actor authority");
  expect(!roster.contains(ActorId{.slot = first.slot, .generation = first.generation + 1}),
         "wrong generation rejects without aliasing a live actor");

  ActorId rejected{123, 456};
  auto wrong_generation = definition(8);
  expect(roster.try_create(wrong_generation, rejected) == ActorAdmission::IncompatibleContentGeneration &&
             rejected.slot == 123 && roster.size() == 1,
         "incompatible content does not allocate or overwrite output identity");
  auto invalid = definition();
  invalid.resources.vitality.current.milli_units = -1;
  expect(roster.try_create(invalid, rejected) == ActorAdmission::InvalidDefinition && roster.size() == 1,
         "negative fixed resource definition rejects atomically");

  auto duplicate = definition();
  duplicate.archetype.stable_id = 999;
  expect(roster.try_create(duplicate, rejected) == ActorAdmission::DuplicateStableIdentity && roster.size() == 1,
         "duplicate intended identity rejects even with a different archetype");
  expect(roster.try_retire(first) == ActorAdmission::None && !roster.contains(first) && roster.size() == 0,
         "retirement removes current handle from canonical roster");
  ActorId replacement;
  expect(roster.try_create(definition(7, 43), replacement) == ActorAdmission::None &&
             replacement.slot == first.slot && replacement.generation == first.generation + 1 &&
             !roster.contains(first),
         "reused slot advances generation and stale actor IDs reject");
  expect(roster.try_create(definition(), rejected) == ActorAdmission::DuplicateStableIdentity,
         "retired identities remain non-reusable in the bounded history");
}

void test_bounded_inventory_and_actor_capacity() {
  ActorRoster roster(7);
  ActorId actor;
  static_cast<void>(roster.try_create(definition(), actor));
  for (std::uint32_t item = 1; item <= latticewake::sim::actors::kMaximumInventoryEntries; ++item) {
    expect(roster.try_add_inventory(actor, InventoryEntry{.item_id = item, .content_generation = 7}) ==
               ActorAdmission::None,
           "bounded inventory admits entries until capacity");
  }
  expect(roster.try_add_inventory(actor, InventoryEntry{.item_id = 1, .content_generation = 7}) ==
             ActorAdmission::DuplicateInventoryItem,
         "duplicate inventory identity rejects");
  expect(roster.try_add_inventory(actor, InventoryEntry{.item_id = 99, .content_generation = 7}) ==
             ActorAdmission::InventoryCapacityExhausted,
         "inventory capacity rejects without growth");
  expect(roster.try_add_inventory(actor, InventoryEntry{.item_id = 0, .content_generation = 7}) ==
             ActorAdmission::InvalidInventoryItem,
         "invalid item rejects");

  std::array<ActorId, latticewake::sim::actors::kMaximumActors - 1> remaining{};
  for (std::size_t index = 0; index < remaining.size(); ++index) {
    static_cast<void>(roster.try_create(definition(7, static_cast<std::uint32_t>(100 + index)), remaining[index]));
  }
  ActorId overflow{8, 9};
  expect(roster.size() == latticewake::sim::actors::kMaximumActors &&
             roster.try_create(definition(7, 1000), overflow) == ActorAdmission::CapacityExhausted && overflow.slot == 8,
         "actor capacity is fixed and failed admission leaves output unchanged");
}

void test_source_local_canonical_encoding() {
  ActorRoster roster(7);
  ActorId actor;
  static_cast<void>(roster.try_create(definition(), actor));
  ActorView view;
  static_cast<void>(roster.try_view(actor, view));
  latticewake::sim::actors::ActorCanonicalBytes first;
  latticewake::sim::actors::ActorCanonicalBytes second;
  expect(latticewake::sim::actors::try_encode_actor_view(view, first) &&
             latticewake::sim::actors::try_encode_actor_view(view, second) &&
             first.size == second.size && first.bytes == second.bytes,
         "actor field encoding is deterministic and independent of native layout");
  view.identity.spawn_serial += 1;
  latticewake::sim::actors::ActorCanonicalBytes changed;
  expect(latticewake::sim::actors::try_encode_actor_view(view, changed) && changed.bytes != first.bytes,
         "stable intended identity participates in canonical actor encoding");
  view.status_count = latticewake::sim::actors::kMaximumStatuses + 1;
  latticewake::sim::actors::ActorCanonicalBytes preserved = first;
  expect(!latticewake::sim::actors::try_encode_actor_view(view, preserved) &&
             preserved.size == first.size && preserved.bytes == first.bytes,
         "invalid source-local serialization input rejects without output mutation");
}

}  // namespace

int main() {
  test_identity_content_and_view_boundary();
  test_bounded_inventory_and_actor_capacity();
  test_source_local_canonical_encoding();
  if (failures == 0) std::cout << "actor contract focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
