#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>
#include <vector>

#include "persistence/migrations/d4_to_d5.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d5_session_authority.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"

namespace allocation_fault {
std::ptrdiff_t fail_after = -1;
}

void *operator new(std::size_t size) {
  if (allocation_fault::fail_after == 0)
    throw std::bad_alloc();
  if (allocation_fault::fail_after > 0)
    --allocation_fault::fail_after;
  if (void *pointer = std::malloc(size))
    return pointer;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *pointer) noexcept { std::free(pointer); }
void operator delete[](void *pointer) noexcept { std::free(pointer); }
void operator delete(void *pointer, std::size_t) noexcept {
  std::free(pointer);
}
void operator delete[](void *pointer, std::size_t) noexcept {
  std::free(pointer);
}

namespace {

namespace checkpoint = latticewake::sim::checkpoint;
namespace migration = latticewake::persistence::migrations;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;
namespace universe_progression = latticewake::universe::progression;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

const universe_progression::MandatoryAxisPolicy &policy() {
  static const auto value =
      universe_progression::make_d5_mandatory_axis_fixture();
  return value;
}

const universe_progression::MandatoryAxisAdmission &admission() {
  static const auto value = [] {
    universe_progression::MandatoryAxisAdmission admitted{};
    (void)universe_progression::admit_mandatory_axis_policy(policy(), admitted);
    return admitted;
  }();
  return value;
}

checkpoint::CanonicalBaseState d4_state() {
  // This is an immutable handoff carrier, not a fabricated live Simulation
  // state.  The current D4 slice has a different world schema than DIM-005;
  // a production completion issuer must provide a base state from the policy's
  // actual predecessor world.  The session checks the available public pins.
  checkpoint::CanonicalBaseState state{};
  state.configuration = {.session_id = 901U,
                         .master_seed = 902U,
                         .ruleset_generation = 1U,
                         .content_compatibility_generation = 1U,
                         .tick_pipeline_version = 1U};
  state.environment = {
      .dimension = 4U,
      .universe_id = policy().predecessor_schema.universe_id,
      .world_id = policy().predecessor_schema.world_id,
      .topology_epoch = policy().predecessor_schema.topology_epoch,
      .schema_digest = policy().predecessor_schema.schema_digest};
  state.canonical = {
      .tick = 17U,
      .session_id = state.configuration.session_id,
      .ruleset_generation = state.configuration.ruleset_generation,
      .content_compatibility_generation =
          state.configuration.content_compatibility_generation,
      .tick_pipeline_version = state.configuration.tick_pipeline_version};
  state.d4.completion = {
      .event_count = 1U,
      .event_identity = progression::kD4CompletionEventIdentity,
      .event_version = progression::kD4CompletionEventVersion,
      .committed_tick = state.canonical.tick,
      .objective_id = UINT64_C(0x4d0a000000000201),
      .objective_head = UINT64_C(0x4d0a000000000203),
      .objective_guard_count = 1U,
      .boss_strike_count = 1U,
  };
  state.d4.completion.facts_digest =
      progression::compute_d4_completion_facts_digest(state.d4.completion);
  state.canonical_hash = UINT64_C(0xd400000000000001);
  state.state_digest = checkpoint::compute_base_state_digest(state);
  return state;
}

migration::SaveDocument source_document() {
  migration::SaveDocument source{};
  source.contract = {.format_version = migration::kMigrationSaveFormatVersion,
                     .coordinate_schema = policy().predecessor_schema,
                     .heads = {.universe_head = policy().heads.universe_head,
                               .topology_head = policy().heads.topology_head,
                               .law_head = policy().heads.law_head,
                               .content_head = policy().heads.content_head}};
  migration::CanonicalRecord entity{};
  entity.kind = migration::RecordKind::Entity;
  entity.identity = 1U;
  entity.state_identity = 2U;
  entity.reference_identity = 3U;
  entity.causal_head = 4U;
  entity.resource_quantity = 5U;
  source.records.push_back(entity);
  return source;
}

migration::MigrationResult migration_result() {
  const auto source = source_document();
  std::vector<std::byte> bytes;
  expect(migration::encode_document(source, bytes) ==
             migration::MigrationError::None,
         "D5 handoff source document encodes");
  universe_progression::MandatoryAxisAdmission certified = admission();
  migration::MigrationRequest request{};
  request.expected_source = source.contract;
  request.policy = {
      .policy_version = 7U,
      .policy_id = 8U,
      .decision_id = 9U,
      .destination = {.format_version = migration::kMigrationSaveFormatVersion,
                      .coordinate_schema = policy().successor_schema,
                      .heads = {.universe_head = policy().heads.universe_head,
                                .topology_head = policy().heads.topology_head,
                                .law_head = policy().heads.law_head,
                                .content_head = policy().heads.content_head}},
      .x5_spawn_coordinate = policy().added_axis_spawn_coordinate,
      .mandatory_axis_policy = &policy(),
      .mandatory_axis_admission = &certified};
  migration::MigrationResult result{};
  expect(migration::migrate_d4_to_d5(bytes, request, result) ==
             migration::MigrationError::None,
         "D5 handoff uses public injective migration result");
  return result;
}

progression::D4CompletionAttestation
untrusted_policy_fixture_completion(
    const checkpoint::CanonicalBaseState &state,
    const migration::MigrationResult &) {
  // The DIM-005 fixture has a policy-specific predecessor environment that
  // the current production D4 Simulation intentionally does not emulate.
  // This is therefore a wire-level *untrusted fixture*, never a production
  // issuer. Production cutover coverage below obtains its receipt solely from
  // a three-tick Simulation journey.
  const auto &event = state.d4.completion;
  progression::D4CompletionAttestation completion{
      .session_id = state.configuration.session_id,
      .committed_tick = state.canonical.tick,
      .d4_state_digest = state.state_digest,
      .d4_canonical_hash = state.canonical_hash,
      .d4_schema_digest = state.environment.schema_digest,
      .source_document_digest = event.facts_digest,
      .completion_event_identity = event.event_identity,
      .completion_event_version = event.event_version,
      .completion_facts_digest = event.facts_digest,
      .objective_id = event.objective_id,
      .objective_head = event.objective_head,
      .objective_guard_count = event.objective_guard_count,
      .boss_strike_count = event.boss_strike_count,
  };
  completion.attestation_digest =
      progression::compute_d4_completion_attestation_digest(completion);
  expect(completion.attestation_digest != 0U,
         "untrusted policy fixture has a syntactically valid receipt image");
  return completion;
}

progression::D5ProjectionAcceptance projection() {
  return {.version = 1U,
          .schema_id = policy().projection.schema_id,
          .hidden_axis_mask = policy().projection.hidden_axis_mask,
          .route_preview_capacity = policy().projection.required_route_previews,
          .disclosure_flags = policy().projection.disclosure_flags};
}

progression::D5BootstrapStatus
bootstrap(progression::D5SessionAuthority &session,
          const checkpoint::CanonicalBaseState &state,
          const progression::D4CompletionAttestation &completion,
          const migration::MigrationResult &migrated,
          const progression::D5ProjectionAcceptance &accepted = projection()) {
  return session.bootstrap(state, completion, migrated, policy(), admission(),
                           accepted);
}

void test_atomic_handoff_and_two_route_completion() {
  const auto state = d4_state();
  const auto migrated = migration_result();
  const auto completion = untrusted_policy_fixture_completion(state, migrated);
  const auto before_digest = state.state_digest;
  expect(progression::D5SessionAuthority::cancel_before_bootstrap(state,
                                                                  completion) &&
             state.state_digest == before_digest,
         "pre-cutover cancellation is pure and retains exact D4 bytes");

  progression::D5SessionAuthority session{};
  expect(bootstrap(session, state, completion, migrated) ==
                 progression::D5BootstrapStatus::Bootstrapped &&
             session.d5_active() && state.state_digest == before_digest,
         "validated handoff atomically switches only wrapper authority to D5");
  const auto previews = session.route_previews();
  expect(previews[0].ready && previews[1].ready &&
             previews[0].route_id != previews[1].route_id &&
             previews[0].required_hidden_axis == 4U &&
             previews[1].required_hidden_axis == 4U,
         "D5 publishes two distinct x5-aware route previews");
  const auto initial = session.snapshot();
  expect(initial.axes[4] == policy().added_axis_spawn_coordinate &&
             initial.node_id == policy().start_node_id,
         "D5 starts at the admitted x5 spawn and start node");

  expect(session.submit({.kind = progression::D5IntentKind::SelectRoute,
                         .route_id = previews[1].route_id,
                         .authority_head = previews[1].authority_head})
                 .status == progression::D5IntentStatus::Committed,
         "player selects the conservative D5 route through a legal intent");
  const auto selected = session.snapshot();
  expect(session.submit(
                    {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                     .route_id = previews[0].route_id,
                     .transition_id = policy().routes[0].steps[0].transition_id,
                     .authority_head = selected.canonical_head})
                     .status == progression::D5IntentStatus::IllegalStep &&
             session.snapshot().canonical_head == selected.canonical_head,
         "route mixing rejects atomically");
  expect(session.submit(
                    {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                     .route_id = selected.selected_route_id,
                     .transition_id = policy().routes[1].steps[0].transition_id,
                     .authority_head = selected.canonical_head})
                 .status == progression::D5IntentStatus::Committed,
         "ordinary route edge reaches the x4/x5 seam source lawfully");
  const auto at_seam = session.snapshot();
  const auto seam_preview = session.preview_seam(at_seam.selected_route_id);
  expect(seam_preview.ready &&
             seam_preview.plan.destination.axes[4] != initial.axes[4],
         "seam preview exposes the required x5 consequence before commit");
  expect(session.submit({.kind = progression::D5IntentKind::CommitSeam,
                         .route_id = at_seam.selected_route_id,
                         .transition_id = seam_preview.plan.seam_id,
                         .authority_head = at_seam.canonical_head,
                         .target_tick = at_seam.tick + 1U})
                 .status == progression::D5IntentStatus::IllegalTransit,
         "wrong seam commit tick rejects without mutating D5");
  expect(session.submit({.kind = progression::D5IntentKind::CommitSeam,
                         .route_id = at_seam.selected_route_id,
                         .transition_id = seam_preview.plan.seam_id,
                         .authority_head = at_seam.canonical_head,
                         .target_tick = at_seam.tick})
                 .status == progression::D5IntentStatus::Committed,
         "seam commits through native transit rules");
  const auto in_transit = session.snapshot();
  expect(session.submit({.kind = progression::D5IntentKind::SettleTransit,
                         .route_id = in_transit.selected_route_id,
                         .authority_head = in_transit.canonical_head,
                         .target_tick = in_transit.tick})
                 .status == progression::D5IntentStatus::TransitNotDue,
         "arrival before declared D5 transit completion rejects atomically");
  expect(session.submit({.kind = progression::D5IntentKind::SettleTransit,
                         .route_id = in_transit.selected_route_id,
                         .authority_head = in_transit.canonical_head,
                         .target_tick = seam_preview.plan.arrival_tick})
                     .status == progression::D5IntentStatus::Committed &&
             session.snapshot().objective_complete &&
             session.snapshot().axes[4] != 0,
         "legal x5 traversal completes the D5 objective");
  expect(bootstrap(session, state, completion, migrated) ==
             progression::D5BootstrapStatus::AlreadyBootstrapped,
         "duplicate handoff retry cannot create a second D5 authority");
}

void test_issuer_and_current_d4_schema_blocker() {
  const auto migrated = migration_result();

  latticewake::sim::Simulation live({
      .session_id = 901U,
      .master_seed = 902U,
      .ruleset_generation = 1U,
      .content_compatibility_generation = 1U,
  });
  checkpoint::CanonicalBaseState live_state{};
  expect(live.export_base_state(live_state),
         "current Simulation exports its public canonical D4 base state");
  const auto bridge =
      progression::assess_d4_schema_bridge(live_state, policy());
  const auto expected_mismatches = progression::D4SchemaMismatchUniverse |
                                   progression::D4SchemaMismatchWorld |
                                   progression::D4SchemaMismatchTopologyEpoch |
                                   progression::D4SchemaMismatchDigest;
  expect(bridge.status ==
                 progression::D4SchemaBridgeStatus::AdaptationRequired &&
             bridge.mismatch_mask == expected_mismatches &&
             live_state.environment.dimension == 4U &&
             live_state.environment.universe_id == 101U &&
             live_state.environment.world_id == 202U &&
             live_state.environment.topology_epoch == 3U,
         "live D4 and DIM-005 predecessor mismatch is normalized and fails "
         "closed");
  progression::D4CompletionAttestation live_completion{};
  live_completion.session_id = 77U;
  const auto untouched_live_completion = live_completion;
  expect(live.issue_d4_completion_attestation(
             {.cancellation_requested = true}, live_completion) ==
                 progression::TrustedD4CompletionIssueStatus::Cancelled &&
             live_completion == untouched_live_completion &&
             live.issue_d4_completion_attestation({}, live_completion) ==
                 progression::TrustedD4CompletionIssueStatus::Incomplete &&
             live_completion == untouched_live_completion,
         "cancelled and incomplete trusted issuance leave caller output atomic");

  const auto objective_command = [](std::uint64_t tick, std::uint32_t actor,
                                    std::uint64_t sequence,
                                    sim::ActionKind action,
                                    const checkpoint::CanonicalBaseState &source) {
    sim::Command command{.session_id = 901U,
                         .target_tick = tick,
                         .issuer_id = actor,
                         .issuer_sequence = sequence,
                         .kind = action,
                         .actor_id = actor,
                         .ruleset_generation = 1U,
                         .content_compatibility_generation = 1U,
                         .tick_pipeline_version = 1U};
    sim::encode_action_payload(
        command,
        sim::ObjectivePayload{
            .objective_id = source.d4.encounter.objective_id,
            .objective_head = source.d4.encounter.objective_head});
    return command;
  };
  const auto transition_command = [&live](std::uint64_t tick,
                                          std::uint64_t sequence) {
    sim::Command command{.session_id = 901U,
                         .target_tick = tick,
                         .issuer_id = 0U,
                         .issuer_sequence = sequence,
                         .kind = sim::ActionKind::MovePositiveAxis0,
                         .actor_id = 0U,
                         .ruleset_generation = 1U,
                         .content_compatibility_generation = 1U,
                         .tick_pipeline_version = sim::kTickPipelineVersion};
    expect(sim::integration::write_transition_payload(
               live.preview_d4_transition(), command),
           "live completion journey encodes a legal Return Vow seam command");
    return command;
  };
  sim::Command command{.session_id = 901U,
                       .target_tick = 1U,
                       .issuer_id = 0U,
                       .issuer_sequence = 1U,
                       .kind = sim::ActionKind::MovePositiveAxis0,
                       .actor_id = 0U,
                       .ruleset_generation = 1U,
                       .content_compatibility_generation = 1U,
                       .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(live.advance_one_tick(std::span(&command, 1)).committed,
         "live completion journey reaches the canonical D4 seam");
  command = transition_command(2U, 2U);
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.advance_one_tick({}).committed,
         "live completion journey settles the forward Return Vow path");
  command = transition_command(4U, 3U);
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.advance_one_tick({}).committed,
         "live completion journey settles the inverse Return Vow path");
  command = {.session_id = 901U,
             .target_tick = 6U,
             .issuer_id = 0U,
             .issuer_sequence = 4U,
             .kind = sim::ActionKind::MoveNegativeAxis0,
             .actor_id = 0U,
             .ruleset_generation = 1U,
             .content_compatibility_generation = 1U,
             .tick_pipeline_version = sim::kTickPipelineVersion};
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.export_base_state(live_state) &&
             live_state.d4.return_vow.forward_settled &&
             live_state.d4.return_vow.return_settled,
         "live completion journey returns to D5 ingress with settled Return Vow evidence");
  command = objective_command(7U, 1U, 1U,
                              sim::ActionKind::TelegraphBossStrike,
                              live_state);
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.export_base_state(live_state),
         "live completion journey commits the canonical boss telegraph");
  command = objective_command(8U, 0U, 5U, sim::ActionKind::GuardObjective,
                              live_state);
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.export_base_state(live_state),
         "live completion journey commits the canonical objective guard");
  command = objective_command(9U, 1U, 2U,
                              sim::ActionKind::CommitBossStrike, live_state);
  expect(live.advance_one_tick(std::span(&command, 1)).committed &&
             live.export_base_state(live_state) &&
             live_state.d4.completion.event_count == 1U &&
             live_state.d4.completion.committed_tick == 9U,
         "guarded boss resolution emits exactly one canonical completion event");
  expect(live.issue_d4_completion_attestation(
             {.expected_canonical_hash = live.canonical_hash() + 1U},
             live_completion) ==
                 progression::TrustedD4CompletionIssueStatus::StaleCanonicalHash &&
             live_completion == untouched_live_completion,
         "stale completion issuance cannot publish a receipt");
  expect(live.issue_d4_completion_attestation({}, live_completion) ==
                 progression::TrustedD4CompletionIssueStatus::Issued,
         "Simulation issues completion only from its canonical event");
  progression::D4CompletionAttestation duplicate{};
  expect(live.issue_d4_completion_attestation({}, duplicate) ==
                 progression::TrustedD4CompletionIssueStatus::Issued &&
             duplicate == live_completion,
         "one-shot canonical event yields one deterministic idempotent receipt");

  const progression::D4ObjectiveFacts matching_facts{
      .objective_complete = true,
      .completion_event_identity = live_state.d4.completion.event_identity,
      .completion_event_version = live_state.d4.completion.event_version,
      .committed_tick = live_state.canonical.tick,
      .observed_state_digest = live_state.state_digest,
      .observed_canonical_hash = live_state.canonical_hash,
      .source_document_digest = live_state.d4.completion.facts_digest,
  };
  const auto receipt_before_compatibility_check = live_completion;
  expect(progression::validate_d4_completion_facts(
             live_state, matching_facts, live_completion) ==
                 progression::D4CompletionIssueStatus::Validated &&
             live_completion == receipt_before_compatibility_check,
         "legacy facts surface verifies an already-issued receipt without minting or mutation");

  auto forged = live_completion;
  ++forged.objective_head;
  forged.attestation_digest =
      progression::compute_d4_completion_attestation_digest(forged);
  progression::D5SessionAuthority forged_blocked{};
  expect(progression::validate_d4_completion_attestation(live_state, forged) ==
                 progression::D4CompletionValidationStatus::StateMismatch &&
             bootstrap(forged_blocked, live_state, forged, migrated) ==
                 progression::D5BootstrapStatus::StaleCompletionAttestation &&
             !forged_blocked.d5_active(),
         "re-digested forged receipt cannot cross the canonical D4 completion boundary");
  progression::D5SessionAuthority blocked{};
  expect(bootstrap(blocked, live_state, live_completion, migrated) ==
                 progression::D5BootstrapStatus::SchemaBridgeUnavailable &&
             !blocked.d5_active(),
         "actual completed live D4 cutover still fails closed at schema bridge before DIM-005 migration "
         "consumption");
}

