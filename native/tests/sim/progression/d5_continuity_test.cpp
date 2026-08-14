#include <cstdlib>
#include <iostream>
#include <string_view>

#include "sim/progression/d5_continuity.hpp"
#include "sim/tick/simulation.hpp"

namespace {
namespace checkpoint = latticewake::sim::checkpoint;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;

int failures = 0;
void expect(bool condition, std::string_view message) {
  if (!condition) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

sim::Command objective_command(std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind action,
                               const checkpoint::CanonicalBaseState &state) {
  sim::Command command{.session_id = 4401U, .target_tick = tick, .issuer_id = actor,
      .issuer_sequence = sequence, .kind = action, .actor_id = actor,
      .ruleset_generation = 1U, .content_compatibility_generation = 1U,
      .tick_pipeline_version = sim::kTickPipelineVersion};
  sim::encode_action_payload(command, {.objective_id = state.d4.encounter.objective_id,
                                       .objective_head = state.d4.encounter.objective_head});
  return command;
}

sim::Command transition_command(sim::Simulation &simulation,
                                std::uint64_t tick,
                                std::uint64_t sequence) {
  sim::Command command{.session_id = 4401U,
                       .target_tick = tick,
                       .issuer_id = 0U,
                       .issuer_sequence = sequence,
                       .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), command),
         "Return Vow transition preview encodes a legal seam command");
  return command;
}

struct CompletedD4 final {
  checkpoint::CanonicalBaseState anchor{};
  progression::D4CompletionAttestation completion{};
};

CompletedD4 completed_d4() {
  sim::Simulation simulation({.session_id = 4401U, .master_seed = 4402U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U});
  CompletedD4 result{};
  expect(simulation.export_base_state(result.anchor), "initial D4 anchor exports");
  sim::Command command{.session_id = 4401U,
                       .target_tick = 1U,
                       .issuer_id = 0U,
                       .issuer_sequence = 1U,
                       .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "D4 completion fixture reaches the seam legally");
  command = transition_command(simulation, 2U, 2U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 completion fixture settles the forward Return Vow path");
  command = transition_command(simulation, 4U, 3U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "D4 completion fixture settles the inverse Return Vow path");
  command = {.session_id = 4401U,
             .target_tick = 6U,
             .issuer_id = 0U,
             .issuer_sequence = 4U,
             .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U,
             .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor) &&
             result.anchor.d4.return_vow.forward_settled &&
             result.anchor.d4.return_vow.return_settled,
         "D4 completion fixture returns to the D5 ingress with settled Return Vow evidence");
  command = objective_command(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike, result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor), "telegraph commits");
  command = objective_command(8U, 0U, 5U, sim::ActionKind::GuardObjective, result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor), "guard commits");
  command = objective_command(9U, 1U, 2U, sim::ActionKind::CommitBossStrike, result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor) && result.anchor.d4.completion.event_count == 1U,
         "strike commits completion");
  expect(simulation.issue_d4_completion_attestation({}, result.completion) ==
             progression::TrustedD4CompletionIssueStatus::Issued,
         "only Simulation emits the completion receipt");
  return result;
}

void test_exact_derivation_and_order() {
  const auto completed = completed_d4();
  progression::D5ContinuityState one{};
  progression::D5ContinuityState two{};
  expect(progression::derive_d5_continuity(completed.anchor, completed.completion, one) ==
             progression::D5ContinuityStatus::Derived &&
             progression::derive_d5_continuity(completed.anchor, completed.completion, two) ==
                 progression::D5ContinuityStatus::Derived &&
             one.continuity_digest == two.continuity_digest && one.roster.slots == completed.anchor.d4.roster.slots &&
             one.roster.identity_history == completed.anchor.d4.roster.identity_history &&
             one.combat.events == completed.anchor.d4.combat.events && one.causal == completed.anchor.d4.causal,
         "derivation exactly retains source roster, scars, and causal lineage");
  expect(one.faction_count == 4U && !one.climate_predecessor.active &&
             !one.boss_aftermath.aftermath_choice_recorded &&
             one.boss_aftermath.completion_facts_digest == completed.anchor.d4.completion.facts_digest,
         "factions remain source-keyed and aftermath/climate add no inferred D5 choice");
  expect(progression::validate_d5_continuity_state(completed.anchor, completed.completion, one) ==
             progression::D5ContinuityStatus::Derived,
         "derived continuity revalidates against its exact D4 anchor");
  auto reordered = one;
  std::swap(reordered.factions[0], reordered.factions[1]);
  reordered.continuity_digest = progression::compute_d5_continuity_digest(reordered);
  expect(reordered.continuity_digest != one.continuity_digest &&
             progression::validate_d5_continuity_state(completed.anchor, completed.completion, reordered) ==
                 progression::D5ContinuityStatus::InvalidEncounter,
         "little-endian canonical order rejects reordered faction references");
}

