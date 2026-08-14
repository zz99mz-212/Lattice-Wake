#include "sim/progression/d7/v1/d7_campaign_state_v1.hpp"

#include <algorithm>
#include <limits>
#include <new>

#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"

namespace latticewake::sim::progression::d7::v1 {
namespace {

namespace migration = persistence::migrations::high_dimensions;
namespace high = universe::progression::high_dimensions;
namespace production = universe::progression::production::v1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kCampaignDomain = UINT64_C(0x443743414d503031); // D7CAMP01
constexpr std::uint64_t kAuthorityContract = UINT64_C(0x4437505452555354); // D7PTRUST

void hash_u8(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value; hash *= kFnvPrime;
}
void hash_u32(std::uint64_t& hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_u64(std::uint64_t& hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_bytes(std::uint64_t& hash, const std::array<std::byte, 32U>& bytes) noexcept {
  for (const auto value : bytes) hash_u8(hash, static_cast<std::uint8_t>(value));
}
void hash_intent(std::uint64_t& hash, const D7IntentV1& value) noexcept {
  hash_u8(hash, static_cast<std::uint8_t>(value.kind));
  hash_u64(hash, value.route_id); hash_u64(hash, value.transition_id);
  hash_u64(hash, value.authority_head); hash_u64(hash, value.target_tick);
}

[[nodiscard]] bool same_session(
    const high_dimensions::HighDimensionSessionImage& left,
    const high_dimensions::HighDimensionSessionImage& right) noexcept {
  return left.version == right.version && left.active == right.active &&
         left.objective_complete == right.objective_complete &&
         left.dimension == right.dimension && left.policy_digest == right.policy_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.external_authority_contract_id == right.external_authority_contract_id &&
         left.external_authority_head == right.external_authority_head &&
         left.external_attestation_digest == right.external_attestation_digest &&
         left.substrate_manifest_digest == right.substrate_manifest_digest &&
         left.substrate_chunk_digest == right.substrate_chunk_digest &&
         left.substrate_evidence_head == right.substrate_evidence_head &&
         left.tick == right.tick && left.canonical_head == right.canonical_head &&
         left.actor_identity == right.actor_identity &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.runtime_scope == right.runtime_scope &&
         left.inherited_energy == right.inherited_energy &&
         left.inherited_cooldown_until_tick == right.inherited_cooldown_until_tick &&
         left.threat_resolution_operational == right.threat_resolution_operational &&
         left.node_id == right.node_id && left.axes == right.axes &&
         left.used_axis_mask == right.used_axis_mask &&
         left.selected_route_id == right.selected_route_id &&
         left.next_route_step == right.next_route_step &&
         left.transit_pending == right.transit_pending &&
         left.pending_transition_id == right.pending_transition_id &&
         left.arrival_tick == right.arrival_tick && left.image_digest == right.image_digest;
}

[[nodiscard]] bool verifier(
    const high_dimensions::HighDimensionExternalAttestation& attestation,
    high_dimensions::HighDimensionAttestationVerification& output,
    void* context) noexcept {
  const auto* expected = static_cast<const D7ProgressionProposalV1*>(context);
  if (expected == nullptr ||
      attestation.attestation_digest !=
          expected->predecessor_attestation.attestation_digest ||
      attestation.attestation_digest == 0U)
    return false;
  output = {.accepted = true,
            .authority_contract_id = kAuthorityContract,
            .authority_head = expected->proposal_digest,
            .attestation_digest = attestation.attestation_digest};
  return true;
}

[[nodiscard]] bool proposal_matches_bundle(
    const D7ProgressionBundleV1& bundle,
    const D7ProductionPolicyV1& production_policy) {
  const auto& proposal = bundle.proposal;
  if (!bundle.admission.matches(proposal, bundle.predecessor_d6_wire) ||
      proposal.version != kD7ProgressionProposalVersionV1 ||
      proposal.predecessor_dimension != 6U ||
      proposal.successor_dimension != 7U || proposal.actor_identity == 0U ||
      proposal.predecessor_d6_canonical_hash == 0U ||
      proposal.predecessor_d6_session_image_digest == 0U ||
      proposal.proposal_digest == 0U ||
      proposal.proposal_digest != compute_d7_progression_proposal_digest_v1(proposal) ||
      proposal.successor_policy_digest != production_policy.admission.policy_digest ||
      proposal.successor_policy_evidence_head != production_policy.admission.evidence_head ||
      proposal.successor_schema_digest != production_policy.policy.successor_schema.schema_digest ||
      proposal.successor_start_node_id != production_policy.policy.start_node_id ||
      proposal.successor_objective_node_id != production_policy.policy.objective_node_id ||
      proposal.cutsets != production_policy.cutsets ||
      proposal.substrate.dimension != 7U ||
      proposal.substrate.successor_schema_digest !=
          production_policy.policy.successor_schema.schema_digest ||
      proposal.substrate.policy_digest != production_policy.admission.policy_digest ||
      proposal.substrate.policy_evidence_head !=
          production_policy.admission.evidence_head ||
      proposal.substrate.manifest_digest != production_policy.substrate.manifest_digest ||
      proposal.substrate.generator_identity !=
          production_policy.substrate.generator_identity ||
      proposal.substrate.generator_version !=
          production_policy.substrate.generator_version ||
      proposal.substrate.generation_key_digest == 0U ||
      proposal.substrate.chunk_digest == 0U ||
      proposal.substrate.chunk_evidence_head == 0U ||
      proposal.substrate.logical_resident_bytes == 0U ||
      proposal.migration != bundle.migration.receipt ||
      bundle.predecessor_d6_wire.empty() ||
      bundle.predecessor_d6_wire.size() >
          persistence::d6::v1::kMaximumD6PersistenceWireBytes ||
      persistence::d6::v1::compute_d6_persistence_payload_sha256_v1(
          bundle.predecessor_d6_wire) != proposal.predecessor_d6_wire_sha256 ||
      bundle.migration.original_bytes.empty() ||
      bundle.migration.successor_bytes.empty() ||
      bundle.migration.original_bytes.size() >
          migration::kMaximumHighDimensionMigrationBytes ||
      bundle.migration.successor_bytes.size() >
          migration::kMaximumHighDimensionMigrationBytes ||
      bundle.migration.receipt.source_digest !=
          migration::document_digest(bundle.migration.original_bytes) ||
      bundle.migration.receipt.destination_digest !=
          migration::document_digest(bundle.migration.successor_bytes) ||
      proposal.predecessor_attestation.attestation_digest == 0U ||
      proposal.predecessor_attestation.attestation_digest !=
          high_dimensions::compute_high_dimension_external_attestation_digest(
              proposal.predecessor_attestation))
    return false;
  D7PredecessorD6IdentityV1 predecessor{};
  if (!admit_d7_predecessor_d6_wire_v1(bundle.predecessor_d6_wire,
                                       proposal, predecessor))
    return false;
  migration::SessionDocument source{};
  migration::SessionDocument successor{};
  if (migration::decode_document(bundle.migration.original_bytes, source) !=
             migration::MigrationError::None ||
      migration::decode_document(bundle.migration.successor_bytes, successor) !=
             migration::MigrationError::None)
    return false;
  const migration::SessionRecord* source_actor = nullptr;
  for (const auto& record : source.records)
    if (record.kind == migration::SessionRecordKind::Actor &&
        record.identity == proposal.actor_identity) source_actor = &record;
  return source_actor != nullptr && source_actor->axes == predecessor.axes &&
         source_actor->state_identity == predecessor.node_id &&
         source_actor->causal_head == predecessor.session_head &&
         source_actor->resource_quantity == predecessor.inherited_energy &&
         proposal.predecessor_attestation.committed_tick == predecessor.tick &&
         proposal.predecessor_attestation.prior_session_head ==
             predecessor.session_head &&
         proposal.predecessor_attestation.actor_node_id == predecessor.node_id &&
         proposal.predecessor_attestation.actor_state_head ==
             predecessor.session_head &&
         proposal.predecessor_attestation.actor_energy ==
             predecessor.inherited_energy &&
         proposal.predecessor_attestation.actor_cooldown_until_tick ==
             predecessor.inherited_cooldown_until_tick &&
         successor.receipt == bundle.migration.receipt &&
         migration::validate_document_against_policy(
             successor, production_policy.policy,
             production_policy.admission) == migration::MigrationError::None;
}

[[nodiscard]] D7IntentStatusV1 map_rejection(
    high_dimensions::HighDimensionIntentStatus status) noexcept {
  switch (status) {
    case high_dimensions::HighDimensionIntentStatus::ObjectiveComplete:
      return D7IntentStatusV1::ObjectiveComplete;
    case high_dimensions::HighDimensionIntentStatus::StaleAuthority:
      return D7IntentStatusV1::StaleAuthority;
    case high_dimensions::HighDimensionIntentStatus::IllegalRoute:
      return D7IntentStatusV1::IllegalRoute;
    case high_dimensions::HighDimensionIntentStatus::IllegalTransition:
      return D7IntentStatusV1::IllegalTransition;
    case high_dimensions::HighDimensionIntentStatus::TransitNotDue:
      return D7IntentStatusV1::TransitNotDue;
    case high_dimensions::HighDimensionIntentStatus::IllegalTransit:
      return D7IntentStatusV1::IllegalTransit;
    default:
      return D7IntentStatusV1::InternalFailure;
  }
}

}  // namespace

D7CampaignSnapshotV1 D7CampaignStateV1::snapshot() const noexcept {
  if (!active_) return {};
  auto topology = authority_.snapshot();
  // D7 callers pin the campaign head, which includes cutset state, rather than
  // bypassing it with the contained static-topology head.
  topology.canonical_head = canonical_hash_;
  return {.active = true, .canonical_hash = canonical_hash_,
          .predecessor_d6_canonical_hash = predecessor_d6_canonical_hash_,
          .topology = topology, .cutsets = cutsets_,
          .transcript_entry_count = transcript_count_};
}

const high::HighDimensionTransition* D7CampaignStateV1::policy_transition(
    std::uint64_t id) const noexcept {
  if (!production_) return nullptr;
  for (std::size_t index = 0U; index < production_->policy.transition_count; ++index)
    if (production_->policy.transitions[index].id == id)
      return &production_->policy.transitions[index];
  return nullptr;
}

std::array<D7RoutePreviewV1, 2U> D7CampaignStateV1::route_previews() const
    noexcept {
  std::array<D7RoutePreviewV1, 2U> result{};
  if (!active_) return result;
  const auto base = authority_.route_previews();
  const auto state = authority_.snapshot();
  for (std::size_t index = 0U; index < result.size(); ++index) {
    result[index].route = base[index];
    const auto& route_policy = production_->policy.routes[index];
    const auto step = state.next_route_step;
    const high::HighDimensionTransition* transition = nullptr;
    if (step < route_policy.step_count)
      transition = policy_transition(route_policy.transition_ids[step]);
    const bool local = transition != nullptr && transition->from_node_id == state.node_id;
    result[index].cutset_id = local ? transition->cutset_id : 0U;
    result[index].cutset_closed = local && transition->cutset_id != 0U &&
                                  transition->cutset_id == cutsets_.closed_cutset_id;
    result[index].reroute_required = cutsets_.reroute_required;
    result[index].route.authority_head = canonical_hash_;
    result[index].route.ready = result[index].route.ready && local &&
                                !result[index].cutset_closed &&
                                (!cutsets_.reroute_required ||
                                 result[index].route.route_id !=
                                     cutsets_.challenged_route_id);
  }
  return result;
}

D7TransitionPreviewV1 D7CampaignStateV1::transition_preview() const noexcept {
  if (!active_) return {};
  auto transition = authority_.transition_preview();
  if (transition.ready) transition.authority_head = canonical_hash_;
  const bool closed = transition.ready && transition.cutset_id != 0U &&
                      transition.cutset_id == cutsets_.closed_cutset_id;
  return {.transition = transition, .cutset_closed = closed,
          .reroute_required = cutsets_.reroute_required};
}

D7IntentReceiptV1 D7CampaignStateV1::reject(D7IntentStatusV1 status) const
    noexcept {
  return {.status = status, .canonical_hash = canonical_hash_,
          .committed_tick = authority_.snapshot().tick};
}

D7IntentReceiptV1 D7CampaignStateV1::submit(const D7IntentV1& intent) noexcept {
  if (!active_) return reject(D7IntentStatusV1::NotActive);
  D7CampaignStateV1 candidate = *this;
  const auto receipt = candidate.submit_in_place(intent);
  if (receipt.status == D7IntentStatusV1::Committed)
    *this = std::move(candidate);
  return receipt;
}

D7IntentReceiptV1 D7CampaignStateV1::submit_in_place(
    const D7IntentV1& intent) noexcept {
  if (!active_) return reject(D7IntentStatusV1::NotActive);
  const auto before = authority_.snapshot();
  if (before.objective_complete) return reject(D7IntentStatusV1::ObjectiveComplete);
  if (intent.authority_head != canonical_hash_)
    return reject(D7IntentStatusV1::StaleAuthority);
  if (transcript_count_ >= transcript_.size())
    return reject(D7IntentStatusV1::TranscriptCapacityExceeded);

  high_dimensions::HighDimensionIntent inner{
      .kind = intent.kind, .route_id = intent.route_id,
      .transition_id = intent.transition_id,
      .authority_head = before.canonical_head, .target_tick = intent.target_tick};
  high_dimensions::HighDimensionIntentReceipt receipt{};
  if (intent.kind == high_dimensions::HighDimensionIntentKind::SelectRoute) {
    if (intent.transition_id != 0U || intent.target_tick != 0U)
      return reject(D7IntentStatusV1::IllegalRoute);
    if (before.selected_route_id != 0U) {
      if (!cutsets_.reroute_required ||
          intent.route_id == cutsets_.challenged_route_id)
        return reject(cutsets_.reroute_required ? D7IntentStatusV1::RerouteRequired
                                                : D7IntentStatusV1::IllegalRoute);
      bool ready = false;
      for (const auto& route : route_previews())
        ready = ready || (route.route.ready && route.route.route_id == intent.route_id);
      if (!ready) return reject(D7IntentStatusV1::CutsetClosed);
    }
    receipt = authority_.submit(inner);
    if (receipt.status != high_dimensions::HighDimensionIntentStatus::Committed)
      return reject(map_rejection(receipt.status));
    if (before.selected_route_id == 0U &&
        production_->cutsets.close_first_selected_cutset) {
      const auto selected = authority_.transition_preview();
      if (!selected.ready || selected.cutset_id == 0U)
        return reject(D7IntentStatusV1::InternalFailure);
      cutsets_.epoch = 1U;
      cutsets_.closed_cutset_id = selected.cutset_id;
      cutsets_.reroute_required = true;
      cutsets_.challenged_route_id = intent.route_id;
    } else {
      cutsets_.reroute_required = false;
      ++cutsets_.reroute_count;
    }
  } else if (intent.kind ==
             high_dimensions::HighDimensionIntentKind::CommitTransition) {
    if (cutsets_.reroute_required)
      return reject(D7IntentStatusV1::RerouteRequired);
    const auto preview = authority_.transition_preview();
    if (!preview.ready || intent.route_id != preview.route_id ||
        intent.transition_id != preview.transition_id ||
        intent.target_tick != before.tick)
      return reject(D7IntentStatusV1::IllegalTransition);
    if (preview.cutset_id == 0U ||
        preview.cutset_id == cutsets_.closed_cutset_id)
      return reject(D7IntentStatusV1::CutsetClosed);
    receipt = authority_.submit(inner);
    if (receipt.status != high_dimensions::HighDimensionIntentStatus::Committed)
      return reject(map_rejection(receipt.status));
    cutsets_.pending_cutset_id = preview.cutset_id;
  } else if (intent.kind ==
             high_dimensions::HighDimensionIntentKind::SettleTransition) {
    if (!before.transit_pending || cutsets_.pending_cutset_id == 0U)
      return reject(D7IntentStatusV1::IllegalTransit);
    receipt = authority_.submit(inner);
    if (receipt.status != high_dimensions::HighDimensionIntentStatus::Committed)
      return reject(map_rejection(receipt.status));
    if (production_->cutsets.close_traversed_cutset_on_settle) {
      cutsets_.closed_cutset_id = cutsets_.pending_cutset_id;
      if (cutsets_.epoch == std::numeric_limits<std::uint64_t>::max())
        return reject(D7IntentStatusV1::InternalFailure);
      ++cutsets_.epoch;
    }
    cutsets_.pending_cutset_id = 0U;
  } else {
    return reject(D7IntentStatusV1::IllegalTransition);
  }

  transcript_[transcript_count_].intent = intent;
  ++transcript_count_;
  canonical_hash_ = compute_hash();
  if (canonical_hash_ == 0U) return reject(D7IntentStatusV1::InternalFailure);
  transcript_[transcript_count_ - 1U].canonical_hash = canonical_hash_;
  return {.status = D7IntentStatusV1::Committed,
          .canonical_hash = canonical_hash_,
          .committed_tick = authority_.snapshot().tick};
}

std::uint64_t D7CampaignStateV1::compute_hash() const noexcept {
  high_dimensions::HighDimensionSessionImage session{};
  if (!active_ || !authority_.export_image(session) || session.image_digest == 0U)
    return 0U;
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, kCampaignDomain); hash_u32(hash, kD7CampaignStateVersionV1);
  hash_u64(hash, predecessor_d6_canonical_hash_);
  hash_bytes(hash, predecessor_d6_wire_sha256_);
  hash_u64(hash, proposal_.proposal_digest); hash_u64(hash, session.image_digest);
  hash_u32(hash, cutsets_.version); hash_u64(hash, cutsets_.epoch);
  hash_u8(hash, cutsets_.closed_cutset_id); hash_u8(hash, cutsets_.pending_cutset_id);
  hash_u8(hash, cutsets_.reroute_required ? 1U : 0U);
  hash_u8(hash, cutsets_.reroute_count); hash_u64(hash, cutsets_.challenged_route_id);
  hash_u32(hash, transcript_count_);
  for (std::size_t index = 0U; index < transcript_count_; ++index)
    hash_intent(hash, transcript_[index].intent);
  return hash == 0U ? 1U : hash;
}

D7CutoverStatusV1 D7CampaignStateV1::cut_over(
    const D7ProgressionBundleV1& bundle,
    bool cancellation_requested) noexcept {
  if (active_) return D7CutoverStatusV1::AlreadyActive;
  if (cancellation_requested) return D7CutoverStatusV1::Cancelled;
  try {
    D7ProductionPolicyV1 production_policy{};
    if (build_d7_production_policy_v1(production_policy) !=
            D7ProductionPolicyStatusV1::Valid ||
        !proposal_matches_bundle(bundle, production_policy))
      return D7CutoverStatusV1::InvalidProposal;
    auto material = std::make_shared<D7CampaignPersistenceMaterialV1>();
    auto frozen_policy = std::make_shared<D7ProductionPolicyV1>(production_policy);
    material->predecessor_d6_wire = bundle.predecessor_d6_wire;
    material->migration = bundle.migration;
    if (cancellation_requested) return D7CutoverStatusV1::Cancelled;

    D7CampaignStateV1 candidate{};
    const auto& proposal = bundle.proposal;
    const auto d6 = production::make_d6_production_policy_v1();
    high_dimensions::HighDimensionActivationRequest request{
        .migration = &material->migration,
        .current_policy = &production_policy.policy,
        .current_admission = &production_policy.admission,
        .prior_policy = &d6.policy,
        .prior_admission = &d6.admission,
        .prior_completion = proposal.predecessor_attestation,
        .verify_prior_completion = verifier,
        .verifier_context = const_cast<D7ProgressionProposalV1*>(&proposal),
        .actor_identity = proposal.actor_identity,
        .projection = {.schema_id = production_policy.policy.projection.schema_id,
                       .hidden_axis_mask = production_policy.policy.projection.hidden_axis_mask,
                       .route_preview_capacity = 2U,
                       .disclosure_flags = production_policy.policy.projection.disclosure_flags},
        .d6_substrate_evidence = &proposal.substrate};
    if (candidate.authority_.activate(request) !=
        high_dimensions::HighDimensionActivationStatus::Activated)
      return D7CutoverStatusV1::ActivationRejected;
    candidate.active_ = true;
    candidate.predecessor_d6_canonical_hash_ =
        proposal.predecessor_d6_canonical_hash;
    candidate.predecessor_d6_wire_sha256_ = proposal.predecessor_d6_wire_sha256;
    candidate.proposal_ = proposal;
    candidate.production_ = std::move(frozen_policy);
    candidate.material_ = std::move(material);
    candidate.canonical_hash_ = candidate.compute_hash();
    if (candidate.canonical_hash_ == 0U)
      return D7CutoverStatusV1::ActivationRejected;
    *this = std::move(candidate);
    return D7CutoverStatusV1::CutOver;
  } catch (const std::bad_alloc&) {
    return D7CutoverStatusV1::AllocationFailure;
  } catch (...) {
    return D7CutoverStatusV1::InvalidMigration;
  }
}

bool D7CampaignStateV1::export_persistence_image(
    D7CampaignPersistenceImageV1& output) const noexcept {
  if (!active_ || !material_ || canonical_hash_ == 0U ||
      transcript_count_ > transcript_.size()) return false;
  high_dimensions::HighDimensionSessionImage session{};
  if (!authority_.export_image(session)) return false;
  D7CampaignPersistenceImageV1 candidate{};
  candidate.predecessor_d6_canonical_hash = predecessor_d6_canonical_hash_;
  candidate.predecessor_d6_session_image_digest =
      proposal_.predecessor_d6_session_image_digest;
  candidate.predecessor_d6_proposal_digest =
      proposal_.predecessor_d6_proposal_digest;
  candidate.predecessor_d6_migration = proposal_.predecessor_d6_migration;
  candidate.predecessor_d6_wire_sha256 = predecessor_d6_wire_sha256_;
  candidate.proposal_digest = proposal_.proposal_digest;
  candidate.migration = material_->migration.receipt;
  candidate.session = session;
  candidate.cutsets = cutsets_;
  candidate.transcript.entry_count = transcript_count_;
  candidate.transcript.entries = transcript_;
  candidate.transcript.final_canonical_hash = canonical_hash_;
  candidate.canonical_hash = canonical_hash_;
  output = candidate;
  return true;
}

bool D7CampaignStateV1::export_persistence_material(
    std::shared_ptr<const D7CampaignPersistenceMaterialV1>& output) const
    noexcept {
  if (!active_ || !material_ || material_->predecessor_d6_wire.empty() ||
      material_->migration.receipt != proposal_.migration)
    return false;
  output = material_;
  return true;
}

D7ImportStatusV1 D7CampaignStateV1::import_persistence_image(
    const D7ProgressionBundleV1& bundle,
    const D7CampaignPersistenceImageV1& image,
    bool cancellation_requested) noexcept {
  if (cancellation_requested) return D7ImportStatusV1::Cancelled;
  if (image.version != kD7CampaignPersistenceImageVersionV1)
    return D7ImportStatusV1::UnsupportedVersion;
  if (image.transcript.version != kD7CampaignStateVersionV1 ||
      image.transcript.entry_count > image.transcript.entries.size() ||
      image.cutsets.version != kD7CutsetPolicyVersionV1 ||
      image.cutsets.closed_cutset_id > 2U ||
      image.cutsets.pending_cutset_id > 2U || image.cutsets.reroute_count > 1U ||
      image.canonical_hash == 0U ||
      image.transcript.final_canonical_hash != image.canonical_hash ||
      image.predecessor_d6_canonical_hash !=
          bundle.proposal.predecessor_d6_canonical_hash ||
      image.predecessor_d6_session_image_digest !=
          bundle.proposal.predecessor_d6_session_image_digest ||
      image.predecessor_d6_proposal_digest !=
          bundle.proposal.predecessor_d6_proposal_digest ||
      image.predecessor_d6_migration !=
          bundle.proposal.predecessor_d6_migration ||
      image.predecessor_d6_wire_sha256 !=
          bundle.proposal.predecessor_d6_wire_sha256 ||
      image.proposal_digest != bundle.proposal.proposal_digest ||
      image.migration != bundle.migration.receipt)
    return D7ImportStatusV1::InvalidImage;
  for (std::size_t index = 0U; index < image.transcript.entries.size(); ++index) {
    const auto& entry = image.transcript.entries[index];
    if (index < image.transcript.entry_count) {
      if (entry.canonical_hash == 0U ||
          entry.intent.kind >
              high_dimensions::HighDimensionIntentKind::SettleTransition)
        return D7ImportStatusV1::InvalidImage;
    } else if (entry.intent != D7IntentV1{} || entry.canonical_hash != 0U) {
      return D7ImportStatusV1::InvalidImage;
    }
  }
  D7CampaignStateV1 candidate{};
  const auto activated = candidate.cut_over(bundle, false);
  if (activated != D7CutoverStatusV1::CutOver)
    return D7ImportStatusV1::ActivationRejected;
  for (std::size_t index = 0U; index < image.transcript.entry_count; ++index) {
    if (cancellation_requested) return D7ImportStatusV1::Cancelled;
    const auto receipt = candidate.submit(image.transcript.entries[index].intent);
    if (receipt.status != D7IntentStatusV1::Committed ||
        receipt.canonical_hash != image.transcript.entries[index].canonical_hash)
      return D7ImportStatusV1::TranscriptRejected;
  }
  D7CampaignPersistenceImageV1 rebuilt{};
  if (!candidate.export_persistence_image(rebuilt) ||
      rebuilt.predecessor_d6_canonical_hash != image.predecessor_d6_canonical_hash ||
      rebuilt.predecessor_d6_session_image_digest !=
          image.predecessor_d6_session_image_digest ||
      rebuilt.predecessor_d6_proposal_digest !=
          image.predecessor_d6_proposal_digest ||
      rebuilt.predecessor_d6_migration != image.predecessor_d6_migration ||
      rebuilt.predecessor_d6_wire_sha256 != image.predecessor_d6_wire_sha256 ||
      rebuilt.proposal_digest != image.proposal_digest ||
      rebuilt.migration != image.migration || !same_session(rebuilt.session, image.session) ||
      rebuilt.cutsets != image.cutsets ||
      rebuilt.transcript.entry_count != image.transcript.entry_count ||
      rebuilt.canonical_hash != image.canonical_hash)
    return D7ImportStatusV1::HashMismatch;
  for (std::size_t index = 0U; index < image.transcript.entries.size(); ++index)
    if (rebuilt.transcript.entries[index].intent !=
            image.transcript.entries[index].intent ||
        rebuilt.transcript.entries[index].canonical_hash !=
            image.transcript.entries[index].canonical_hash)
      return D7ImportStatusV1::HashMismatch;
  *this = std::move(candidate);
  return D7ImportStatusV1::Imported;
}

}  // namespace latticewake::sim::progression::d7::v1
