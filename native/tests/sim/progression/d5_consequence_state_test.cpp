#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>

#include "sim/progression/d5_consequence_state.hpp"
#include "sim/progression/d5_deception_state.hpp"
#include "sim/tick/simulation.hpp"

namespace {
namespace checkpoint = latticewake::sim::checkpoint;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;

int failures = 0;
void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

sim::Command objective_command(std::uint64_t tick, std::uint32_t actor,
                               std::uint64_t sequence, sim::ActionKind action,
                               const checkpoint::CanonicalBaseState &state) {
  sim::Command command{.session_id = 4501U, .target_tick = tick,
                       .issuer_id = actor, .issuer_sequence = sequence,
                       .kind = action, .actor_id = actor,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  sim::encode_action_payload(command, {.objective_id = state.d4.encounter.objective_id,
                                       .objective_head = state.d4.encounter.objective_head});
  return command;
}

sim::Command transition_command(sim::Simulation &simulation, std::uint64_t tick,
                                std::uint64_t sequence) {
  sim::Command command{.session_id = 4501U, .target_tick = tick, .issuer_id = 0U,
                       .issuer_sequence = sequence,
                       .kind = sim::ActionKind::MovePositiveAxis0, .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), command),
         "Return Vow preview encodes a legal transition");
  return command;
}

struct CompletedD4 final {
  checkpoint::CanonicalBaseState anchor{};
  progression::D4CompletionAttestation completion{};
  progression::D5ContinuityState continuity{};
};

CompletedD4 completed_d4() {
  sim::Simulation simulation({.session_id = 4501U, .master_seed = 4502U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U});
  CompletedD4 result{};
  expect(simulation.export_base_state(result.anchor), "initial D4 anchor exports");
  sim::Command command{.session_id = 4501U, .target_tick = 1U, .issuer_id = 0U,
                       .issuer_sequence = 1U,
                       .kind = sim::ActionKind::MovePositiveAxis0, .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed,
         "D4 fixture reaches its Return Vow seam");
  command = transition_command(simulation, 2U, 2U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "forward Return Vow settles");
  command = transition_command(simulation, 4U, 3U);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "inverse Return Vow settles");
  command = {.session_id = 4501U, .target_tick = 6U, .issuer_id = 0U,
             .issuer_sequence = 4U, .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U, .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor),
         "return settles before objective sequence");
  command = objective_command(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike,
                              result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor), "telegraph commits");
  command = objective_command(8U, 0U, 5U, sim::ActionKind::GuardObjective,
                              result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor), "guard commits");
  command = objective_command(9U, 1U, 2U, sim::ActionKind::CommitBossStrike,
                              result.anchor);
  expect(simulation.advance_one_tick(std::span(&command, 1U)).committed &&
             simulation.export_base_state(result.anchor) &&
             result.anchor.d4.completion.event_count == 1U,
         "guarded strike emits D4 completion");
  expect(simulation.issue_d4_completion_attestation({}, result.completion) ==
             progression::TrustedD4CompletionIssueStatus::Issued,
         "Simulation emits the D4 attestation");
  expect(progression::derive_d5_continuity(result.anchor, result.completion,
                                           result.continuity) ==
             progression::D5ContinuityStatus::Derived,
         "transient continuity witness derives from full D4 history");
  return result;
}

progression::D5ConsequenceAdmission admission(const CompletedD4 &completed) {
  return {.continuity_digest = completed.continuity.continuity_digest,
          .admitted_overlay_digest = UINT64_C(0x0A55E77A0B1E0D5),
          .parent_d4_anchor_digest = completed.anchor.state_digest,
          .canonical_head = UINT64_C(901)};
}

progression::D5AftermathSelection selection(
    const progression::D5ConsequenceState &state,
    progression::D5AftermathChoice choice) {
  return {.choice = choice,
          .target_dimension = state.dimension,
          .expected_continuity_digest = state.continuity_digest,
          .expected_admitted_overlay_digest = state.admitted_overlay_digest,
          .expected_parent_d4_anchor_digest = state.parent_d4_anchor_digest,
          .expected_canonical_head = state.canonical_head};
}