void test_tamper_and_atomicity() {
  const auto completed = completed_d4();
  progression::D5ContinuityState continuity{};
  expect(progression::derive_d5_continuity(completed.anchor, completed.completion, continuity) ==
             progression::D5ContinuityStatus::Derived, "fixture continuity derives");
  const auto good = continuity;
  auto changed = good;
  changed.roster.slots[0].actor.resources.vitality.current.milli_units += 1;
  changed.continuity_digest = progression::compute_d5_continuity_digest(changed);
  expect(progression::validate_d5_continuity_state(completed.anchor, completed.completion, changed) ==
             progression::D5ContinuityStatus::InvalidState,
         "healing cannot be smuggled across the continuity boundary");
  changed = good;
  changed.actor_conditions[1] = progression::D5ContinuityActorCondition::Defeated;
  changed.continuity_digest = progression::compute_d5_continuity_digest(changed);
  expect(progression::validate_d5_continuity_state(completed.anchor, completed.completion, changed) ==
             progression::D5ContinuityStatus::InvalidState,
         "invented defeat or resurrection condition rejects");
  changed = good;
  ++changed.factions[0].content_id;
  changed.continuity_digest = progression::compute_d5_continuity_digest(changed);
  expect(progression::validate_d5_continuity_state(completed.anchor, completed.completion, changed) ==
             progression::D5ContinuityStatus::InvalidEncounter,
         "foreign faction content identity rejects");
  changed = good;
  ++changed.causal_predecessor_head;
  changed.continuity_digest = progression::compute_d5_continuity_digest(changed);
  expect(progression::validate_d5_continuity_state(completed.anchor, completed.completion, changed) ==
             progression::D5ContinuityStatus::InvalidCausality,
         "broken causal predecessor head rejects");
  auto forged_receipt = completed.completion;
  ++forged_receipt.objective_head;
  forged_receipt.attestation_digest = progression::compute_d4_completion_attestation_digest(forged_receipt);
  expect(progression::validate_d5_continuity_state(completed.anchor, forged_receipt, good) ==
             progression::D5ContinuityStatus::InvalidAnchor,
         "re-digested forged completion receipt rejects");
  auto stale_anchor = completed.anchor;
  ++stale_anchor.configuration.content_compatibility_generation;
  stale_anchor.state_digest = checkpoint::compute_base_state_digest(stale_anchor);
  const auto sentinel = good;
  expect(progression::derive_d5_continuity(stale_anchor, completed.completion, continuity) ==
             progression::D5ContinuityStatus::InvalidAnchor && continuity.continuity_digest == sentinel.continuity_digest,
         "stale content generation rejects without modifying output");
  auto dirty_anchor = completed.anchor;
  dirty_anchor.d4.roster.slots[5].actor.id.slot = 99U;
  dirty_anchor.state_digest = checkpoint::compute_base_state_digest(dirty_anchor);
  expect(progression::derive_d5_continuity(dirty_anchor, completed.completion, continuity) ==
             progression::D5ContinuityStatus::InvalidAnchor && continuity.continuity_digest == sentinel.continuity_digest,
         "dirty inactive roster storage rejects atomically");
  auto duplicate_anchor = completed.anchor;
  duplicate_anchor.d4.roster.identity_history[1] = duplicate_anchor.d4.roster.identity_history[0];
  duplicate_anchor.state_digest = checkpoint::compute_base_state_digest(duplicate_anchor);
  expect(progression::derive_d5_continuity(duplicate_anchor, completed.completion, continuity) ==
             progression::D5ContinuityStatus::InvalidAnchor && continuity.continuity_digest == sentinel.continuity_digest,
         "duplicate identity history rejects atomically");
}
} // namespace

int main() {
  test_exact_derivation_and_order();
  test_tamper_and_atomicity();
  if (failures != 0) { std::cerr << failures << " D5 continuity test(s) failed\n"; return EXIT_FAILURE; }
  return EXIT_SUCCESS;
}
