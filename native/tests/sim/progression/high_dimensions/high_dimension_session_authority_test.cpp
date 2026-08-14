#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"
#include "universe/progression/high_dimensions/high_dimension_fixtures.hpp"

namespace {

namespace migration = latticewake::persistence::migrations::high_dimensions;
namespace high = latticewake::universe::progression::high_dimensions;
namespace session = latticewake::sim::progression::high_dimensions;
namespace substrate = latticewake::universe::worldgen::high_dimensions::v1;

int failures = 0;
void expect(bool value, std::string_view message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

const high::HighDimensionPolicy& policy_for(std::uint8_t dimension) {
  static const auto policies = high::make_all_high_dimension_fixtures();
  return policies[dimension - 6U];
}
const high::HighDimensionAdmission& admission_for(std::uint8_t dimension) {
  static const auto admissions = [] {
    std::array<high::HighDimensionAdmission, high::kHighDimensionPolicyCount> out{};
    for (std::size_t index = 0; index < out.size(); ++index)
      (void)high::admit_high_dimension_policy(policy_for(static_cast<std::uint8_t>(index + 6U)), out[index]);
    return out;
  }();
  return admissions[dimension - 6U];
}
migration::ContractHeads heads(std::uint64_t base) {
  return {.universe_head = base + 1U, .topology_head = base + 2U,
          .law_head = base + 3U, .content_head = base + 4U};
}

migration::SessionDocument d5_source() {
  migration::SessionDocument source{};
  source.contract = {.coordinate_schema = policy_for(6U).predecessor_schema,
                     .heads = heads(100U)};
  source.records.push_back({.kind = migration::SessionRecordKind::Actor,
                            .identity = 77U,
                            .state_identity = 701U,
                            .reference_identity = 702U,
                            .causal_head = 703U,
                            .resource_quantity = 704U,
                            .lore_pin = 705U,
                            .climate_pin = 706U});
  return source;
}
std::vector<std::byte> encode(const migration::SessionDocument& document) {
  std::vector<std::byte> bytes;
  expect(migration::encode_document(document, bytes) == migration::MigrationError::None,
         "session source encodes");
  return bytes;
}
migration::MigrationResult migrate(std::vector<std::byte> source, std::uint8_t dimension) {
  migration::SessionDocument decoded{};
  expect(migration::decode_document(source, decoded) == migration::MigrationError::None,
         "migration source cold-decodes");
  migration::MigrationResult result{};
  const migration::MigrationRequest request{.expected_source = decoded.contract,
                                             .policy = &policy_for(dimension),
                                             .admission = &admission_for(dimension)};
  expect(migration::migrate_one_dimension(source, request, result) == migration::MigrationError::None,
         "sequential cold migration succeeds");
  return result;
}

session::HighDimensionExternalAttestation attest(
    const migration::MigrationResult& migrated, std::uint8_t successor_dimension) {
  migration::SessionDocument source{};
  expect(migration::decode_document(migrated.original_bytes, source) == migration::MigrationError::None,
         "attested source decodes");
  session::HighDimensionExternalAttestation result{
      .predecessor_dimension = static_cast<std::uint8_t>(successor_dimension - 1U),
      .predecessor_schema_digest = source.contract.coordinate_schema.schema_digest,
      .predecessor_heads = source.contract.heads,
      .source_document_digest = migration::document_digest(migrated.original_bytes),
      .completion_event_identity = UINT64_C(0xa500000000000000) | successor_dimension,
      .completion_event_version = 1U,
      .committed_tick = 41U,
      .prior_session_head = UINT64_C(0xa600000000000000) | successor_dimension,
      .actor_identity = 77U,
      .actor_class = 702U,
      .actor_node_id = 701U,
      .actor_state_head = 703U,
      .actor_energy = 704U,
      .actor_cooldown_until_tick = 49U};
  if (successor_dimension == 6U) {
    // D6-specific ledger pins are explicit even in this source-local
    // high-dimension authority fixture.  The callback remains the trust
    // boundary for this test; the shape gate must not accept the legacy,
    // under-bound zero form.
    result.predecessor_completion_provenance_digest =
        UINT64_C(0xd5c0a10000000011);
    result.predecessor_completion_issuance_sequence = 1U;
    result.predecessor_campaign_version = 2U;
    result.predecessor_campaign_hash = UINT64_C(0xd5c0a10000000012);
    result.predecessor_d5_image_digest = UINT64_C(0xd5c0a10000000013);
  }
  if (successor_dimension > 6U) {
    const auto& prior = policy_for(static_cast<std::uint8_t>(successor_dimension - 1U));
    const auto& prior_admission = admission_for(static_cast<std::uint8_t>(successor_dimension - 1U));
    result.prior_policy_digest = prior_admission.policy_digest;
    result.prior_policy_evidence_head = prior_admission.evidence_head;
    result.completion_event_identity = prior.completion_event_identity;
    result.completion_event_version = prior.completion_event_version;
  }
  result.attestation_digest =
      session::compute_high_dimension_external_attestation_digest(result);
  return result;
}

const session::HighDimensionSubstrateEvidence& d6_substrate_evidence() {
  static const auto evidence = [] {
    substrate::HighDimensionWorldManifestV1 manifest{};
    expect(substrate::admit_world_manifest(policy_for(6U), admission_for(6U),
                                            manifest) ==
               substrate::SubstrateStatusV1::Valid,
           "D6 activation manifest admits");
    substrate::ChunkRequestV1 request{};
    request.key = {
        .universe_seed = UINT64_C(0xd600000000000001),
        .universe_identity = manifest.session_entry_schema.universe_id,
        .world_identity = UINT64_C(0xd600000000000002),
        .world_ordinal = 1U,
        .dimension = manifest.dimension,
        .axis_schema_digest = manifest.session_entry_schema.schema_digest,
        .topology_epoch = manifest.session_entry_schema.topology_epoch,
        .law_head = manifest.laws.law_head,
        .content_head = manifest.laws.content_head,
        .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
        .resource_catalog_head = manifest.catalogs.resource_catalog_head,
        .event_catalog_head = manifest.catalogs.event_catalog_head};
    for (std::uint8_t axis = 0U; axis < manifest.dimension; ++axis)
      request.key.chunk.minimum_cell[axis] =
          manifest.axes[axis].session_bounds.minimum;
    substrate::SparseChunkV1 chunk{};
    expect(substrate::generate_chunk(manifest, request, chunk) ==
               substrate::SubstrateStatusV1::Valid,
           "D6 activation chunk generates");
    substrate::ChunkAdmissionV1 admitted{};
    expect(substrate::admit_chunk(manifest, chunk, admitted) ==
               substrate::SubstrateStatusV1::Valid,
           "D6 activation chunk admits");
    return session::HighDimensionSubstrateEvidence{
        .dimension = 6U,
        .successor_schema_digest =
            policy_for(6U).successor_schema.schema_digest,
        .policy_digest = admission_for(6U).policy_digest,
        .policy_evidence_head = admission_for(6U).evidence_head,
        .manifest_digest = manifest.manifest_digest,
        .generator_identity = manifest.generator_identity,
        .generator_version = manifest.generator_version,
        .generation_key_digest = chunk.key_digest,
        .chunk_digest = chunk.chunk_digest,
        .chunk_evidence_head = admitted.evidence_head,
        .reachable_node_count = admitted.reachable_node_count,
        .inverse_seam_pair_count = admitted.inverse_seam_pair_count,
        .logical_resident_bytes = admitted.logical_resident_bytes,
        .generation_work_units = chunk.generation_work_units};
  }();
  return evidence;
}

bool verifier(const session::HighDimensionExternalAttestation& attestation,
              session::HighDimensionAttestationVerification& out,
              void* context) noexcept {
  const auto accepted = context != nullptr && *static_cast<const bool*>(context);
  out = {.accepted = accepted,
         .authority_contract_id = UINT64_C(0xa700000000000001),
         .authority_head = UINT64_C(0xa700000000000002),
         .attestation_digest = attestation.attestation_digest};
  return accepted;
}

session::HighDimensionActivationRequest request_for(
    const migration::MigrationResult& migrated, std::uint8_t dimension,
    bool* verifier_accepts) {
  return {.migration = &migrated,
          .current_policy = &policy_for(dimension),
          .current_admission = &admission_for(dimension),
          .prior_policy = dimension == 6U ? nullptr : &policy_for(static_cast<std::uint8_t>(dimension - 1U)),
          .prior_admission = dimension == 6U ? nullptr : &admission_for(static_cast<std::uint8_t>(dimension - 1U)),
          .prior_completion = attest(migrated, dimension),
          .verify_prior_completion = verifier,
          .verifier_context = verifier_accepts,
          .actor_identity = 77U,
          .projection = {.schema_id = policy_for(dimension).projection.schema_id,
                         .hidden_axis_mask = policy_for(dimension).projection.hidden_axis_mask,
                         .route_preview_capacity = policy_for(dimension).projection.required_route_previews,
                         .disclosure_flags = policy_for(dimension).projection.disclosure_flags},
          .d6_substrate_evidence =
              dimension == 6U ? &d6_substrate_evidence() : nullptr};
}

void complete_route(session::HighDimensionSessionAuthority& authority) {
  const auto previews = authority.route_previews();
  expect(previews[0].ready && previews[1].ready &&
             previews[0].route_id != previews[1].route_id,
         "two bounded legal route previews are available");
  auto snapshot = authority.snapshot();
  expect(authority.submit({.kind = session::HighDimensionIntentKind::SelectRoute,
                           .route_id = previews[0].route_id,
                           .authority_head = snapshot.canonical_head}).status ==
             session::HighDimensionIntentStatus::Committed,
         "selected route is admitted through one authority");
  for (;;) {
    auto preview = authority.transition_preview();
    if (!preview.ready) break;
    expect(preview.energy_cost != 0U && preview.cooldown_ticks != 0U &&
               preview.risk_basis_points != 0U,
           "preview discloses energy, cooldown, and bounded risk inputs");
    auto before_commit = authority.snapshot();
    if (before_commit.runtime_scope ==
            session::HighDimensionRuntimeScope::TraversalConsequences &&
        before_commit.inherited_cooldown_until_tick > before_commit.tick) {
      expect(authority.submit({.kind = session::HighDimensionIntentKind::AdvanceToCooldown,
                               .authority_head = before_commit.canonical_head,
                               .target_tick = before_commit.inherited_cooldown_until_tick}).status ==
                 session::HighDimensionIntentStatus::Committed,
             "canonical wait reaches the exact traversal cooldown deadline");
      before_commit = authority.snapshot();
      preview = authority.transition_preview();
      expect(preview.ready && preview.authority_head == before_commit.canonical_head,
             "cooldown advance reissues the same transition at the new authority head");
    }
    const auto energy_before = before_commit.inherited_energy;
    expect(authority.submit({.kind = session::HighDimensionIntentKind::CommitTransition,
                             .route_id = preview.route_id,
                             .transition_id = preview.transition_id,
                             .authority_head = preview.authority_head,
                             .target_tick = authority.snapshot().tick}).status ==
               session::HighDimensionIntentStatus::Committed,
           "only the previewed sparse transition commits");
    const auto pending = authority.snapshot();
    if (pending.runtime_scope ==
        session::HighDimensionRuntimeScope::TraversalConsequences) {
      expect(pending.inherited_energy == energy_before - preview.energy_cost &&
                 pending.inherited_cooldown_until_tick ==
                     before_commit.tick + preview.cooldown_ticks,
             "D6 transition atomically spends energy and applies cooldown");
    }
    expect(authority.submit({.kind = session::HighDimensionIntentKind::SettleTransition,
                             .route_id = pending.selected_route_id,
                             .authority_head = pending.canonical_head,
                             .target_tick = preview.arrival_tick}).status ==
               session::HighDimensionIntentStatus::Committed,
           "bounded transit settles at the declared tick");
  }
}

void test_activation_failure_modes_and_d6_play() {
  const auto first = migrate(encode(d5_source()), 6U);
  bool accepts = true;
  auto request = request_for(first, 6U, &accepts);
  session::HighDimensionSessionAuthority authority{};
  auto cancelled = request;
  cancelled.cancelled = true;
  expect(session::HighDimensionSessionAuthority::cancel_before_activation(cancelled) &&
             authority.activate(cancelled) == session::HighDimensionActivationStatus::Cancelled &&
             !authority.active(),
         "cancellation is pure and retry leaves no reservation");
  auto no_verifier = request;
  no_verifier.verify_prior_completion = nullptr;
  expect(authority.activate(no_verifier) ==
             session::HighDimensionActivationStatus::MissingExternalAttestationVerifier &&
             !authority.active(),
         "missing D5 completion authority fails closed");
  auto forged = request;
  ++forged.prior_completion.committed_tick;
  expect(authority.activate(forged) ==
             session::HighDimensionActivationStatus::InvalidExternalAttestation &&
             !authority.active(),
         "forged prior attestation cannot activate D6");
  auto erased_ledger_binding = request;
  erased_ledger_binding.prior_completion
      .predecessor_completion_provenance_digest = 0U;
  erased_ledger_binding.prior_completion.attestation_digest =
      session::compute_high_dimension_external_attestation_digest(
          erased_ledger_binding.prior_completion);
  expect(authority.activate(erased_ledger_binding) ==
             session::HighDimensionActivationStatus::InvalidExternalAttestation &&
             !authority.active(),
         "zero D5 completion-ledger binding is rejected even after rehashing");
  auto forged_chain = first;
  ++forged_chain.receipt.policy_evidence_head;
  auto forged_chain_request = request_for(forged_chain, 6U, &accepts);
  expect(authority.activate(forged_chain_request) ==
             session::HighDimensionActivationStatus::InvalidMigration &&
             !authority.active(),
         "forged migration receipt chain cannot publish partial activation state");
  auto forged_substrate = d6_substrate_evidence();
  ++forged_substrate.manifest_digest;
  auto forged_substrate_request = request;
  forged_substrate_request.d6_substrate_evidence = &forged_substrate;
  expect(authority.activate(forged_substrate_request) ==
             session::HighDimensionActivationStatus::InvalidSubstrateEvidence &&
             !authority.active(),
         "forged D6 substrate evidence cannot publish partial activation state");
  expect(authority.activate(request) == session::HighDimensionActivationStatus::Activated && authority.active(),
         "verified D5 handoff atomically activates D6 wrapper state");

  auto low_source = d5_source();
  low_source.records[0].resource_quantity = 1U;
  const auto low_migration = migrate(encode(low_source), 6U);
  auto low_energy_request = request_for(low_migration, 6U, &accepts);
  low_energy_request.prior_completion.actor_energy = 1U;
  low_energy_request.prior_completion.attestation_digest =
      session::compute_high_dimension_external_attestation_digest(
          low_energy_request.prior_completion);
  session::HighDimensionSessionAuthority low_energy{};
  expect(low_energy.activate(low_energy_request) ==
             session::HighDimensionActivationStatus::Activated,
         "independently attested low-energy D6 fixture activates");
  const auto low_routes = low_energy.route_previews();
  auto low_snapshot = low_energy.snapshot();
  expect(low_energy.submit({.kind = session::HighDimensionIntentKind::SelectRoute,
                            .route_id = low_routes[0].route_id,
                            .authority_head = low_snapshot.canonical_head}).status ==
             session::HighDimensionIntentStatus::Committed,
         "low-energy fixture selects a lawful route");
  low_snapshot = low_energy.snapshot();
  const auto selected_low_head = low_snapshot.canonical_head;
  expect(low_energy.submit({.kind = session::HighDimensionIntentKind::CommitTransition,
                            .route_id = low_routes[0].route_id,
                            .transition_id = low_energy.transition_preview().transition_id,
                            .authority_head = selected_low_head,
                            .target_tick = low_snapshot.tick}).status ==
             session::HighDimensionIntentStatus::CooldownActive &&
             low_energy.snapshot().canonical_head == selected_low_head,
         "active inherited cooldown rejects a transition without mutation");
  expect(low_energy.submit({.kind = session::HighDimensionIntentKind::AdvanceToCooldown,
                            .authority_head = selected_low_head,
                            .target_tick = low_snapshot.inherited_cooldown_until_tick + 1U}).status ==
             session::HighDimensionIntentStatus::IllegalAdvance &&
             low_energy.snapshot().canonical_head == selected_low_head,
         "cooldown advance rejects any tick except the exact deadline");
  expect(low_energy.submit({.kind = session::HighDimensionIntentKind::AdvanceToCooldown,
                            .authority_head = selected_low_head,
                            .target_tick = low_snapshot.inherited_cooldown_until_tick}).status ==
             session::HighDimensionIntentStatus::Committed,
         "exact cooldown advance commits");
  const auto low_ready = low_energy.snapshot();
  const auto low_preview = low_energy.transition_preview();
  expect(low_energy.submit({.kind = session::HighDimensionIntentKind::CommitTransition,
                            .route_id = low_preview.route_id,
                            .transition_id = low_preview.transition_id,
                            .authority_head = low_ready.canonical_head,
                            .target_tick = low_ready.tick}).status ==
             session::HighDimensionIntentStatus::InsufficientEnergy &&
             low_energy.snapshot().canonical_head == low_ready.canonical_head &&
             low_energy.snapshot().inherited_energy == 1U,
         "insufficient D6 energy rejects atomically after cooldown is ready");
  const auto before = authority.snapshot();
  expect(before.tick == request.prior_completion.committed_tick &&
             before.actor_identity == request.actor_identity &&
             before.predecessor_campaign_hash ==
                 request.prior_completion.predecessor_campaign_hash &&
             before.inherited_energy == request.prior_completion.actor_energy &&
             before.inherited_cooldown_until_tick ==
                 request.prior_completion.actor_cooldown_until_tick &&
             before.runtime_scope ==
                 session::HighDimensionRuntimeScope::TraversalConsequences &&
             !before.threat_resolution_operational,
         "D6 preserves campaign/tick/actor/resources and declares topology-only scope");
  expect(authority.submit({.kind = session::HighDimensionIntentKind::CommitTransition,
                           .route_id = 1U, .transition_id = 1U,
                           .authority_head = before.canonical_head,
                           .target_tick = before.tick}).status ==
             session::HighDimensionIntentStatus::IllegalTransition &&
             authority.snapshot().canonical_head == before.canonical_head,
         "illegal transition leaves canonical state exact");
  complete_route(authority);
  const auto finished = authority.snapshot();
  expect(finished.objective_complete &&
             (finished.used_axis_mask & (UINT16_C(1) << 5U)) != 0U &&
             finished.actor_identity == before.actor_identity &&
             finished.predecessor_campaign_hash ==
                 before.predecessor_campaign_hash &&
             finished.inherited_energy < before.inherited_energy &&
             finished.inherited_cooldown_until_tick >= finished.tick,
         "D6 completion uses x6 while canonical traversal spends energy and applies cooldown");
  session::HighDimensionSessionImage image{};
  expect(authority.export_image(image) && image.image_digest ==
             session::compute_high_dimension_session_image_digest(image) &&
             image.predecessor_campaign_hash ==
                 request.prior_completion.predecessor_campaign_hash,
         "persistence image compares the exact predecessor campaign identity");
}

void test_d7_chain_and_d12_all_axis_objective() {
  auto d6_bytes = encode(d5_source());
  const auto d6 = migrate(std::move(d6_bytes), 6U);
  const auto d7 = migrate(d6.successor_bytes, 7U);
  bool d7_accepts = true;
  auto d7_request = request_for(d7, 7U, &d7_accepts);
  d7_request.prior_completion.predecessor_completion_provenance_digest =
      UINT64_C(0xd5c0a10000000051);
  d7_request.prior_completion.attestation_digest =
      session::compute_high_dimension_external_attestation_digest(
          d7_request.prior_completion);
  session::HighDimensionSessionAuthority d7_rejected{};
  expect(d7_rejected.activate(d7_request) ==
             session::HighDimensionActivationStatus::InvalidExternalAttestation &&
             !d7_rejected.active(),
         "D7 rejects a rehashed nonzero D5 completion field");

  auto admitted_d7_request = request_for(d7, 7U, &d7_accepts);
  session::HighDimensionSessionAuthority d7_route_owner{};
  expect(d7_route_owner.activate(admitted_d7_request) ==
             session::HighDimensionActivationStatus::Activated,
         "valid D6 completion evidence activates the source-local D7 owner");
  const auto d7_routes = d7_route_owner.route_previews();
  const auto d7_start = d7_route_owner.snapshot();
  expect(d7_route_owner.submit(
             {.kind = session::HighDimensionIntentKind::SelectRoute,
              .route_id = d7_routes[0].route_id,
              .authority_head = d7_start.canonical_head}).status ==
             session::HighDimensionIntentStatus::Committed,
         "D7 selects an initial bounded route");
  const auto first_d7_transition = d7_route_owner.transition_preview();
  expect(first_d7_transition.ready && first_d7_transition.cutset_id != 0U,
         "D7 transition preview discloses its canonical cutset identity");
  const auto selected_d7 = d7_route_owner.snapshot();
  expect(d7_route_owner.submit(
             {.kind = session::HighDimensionIntentKind::SelectRoute,
              .route_id = d7_routes[1].route_id,
              .authority_head = selected_d7.canonical_head}).status ==
             session::HighDimensionIntentStatus::Committed &&
             d7_route_owner.snapshot().selected_route_id ==
                 d7_routes[1].route_id,
         "D7 alone permits bounded same-node route reselection for cutset rerouting");
  const auto reselected_d7 = d7_route_owner.snapshot();
  expect(d7_route_owner.submit(
             {.kind = session::HighDimensionIntentKind::SelectRoute,
              .route_id = d7_routes[0].route_id,
              .authority_head = reselected_d7.canonical_head,
              .target_tick = 1U}).status ==
             session::HighDimensionIntentStatus::IllegalRoute &&
             d7_route_owner.snapshot().canonical_head ==
                 reselected_d7.canonical_head,
         "malformed D7 reselection remains copy-commit atomic");

  auto bytes = encode(d5_source());
  migration::MigrationResult latest{};
  for (std::uint8_t dimension = 6U; dimension <= 12U; ++dimension) {
    latest = migrate(std::move(bytes), dimension);
    bytes = latest.successor_bytes;
  }
  bool accepts = true;
  auto request = request_for(latest, 12U, &accepts);
  session::HighDimensionSessionAuthority d12{};
  expect(d12.activate(request) == session::HighDimensionActivationStatus::Activated,
         "sequential SAV-004 chain and exact D11 policy heads activate D12");
  complete_route(d12);
  const auto snapshot = d12.snapshot();
  expect(snapshot.objective_complete &&
             (snapshot.used_axis_mask & (UINT16_C(1) << 11U)) != 0U &&
             policy_for(12U).added_axis.required_route_axis_mask ==
                 static_cast<std::uint16_t>((UINT16_C(1) << 12U) - 1U),
         "D12 route uses axis 12 while the admitted route family retains the all-axis requirement");
  accepts = false;
  session::HighDimensionSessionAuthority rejected{};
  expect(rejected.activate(request) ==
             session::HighDimensionActivationStatus::ExternalAttestationRejected &&
             !rejected.active(),
         "external verifier rejection preserves fail-closed campaign boundary");
}

} // namespace

int main() {
  test_activation_failure_modes_and_d6_play();
  test_d7_chain_and_d12_all_axis_objective();
  if (failures != 0) {
    std::cerr << failures << " high-dimension session assertions failed\n";
    return 1;
  }
  std::cout << "high-dimension session authority checks passed\n";
  return 0;
}