void test_two_explicit_lawful_aftermaths() {
  const auto completed = completed_d4();
  const auto gate = admission(completed);
  progression::D5ConsequenceState unresolved{};
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate,
                                                   unresolved) ==
             progression::D5ConsequenceStatus::Derived &&
             unresolved.choice == progression::D5AftermathChoice::Unresolved &&
             unresolved.route_condition ==
                 progression::D5RouteCondition::LockedPendingAftermath &&
             !unresolved.recovery_route_available && unresolved.roster_count <= 16U &&
             unresolved.faction_count <= 8U && unresolved.scar_count <= 8U,
         "derivation writes only bounded unresolved consequence data");
  progression::D5DeceptionState deception{};
  expect(progression::derive_d5_deception_state(unresolved, deception) ==
             progression::D5DeceptionStatus::Derived &&
             deception.phase ==
                 progression::D5RevelationPhase::AwaitingConfrontation &&
             deception.available_evidence_count == 1U &&
             deception.evidence[0].concealed_fields != 0U &&
             deception.evidence[1].disclosed_fields >
                 deception.evidence[0].disclosed_fields,
         "D5 begins with one bounded sanitized claim and retained causal counterevidence");
  progression::D5DeceptionState confronted{};
  expect(progression::confront_d5_deception(
             unresolved, deception,
             {.expected_campaign_hash = UINT64_C(1),
              .expected_evidence_chain_head = deception.evidence_chain_head},
             confronted) == progression::D5DeceptionStatus::Confronted &&
             confronted.available_evidence_count == 2U &&
             confronted.evidence_chain_head == confronted.evidence[1].evidence_id &&
             confronted.player_belief_confidence_basis_points >
                 deception.player_belief_confidence_basis_points,
         "harmed-party confrontation reveals the causal trace without rewriting truth");
  auto stale_confrontation = confronted;
  expect(progression::confront_d5_deception(
             unresolved, deception,
             {.expected_campaign_hash = UINT64_C(1),
              .expected_evidence_chain_head = deception.evidence_chain_head + 1U},
             stale_confrontation) == progression::D5DeceptionStatus::StaleHead &&
             stale_confrontation == confronted,
         "stale evidence head rejects without publishing partial revelation");
  progression::D5ConsequenceState concord{};
  progression::D5ConsequenceState veil{};
  expect(progression::choose_d5_aftermath(
             unresolved, selection(unresolved, progression::D5AftermathChoice::BindWitness),
             concord) == progression::D5ConsequenceStatus::Selected &&
             progression::choose_d5_aftermath(
                 unresolved, selection(unresolved, progression::D5AftermathChoice::SealWake),
                 veil) == progression::D5ConsequenceStatus::Selected,
         "both aftermath choices require and admit explicit selections");
  expect(concord.state_digest != veil.state_digest &&
             concord.route_condition != veil.route_condition &&
             concord.roster[0].aftermath != veil.roster[0].aftermath &&
             concord.factions[0].aftermath != veil.factions[0].aftermath &&
             concord.scars[concord.scar_count - 1U].aftermath !=
                 veil.scars[veil.scar_count - 1U].aftermath &&
             concord.recovery_route_available && veil.recovery_route_available,
         "legal aftermaths diverge across roster, faction, scar, and route while preserving recovery");
  progression::D5ConsequenceState imported{};
  expect(progression::import_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate, concord,
                                                   imported) ==
             progression::D5ConsequenceStatus::Imported && imported == concord,
         "source-bound import accepts exactly the selected durable delta");
}