void test_fast_route_save_restart_and_axis_ablation() {
  const auto state = d4_state();
  const auto migrated = migration_result();
  const auto completion = untrusted_policy_fixture_completion(state, migrated);
  progression::D5SessionAuthority session{};
  expect(bootstrap(session, state, completion, migrated) ==
             progression::D5BootstrapStatus::Bootstrapped,
         "fast-route fixture bootstrap succeeds after exact schema proof");
  progression::D5SessionStateImage initial_image{};
  progression::D5SessionAuthority initial_restored{};
  expect(
      session.export_state(initial_image) &&
          initial_restored.import_state(initial_image, policy(), admission(),
                                        projection()) ==
              progression::D5StateImportStatus::Imported &&
          initial_restored.route_previews()[0].ready,
      "unselected D5 start state is saveable and restores both route choices");
  const auto route = session.route_previews()[0];
  expect(session.submit({.kind = progression::D5IntentKind::SelectRoute,
                         .route_id = route.route_id,
                         .authority_head = route.authority_head})
                 .status == progression::D5IntentStatus::Committed,
         "fast x5 route is selectable");
  auto head = session.snapshot();
  expect(session.submit(
                    {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                     .route_id = route.route_id,
                     .transition_id = policy().routes[0].steps[0].transition_id,
                     .authority_head = head.canonical_head - 1U})
                     .status == progression::D5IntentStatus::StalePreview &&
             session.snapshot().canonical_head == head.canonical_head,
         "stale route head rejects atomically");
  expect(session.submit(
                    {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
                     .route_id = route.route_id,
                     .transition_id = policy().routes[0].steps[0].transition_id,
                     .authority_head = head.canonical_head})
                 .status == progression::D5IntentStatus::Committed,
         "fast route reaches its x5 seam source");
  head = session.snapshot();
  const auto seam = session.preview_seam(route.route_id);
  expect(session.submit({.kind = progression::D5IntentKind::CommitSeam,
                         .route_id = route.route_id,
                         .transition_id = seam.plan.seam_id,
                         .authority_head = head.canonical_head,
                         .target_tick = head.tick})
                 .status == progression::D5IntentStatus::Committed,
         "fast x5 seam commits");

  progression::D5SessionStateImage image{};
  expect(session.export_state(image),
         "in-transit D5 authority exports a pointer-free restart image");
  progression::D5SessionAuthority restored{};
  expect(restored.import_state(image, policy(), admission(), projection()) ==
                 progression::D5StateImportStatus::Imported &&
             restored.snapshot().canonical_head ==
                 session.snapshot().canonical_head,
         "D5 restart image round-trips the exact canonical head");

  auto tampered = image;
  ++tampered.actor.pending_destination.axes[4];
  expect(progression::D5SessionAuthority{}.import_state(
             tampered, policy(), admission(), projection()) ==
             progression::D5StateImportStatus::DigestMismatch,
         "tampered hidden-axis image bytes reject before publication");
  auto ablated = image;
  ablated.actor.pending_destination.axes[4] =
      policy().added_axis_spawn_coordinate;
  ablated.image_digest =
      progression::compute_d5_session_state_image_digest(ablated);
  expect(progression::D5SessionAuthority{}.import_state(
             ablated, policy(), admission(), projection()) ==
             progression::D5StateImportStatus::InvalidState,
         "x5-ablated but re-digested transit image cannot preserve its "
         "authority head");

  const auto transit = restored.snapshot();
  expect(restored.submit({.kind = progression::D5IntentKind::SettleTransit,
                          .route_id = route.route_id,
                          .authority_head = transit.canonical_head,
                          .target_tick = seam.plan.arrival_tick})
                     .status == progression::D5IntentStatus::Committed &&
             restored.snapshot().objective_complete &&
             restored.snapshot().axes[4] !=
                 policy().added_axis_spawn_coordinate,
         "restored fast route completes only after an operational x5 change");
}

void test_certificate_stale_projection_and_wrong_x5_rejections() {
  const auto state = d4_state();
  const auto migrated = migration_result();
  auto completion = untrusted_policy_fixture_completion(state, migrated);
  progression::D5SessionAuthority session{};
  ++completion.d4_canonical_hash;
  expect(bootstrap(session, state, completion, migrated) ==
                 progression::D5BootstrapStatus::StaleCompletionAttestation &&
             !session.d5_active(),
         "stale D4 canonical completion binding rejects before cutover");

  completion = untrusted_policy_fixture_completion(state, migrated);
  ++completion.source_document_digest;
  expect(progression::validate_d4_completion_attestation(state, completion) ==
                 progression::D4CompletionValidationStatus::Tampered &&
             bootstrap(session, state, completion, migrated) ==
                 progression::D5BootstrapStatus::InvalidCompletionAttestation &&
             !session.d5_active(),
         "tampered D4 completion receipt rejects before migration consumption");

  completion = untrusted_policy_fixture_completion(state, migrated);
  auto unavailable = projection();
  unavailable.disclosure_flags = 0U;
  expect(bootstrap(session, state, completion, migrated, unavailable) ==
                 progression::D5BootstrapStatus::ProjectionUnavailable &&
             !session.d5_active(),
         "missing hidden-axis projection disclosure fails closed");

  migration::SaveDocument forged_document{};
  expect(
      migration::decode_document(migrated.successor_bytes, forged_document) ==
          migration::MigrationError::None,
      "successor decodes for wrong-x5 negative control");
  forged_document.records[0].axes[4] = policy().added_axis_spawn_coordinate + 1;
  forged_document.receipt.destination_digest = 0U;
  std::vector<std::byte> forged_bytes;
  expect(migration::encode_document(forged_document, forged_bytes) ==
             migration::MigrationError::None,
         "wrong-x5 document re-encodes with valid wire checksum");
  forged_document.receipt.destination_digest =
      migration::document_digest(forged_bytes);
  expect(migration::encode_document(forged_document, forged_bytes) ==
             migration::MigrationError::None,
         "wrong-x5 document carries a repaired semantic digest");
  migration::MigrationResult wrong_x5 = migrated;
  wrong_x5.successor_bytes = forged_bytes;
  wrong_x5.receipt = forged_document.receipt;
  expect(bootstrap(session, state, completion, wrong_x5) ==
                 progression::D5BootstrapStatus::InvalidMigration &&
             !session.d5_active(),
         "in-bounds but wrong x5 migration fails the live policy check");

  auto cross_certificate = admission();
  ++cross_certificate.evidence_head;
  expect(session.bootstrap(state, completion, migrated, policy(),
                           cross_certificate, projection()) ==
                 progression::D5BootstrapStatus::InvalidMandatoryAxisProof &&
             !session.d5_active(),
         "cross-paired mandatory-axis certificate rejects atomically");
}

void test_allocation_failure_is_atomic() {
  const auto state = d4_state();
  const auto migrated = migration_result();
  const auto completion = untrusted_policy_fixture_completion(state, migrated);
  bool eventually_bootstraps = false;
  for (std::ptrdiff_t failure = 0; failure < 32; ++failure) {
    progression::D5SessionAuthority session{};
    allocation_fault::fail_after = failure;
    const auto status = bootstrap(session, state, completion, migrated);
    allocation_fault::fail_after = -1;
    if (status == progression::D5BootstrapStatus::Bootstrapped) {
      eventually_bootstraps = true;
      break;
    }
    expect(status == progression::D5BootstrapStatus::AllocationFailure &&
               !session.d5_active(),
           "allocation failure leaves D4 wrapper authority untouched");
  }
  expect(eventually_bootstraps,
         "bootstrap succeeds after every allocation-fault stage is removed");
}

} // namespace

int main() {
  test_issuer_and_current_d4_schema_blocker();
  test_atomic_handoff_and_two_route_completion();
  test_fast_route_save_restart_and_axis_ablation();
  test_certificate_stale_projection_and_wrong_x5_rejections();
  test_allocation_failure_is_atomic();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