void test_rejections_are_atomic() {
  const auto completed = completed_d4();
  auto gate = admission(completed);
  progression::D5ConsequenceState unresolved{};
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate,
                                                   unresolved) ==
             progression::D5ConsequenceStatus::Derived,
         "unresolved fixture derives");
  const auto sentinel = unresolved;
  progression::D5ConsequenceState output = sentinel;

  auto forged = completed.continuity;
  forged.roster.slots[0].actor.resources.vitality.current.milli_units += 1;
  forged.continuity_digest = progression::compute_d5_continuity_digest(forged);
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   forged, gate, output) ==
             progression::D5ConsequenceStatus::InvalidContinuity && output == sentinel,
         "changed inherited vitality cannot cross the compact delta boundary");
  forged = completed.continuity;
  forged.roster.slots[1].actor.identity = forged.roster.slots[0].actor.identity;
  forged.continuity_digest = progression::compute_d5_continuity_digest(forged);
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   forged, gate, output) ==
             progression::D5ConsequenceStatus::InvalidContinuity && output == sentinel,
         "duplicate stable identity rejects before output mutation");
  auto wrong = gate;
  ++wrong.admitted_overlay_digest;
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, wrong, output) ==
             progression::D5ConsequenceStatus::Derived && output != sentinel,
         "a separately admitted overlay derives a distinct pinned candidate");
  // A valid overlay is a distinct context; a mismatch appears when importing
  // the prior image through that context, never as a guessed catalog failure.
  output = sentinel;
  expect(progression::import_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, wrong, sentinel,
                                                   output) ==
             progression::D5ConsequenceStatus::InvalidState && output == sentinel,
         "wrong overlay context rejects a prior consequence image atomically");
  wrong = gate; ++wrong.parent_d4_anchor_digest;
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, wrong, output) ==
             progression::D5ConsequenceStatus::InvalidAdmission && output == sentinel,
         "wrong parent anchor rejects");
  wrong = gate; wrong.target_dimension = 4U;
  expect(progression::derive_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, wrong, output) ==
             progression::D5ConsequenceStatus::InvalidAdmission && output == sentinel,
         "wrong successor dimension rejects");

  auto stale = selection(sentinel, progression::D5AftermathChoice::BindWitness);
  ++stale.expected_canonical_head;
  expect(progression::choose_d5_aftermath(sentinel, stale, output) ==
             progression::D5ConsequenceStatus::StaleHead && output == sentinel,
         "stale authority head rejects atomically");
  auto missing = selection(sentinel, progression::D5AftermathChoice::Unresolved);
  expect(progression::choose_d5_aftermath(sentinel, missing, output) ==
             progression::D5ConsequenceStatus::MissingChoice && output == sentinel,
         "missing choice cannot infer a route unlock");
  auto unknown = selection(sentinel, static_cast<progression::D5AftermathChoice>(99U));
  expect(progression::choose_d5_aftermath(sentinel, unknown, output) ==
             progression::D5ConsequenceStatus::UnknownChoice && output == sentinel,
         "unknown choice rejects");
  progression::D5ConsequenceState selected{};
  expect(progression::choose_d5_aftermath(
             sentinel, selection(sentinel, progression::D5AftermathChoice::BindWitness),
             selected) == progression::D5ConsequenceStatus::Selected,
         "explicit choice selects once");
  expect(progression::choose_d5_aftermath(
             selected, selection(selected, progression::D5AftermathChoice::SealWake),
             output) == progression::D5ConsequenceStatus::DuplicateChoice && output == sentinel,
         "duplicate choice cannot rewrite durable consequence");

  auto reordered = sentinel;
  if (reordered.scar_count > 1U) {
    std::swap(reordered.scars[0], reordered.scars[reordered.scar_count - 1U]);
  } else {
    // The compact D4 fixture has one causal predecessor.  Altering its order
    // key exercises the same exact-source/order check without inventing a
    // second source event.
    ++reordered.scars[0].predecessor.observation_tick;
  }
  reordered.state_digest = progression::compute_d5_consequence_state_digest(reordered);
  expect(progression::import_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate, reordered,
                                                   output) ==
             progression::D5ConsequenceStatus::InvalidState && output == sentinel,
         "reordered or altered causal predecessor records reject");
  auto dropped = sentinel;
  --dropped.scar_count;
  dropped.state_digest = progression::compute_d5_consequence_state_digest(dropped);
  expect(progression::import_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate, dropped,
                                                   output) ==
             progression::D5ConsequenceStatus::InvalidState && output == sentinel,
         "dropped causal predecessor records reject");
  auto overflow = sentinel;
  overflow.roster_count = overflow.roster.size() + 1U;
  overflow.state_digest = progression::compute_d5_consequence_state_digest(overflow);
  expect(progression::import_d5_consequence_state(completed.anchor, completed.completion,
                                                   completed.continuity, gate, overflow,
                                                   output) ==
             progression::D5ConsequenceStatus::InvalidState && output == sentinel,
         "capacity overflow rejects before an import copy");
}

} // namespace

int main() {
  test_two_explicit_lawful_aftermaths();
  test_rejections_are_atomic();
  if (failures != 0) {
    std::cerr << failures << " D5 consequence state test(s) failed\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
