#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"

#include <limits>
#include <span>

namespace latticewake::sim::progression::high_dimensions {
namespace {

namespace migration = persistence::migrations::high_dimensions;
namespace policy_ns = universe::progression::high_dimensions;
namespace substrate = universe::worldgen::high_dimensions::v1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void hash_byte(std::uint64_t& value, std::uint8_t byte) noexcept {
  value ^= byte;
  value *= kFnvPrime;
}
void hash_u8(std::uint64_t& value, std::uint8_t field) noexcept {
  hash_byte(value, field);
}
void hash_u16(std::uint64_t& value, std::uint16_t field) noexcept {
  hash_byte(value, static_cast<std::uint8_t>(field));
  hash_byte(value, static_cast<std::uint8_t>(field >> 8U));
}
void hash_u32(std::uint64_t& value, std::uint32_t field) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U)
    hash_byte(value, static_cast<std::uint8_t>(field >> shift));
}
void hash_u64(std::uint64_t& value, std::uint64_t field) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    hash_byte(value, static_cast<std::uint8_t>(field >> shift));
}
void hash_i64(std::uint64_t& value, std::int64_t field) noexcept {
  hash_u64(value, static_cast<std::uint64_t>(field));
}
void hash_heads(std::uint64_t& value, const migration::ContractHeads& heads) noexcept {
  hash_u64(value, heads.universe_head);
  hash_u64(value, heads.topology_head);
  hash_u64(value, heads.law_head);
  hash_u64(value, heads.content_head);
}
[[nodiscard]] constexpr migration::ContractHeads as_heads(
    const policy_ns::HighDimensionAuthorityHeads& heads) noexcept {
  return {.universe_head = heads.universe_head,
          .topology_head = heads.topology_head,
          .law_head = heads.law_head,
          .content_head = heads.content_head};
}
[[nodiscard]] constexpr bool nonzero_heads(
    const migration::ContractHeads& heads) noexcept {
  return heads.universe_head != 0U && heads.topology_head != 0U &&
         heads.law_head != 0U && heads.content_head != 0U;
}
[[nodiscard]] bool projection_matches(
    const HighDimensionProjectionAcceptance& presentation,
    const policy_ns::HighDimensionPolicy& policy) noexcept {
  const auto& required = policy.projection;
  return presentation.version == kHighDimensionProjectionAcceptanceVersion &&
         presentation.schema_id == required.schema_id &&
         (presentation.hidden_axis_mask & required.hidden_axis_mask) ==
             required.hidden_axis_mask &&
         presentation.route_preview_capacity >=
             required.required_route_previews &&
         (presentation.disclosure_flags & required.disclosure_flags) ==
             required.disclosure_flags;
}
[[nodiscard]] bool attestation_shape_matches(
    const HighDimensionExternalAttestation& attestation,
    const migration::SessionDocument& source,
    std::span<const std::byte> source_bytes,
    const policy_ns::HighDimensionPolicy& current,
    const policy_ns::HighDimensionPolicy* prior,
    const policy_ns::HighDimensionAdmission* prior_admission) noexcept {
  if (attestation.version != kHighDimensionExternalAttestationVersion ||
      attestation.attestation_digest == 0U ||
      attestation.attestation_digest !=
          compute_high_dimension_external_attestation_digest(attestation) ||
      attestation.predecessor_dimension !=
          current.predecessor_schema.dimension ||
      attestation.predecessor_schema_digest !=
          source.contract.coordinate_schema.schema_digest ||
      attestation.predecessor_heads != source.contract.heads ||
      !nonzero_heads(attestation.predecessor_heads) ||
      attestation.source_document_digest != migration::document_digest(source_bytes) ||
      attestation.completion_event_identity == 0U ||
      attestation.completion_event_version == 0U ||
      attestation.committed_tick == 0U ||
      attestation.prior_session_head == 0U ||
      attestation.actor_identity == 0U ||
      attestation.actor_node_id == 0U ||
      attestation.actor_state_head == 0U) {
    return false;
  }
  if (current.predecessor_schema.dimension == 5U) {
    // D6 is admissible only from the specific native-issued D5 completion
    // ledger.  The verifier owns cold replay/authentication, while this
    // schema rejects the older, under-bound V2 attestation before callbacks.
    return prior == nullptr && prior_admission == nullptr &&
           attestation.prior_policy_digest == 0U &&
           attestation.prior_policy_evidence_head == 0U &&
           attestation.predecessor_completion_provenance_digest != 0U &&
           attestation.predecessor_completion_issuance_sequence != 0U &&
           attestation.predecessor_campaign_version != 0U &&
           attestation.predecessor_campaign_hash != 0U &&
           attestation.predecessor_d5_image_digest != 0U;
  }
  // D7-D12 attestors bind their own predecessor policy/event identities; a
  // D5 ledger claim is not transferable across those boundaries.
  if (attestation.predecessor_completion_provenance_digest != 0U ||
      attestation.predecessor_completion_issuance_sequence != 0U ||
      attestation.predecessor_campaign_version != 0U ||
      attestation.predecessor_campaign_hash != 0U ||
      attestation.predecessor_d5_image_digest != 0U)
    return false;
  if (prior == nullptr || prior_admission == nullptr ||
      !policy_ns::high_dimension_admission_matches(*prior_admission, *prior) ||
      source.contract.coordinate_schema != prior->successor_schema ||
      source.contract.heads != as_heads(prior->heads) ||
      source.receipt.policy_digest != prior_admission->policy_digest ||
      source.receipt.policy_evidence_head != prior_admission->evidence_head ||
      attestation.prior_policy_digest != prior_admission->policy_digest ||
      attestation.prior_policy_evidence_head != prior_admission->evidence_head ||
      attestation.completion_event_identity != prior->completion_event_identity ||
      attestation.completion_event_version != prior->completion_event_version) {
    return false;
  }
  return true;
}

[[nodiscard]] bool migration_matches(
    const migration::MigrationResult& result,
    const policy_ns::HighDimensionPolicy& current,
    const policy_ns::HighDimensionAdmission& admission,
    migration::SessionDocument& source,
    migration::SessionDocument& successor) noexcept {
  if (result.original_bytes.empty() || result.successor_bytes.empty() ||
      result.receipt.destination_digest == 0U ||
      migration::decode_document(result.original_bytes, source) !=
          migration::MigrationError::None ||
      migration::decode_document(result.successor_bytes, successor) !=
          migration::MigrationError::None ||
      successor.receipt != result.receipt ||
      result.receipt.source_digest !=
          migration::document_digest(result.original_bytes) ||
      result.receipt.destination_digest !=
          migration::document_digest(result.successor_bytes) ||
      source.contract.coordinate_schema != current.predecessor_schema ||
      successor.contract.coordinate_schema != current.successor_schema ||
      result.receipt.predecessor_heads != source.contract.heads ||
      result.receipt.successor_heads != successor.contract.heads ||
      result.receipt.predecessor_dimension != current.predecessor_schema.dimension ||
      result.receipt.successor_dimension != current.successor_schema.dimension ||
      migration::validate_document_against_policy(successor, current, admission) !=
          migration::MigrationError::None) {
    return false;
  }
  return true;
}

[[nodiscard]] const migration::SessionRecord* actor_record(
    const migration::SessionDocument& document,
    const std::uint64_t identity) noexcept {
  for (const auto& record : document.records) {
    if (record.kind == migration::SessionRecordKind::Actor &&
        record.identity == identity)
      return &record;
  }
  return nullptr;
}

[[nodiscard]] bool substrate_evidence_matches(
    const HighDimensionSubstrateEvidence& evidence,
    const policy_ns::HighDimensionPolicy& policy,
    const policy_ns::HighDimensionAdmission& admission) noexcept {
  substrate::HighDimensionWorldManifestV1 manifest{};
  if (substrate::admit_world_manifest(policy, admission, manifest) !=
      substrate::SubstrateStatusV1::Valid)
    return false;
  return evidence.version == kHighDimensionSubstrateEvidenceVersion &&
         evidence.dimension == policy.successor_schema.dimension &&
         evidence.successor_schema_digest ==
             policy.successor_schema.schema_digest &&
         evidence.policy_digest == admission.policy_digest &&
         evidence.policy_evidence_head == admission.evidence_head &&
         evidence.manifest_digest == manifest.manifest_digest &&
         evidence.generator_identity == manifest.generator_identity &&
         evidence.generator_version == manifest.generator_version &&
         evidence.generation_key_digest != 0U &&
         evidence.chunk_digest != 0U && evidence.chunk_evidence_head != 0U &&
         evidence.reachable_node_count != 0U &&
         evidence.reachable_node_count <=
             manifest.streaming.maximum_nodes_per_transaction &&
         evidence.inverse_seam_pair_count != 0U &&
         evidence.inverse_seam_pair_count <=
             manifest.streaming.maximum_seams_per_transaction / 2U &&
         evidence.logical_resident_bytes != 0U &&
         evidence.logical_resident_bytes <=
             manifest.streaming.maximum_logical_resident_bytes &&
         evidence.generation_work_units != 0U;
}

} // namespace

std::uint64_t compute_high_dimension_external_attestation_digest(
    const HighDimensionExternalAttestation& attestation) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u32(value, attestation.version);
  hash_u8(value, attestation.predecessor_dimension);
  hash_u64(value, attestation.predecessor_schema_digest);
  hash_heads(value, attestation.predecessor_heads);
  hash_u64(value, attestation.predecessor_completion_provenance_digest);
  hash_u64(value, attestation.predecessor_completion_issuance_sequence);
  hash_u32(value, attestation.predecessor_campaign_version);
  hash_u64(value, attestation.predecessor_campaign_hash);
  hash_u64(value, attestation.predecessor_d5_image_digest);
  hash_u64(value, attestation.source_document_digest);
  hash_u64(value, attestation.prior_policy_digest);
  hash_u64(value, attestation.prior_policy_evidence_head);
  hash_u64(value, attestation.completion_event_identity);
  hash_u32(value, attestation.completion_event_version);
  hash_u64(value, attestation.committed_tick);
  hash_u64(value, attestation.prior_session_head);
  hash_u64(value, attestation.actor_identity);
  hash_u64(value, attestation.actor_class);
  hash_u64(value, attestation.actor_node_id);
  hash_u64(value, attestation.actor_state_head);
  hash_u64(value, attestation.actor_energy);
  hash_u64(value, attestation.actor_cooldown_until_tick);
  return value;
}

std::uint64_t compute_high_dimension_session_image_digest(
    const HighDimensionSessionImage& image) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u32(value, image.version);
  hash_u8(value, image.active ? 1U : 0U);
  hash_u8(value, image.objective_complete ? 1U : 0U);
  hash_u8(value, image.dimension);
  hash_u64(value, image.policy_digest);
  hash_u64(value, image.migration_destination_digest);
  hash_u64(value, image.external_authority_contract_id);
  hash_u64(value, image.external_authority_head);
  hash_u64(value, image.external_attestation_digest);
  hash_u64(value, image.substrate_manifest_digest);
  hash_u64(value, image.substrate_chunk_digest);
  hash_u64(value, image.substrate_evidence_head);
  hash_u64(value, image.tick);
  hash_u64(value, image.canonical_head);
  hash_u64(value, image.actor_identity);
  hash_u64(value, image.predecessor_campaign_hash);
  hash_u8(value, static_cast<std::uint8_t>(image.runtime_scope));
  hash_u64(value, image.inherited_energy);
  hash_u64(value, image.inherited_cooldown_until_tick);
  hash_u8(value, image.threat_resolution_operational ? 1U : 0U);
  hash_u64(value, image.node_id);
  for (const auto axis : image.axes) hash_i64(value, axis);
  hash_u16(value, image.used_axis_mask);
  hash_u64(value, image.selected_route_id);
  hash_u8(value, image.next_route_step);
  hash_u8(value, image.transit_pending ? 1U : 0U);
  hash_u64(value, image.pending_transition_id);
  hash_u64(value, image.arrival_tick);
  return value;
}

HighDimensionActivationStatus HighDimensionSessionAuthority::activate(
    const HighDimensionActivationRequest& request) noexcept {
  if (active_) return HighDimensionActivationStatus::AlreadyActive;
  if (request.cancelled) return HighDimensionActivationStatus::Cancelled;
  if (request.migration == nullptr || request.current_policy == nullptr ||
      request.current_admission == nullptr || request.actor_identity == 0U)
    return HighDimensionActivationStatus::InvalidRequest;
  const auto& current = *request.current_policy;
  const auto& admission = *request.current_admission;
  if (!policy_ns::high_dimension_admission_matches(admission, current) ||
      admission.dimension != current.successor_schema.dimension)
    return HighDimensionActivationStatus::InvalidCurrentPolicy;
  if (current.predecessor_schema.dimension > 5U &&
      (request.prior_policy == nullptr || request.prior_admission == nullptr ||
       !policy_ns::high_dimension_admission_matches(*request.prior_admission,
                                                    *request.prior_policy)))
    return HighDimensionActivationStatus::InvalidPriorPolicy;
  if (!projection_matches(request.projection, current))
    return HighDimensionActivationStatus::ProjectionUnavailable;
  migration::SessionDocument source{};
  migration::SessionDocument successor{};
  if (!migration_matches(*request.migration, current, admission, source,
                         successor))
    return HighDimensionActivationStatus::InvalidMigration;
  if (!attestation_shape_matches(request.prior_completion, source,
                                 request.migration->original_bytes, current,
                                 request.prior_policy, request.prior_admission))
    return HighDimensionActivationStatus::InvalidExternalAttestation;
  if (request.verify_prior_completion == nullptr)
    return HighDimensionActivationStatus::MissingExternalAttestationVerifier;
  const policy_ns::HighDimensionNode* start = nullptr;
  for (std::size_t index = 0; index < current.node_count; ++index) {
    if (current.nodes[index].id == current.start_node_id) {
      start = &current.nodes[index];
      break;
    }
  }
  if (start == nullptr) return HighDimensionActivationStatus::InvalidCurrentPolicy;
  const auto* source_actor = actor_record(source, request.actor_identity);
  const auto* successor_actor = actor_record(successor, request.actor_identity);
  if (source_actor == nullptr || successor_actor == nullptr ||
      request.prior_completion.actor_identity != request.actor_identity ||
      request.prior_completion.actor_class !=
          source_actor->reference_identity ||
      request.prior_completion.actor_node_id != source_actor->state_identity ||
      request.prior_completion.actor_state_head != source_actor->causal_head ||
      request.prior_completion.actor_energy != source_actor->resource_quantity ||
      successor_actor->axes != start->coordinate.axes ||
      successor_actor->edge_progress != source_actor->edge_progress ||
      successor_actor->state_identity != source_actor->state_identity ||
      successor_actor->reference_identity != source_actor->reference_identity ||
      successor_actor->causal_head != source_actor->causal_head ||
      successor_actor->resource_quantity != source_actor->resource_quantity ||
      successor_actor->lore_pin != source_actor->lore_pin ||
      successor_actor->climate_pin != source_actor->climate_pin ||
      source_actor->edge_progress.edge_id != 0U ||
      source_actor->edge_progress.units != 0U)
    return HighDimensionActivationStatus::ActorUnavailable;
  for (std::uint8_t axis = 0U;
       axis < current.predecessor_schema.dimension; ++axis) {
    if (successor_actor->axes[axis] != source_actor->axes[axis])
      return HighDimensionActivationStatus::ActorUnavailable;
  }
  const HighDimensionSubstrateEvidence* d6_substrate =
      request.d6_substrate_evidence;
  if (current.predecessor_schema.dimension == 5U &&
      (d6_substrate == nullptr ||
       !substrate_evidence_matches(*d6_substrate, current, admission)))
    return HighDimensionActivationStatus::InvalidSubstrateEvidence;
  HighDimensionAttestationVerification verification{};
  if (!request.verify_prior_completion(request.prior_completion, verification,
                                       request.verifier_context) ||
      verification.version != kHighDimensionExternalAttestationVersion ||
      !verification.accepted || verification.authority_contract_id == 0U ||
      verification.authority_head == 0U ||
      verification.attestation_digest !=
          request.prior_completion.attestation_digest)
    return HighDimensionActivationStatus::ExternalAttestationRejected;

  HighDimensionSessionAuthority candidate{};
  candidate.active_ = true;
  candidate.policy_ = current;
  candidate.migration_destination_digest_ =
      request.migration->receipt.destination_digest;
  candidate.external_authority_contract_id_ = verification.authority_contract_id;
  candidate.external_authority_head_ = verification.authority_head;
  candidate.external_attestation_digest_ = verification.attestation_digest;
  if (d6_substrate != nullptr) {
    candidate.substrate_manifest_digest_ = d6_substrate->manifest_digest;
    candidate.substrate_chunk_digest_ = d6_substrate->chunk_digest;
    candidate.substrate_evidence_head_ = d6_substrate->chunk_evidence_head;
  }
  candidate.tick_ = request.prior_completion.committed_tick;
  candidate.actor_identity_ = request.actor_identity;
  candidate.predecessor_campaign_hash_ =
      request.prior_completion.predecessor_campaign_hash;
  candidate.inherited_energy_ = request.prior_completion.actor_energy;
  candidate.inherited_cooldown_until_tick_ =
      request.prior_completion.actor_cooldown_until_tick;
  candidate.node_id_ = current.start_node_id;
  candidate.axes_ = start->coordinate.axes;
  candidate.canonical_head_ = kFnvOffset;
  hash_u64(candidate.canonical_head_, current.policy_digest);
  hash_u64(candidate.canonical_head_, candidate.migration_destination_digest_);
  hash_u64(candidate.canonical_head_, candidate.external_authority_contract_id_);
  hash_u64(candidate.canonical_head_, candidate.external_authority_head_);
  hash_u64(candidate.canonical_head_, candidate.external_attestation_digest_);
  hash_u64(candidate.canonical_head_, candidate.substrate_manifest_digest_);
  hash_u64(candidate.canonical_head_, candidate.substrate_chunk_digest_);
  hash_u64(candidate.canonical_head_, candidate.substrate_evidence_head_);
  hash_u64(candidate.canonical_head_, candidate.tick_);
  hash_u64(candidate.canonical_head_, candidate.actor_identity_);
  hash_u64(candidate.canonical_head_, candidate.predecessor_campaign_hash_);
  hash_u8(candidate.canonical_head_, static_cast<std::uint8_t>(
      current.successor_schema.dimension == 6U
          ? HighDimensionRuntimeScope::TraversalConsequences
          : HighDimensionRuntimeScope::TopologyOnly));
  hash_u64(candidate.canonical_head_, candidate.inherited_energy_);
  hash_u64(candidate.canonical_head_, candidate.inherited_cooldown_until_tick_);
  if (candidate.canonical_head_ == 0U)
    return HighDimensionActivationStatus::ArithmeticOverflow;
  *this = candidate;
  return HighDimensionActivationStatus::Activated;
}

bool HighDimensionSessionAuthority::cancel_before_activation(
    const HighDimensionActivationRequest& request) noexcept {
  // Cancellation carries no reservation: callers can retry the same immutable
  // request after their external authority resumes.
  return request.cancelled && request.migration != nullptr &&
         request.current_policy != nullptr && request.current_admission != nullptr;
}

HighDimensionSnapshot HighDimensionSessionAuthority::snapshot() const noexcept {
  return {.active = active_,
          .objective_complete = objective_complete_,
          .dimension = policy_.successor_schema.dimension,
          .tick = tick_,
          .canonical_head = canonical_head_,
          .actor_identity = actor_identity_,
          .predecessor_campaign_hash = predecessor_campaign_hash_,
          .node_id = node_id_,
          .axes = axes_,
          .used_axis_mask = used_axis_mask_,
          .selected_route_id = selected_route_id_,
          .next_route_step = next_route_step_,
          .transit_pending = transit_pending_,
          .pending_transition_id = pending_transition_id_,
          .pending_arrival_tick = arrival_tick_,
          .runtime_scope = policy_.successor_schema.dimension == 6U
                               ? HighDimensionRuntimeScope::TraversalConsequences
                               : HighDimensionRuntimeScope::TopologyOnly,
          .inherited_energy = inherited_energy_,
          .inherited_cooldown_until_tick = inherited_cooldown_until_tick_,
          .threat_resolution_operational = false};
}

std::array<HighDimensionRoutePreview, kHighDimensionSessionRoutePreviewCount>
HighDimensionSessionAuthority::route_previews() const noexcept {
  std::array<HighDimensionRoutePreview, kHighDimensionSessionRoutePreviewCount>
      result{};
  if (!active_ || objective_complete_ || transit_pending_ ||
      policy_.projection.counterplay_window_ticks >
          std::numeric_limits<std::uint64_t>::max() - tick_)
    return result;
  for (std::size_t index = 0; index < result.size(); ++index) {
    const auto& route = policy_.routes[index];
    result[index] = {.ready = route.route_id != 0U,
                     .route_id = route.route_id,
                     .authority_head = canonical_head_,
                     .policy_digest = policy_.policy_digest,
                     .projection_schema_id = policy_.projection.schema_id,
                     .metrics = route.expected_metrics,
                     .required_axis_mask = policy_.added_axis.required_route_axis_mask,
                     .expires_at_tick =
                         tick_ + policy_.projection.counterplay_window_ticks};
  }
  return result;
}

HighDimensionTransitionPreview
HighDimensionSessionAuthority::transition_preview() const noexcept {
  if (!active_ || objective_complete_ || !selected_route_id_ || transit_pending_)
    return {};
  const auto* transition = next_transition();
  if (transition == nullptr || transition->from_node_id != node_id_ ||
      transition->transit_ticks >
          std::numeric_limits<std::uint64_t>::max() - tick_)
    return {};
  return {.ready = true,
          .route_id = selected_route_id_,
          .transition_id = transition->id,
          .authority_head = canonical_head_,
          .from_node_id = transition->from_node_id,
          .to_node_id = transition->to_node_id,
          .affected_axis_mask = transition_axis_mask(*transition),
          .cutset_id = transition->cutset_id,
          .energy_cost = transition->energy_cost,
          .arrival_tick = tick_ + transition->transit_ticks,
          .cooldown_ticks = transition->cooldown_ticks,
          .risk_basis_points = transition->risk_basis_points};
}

HighDimensionIntentReceipt HighDimensionSessionAuthority::submit(
    const HighDimensionIntent& intent) noexcept {
  if (!active_) return reject(HighDimensionIntentStatus::NotActive);
  if (objective_complete_) return reject(HighDimensionIntentStatus::ObjectiveComplete);
  if (intent.authority_head != canonical_head_)
    return reject(HighDimensionIntentStatus::StaleAuthority);
  const bool traversal_consequences =
      policy_.successor_schema.dimension == 6U;
  if (intent.kind == HighDimensionIntentKind::AdvanceToCooldown) {
    if (!traversal_consequences || transit_pending_ || selected_route_id_ == 0U ||
        intent.route_id != 0U || intent.transition_id != 0U ||
        inherited_cooldown_until_tick_ <= tick_ ||
        intent.target_tick != inherited_cooldown_until_tick_) {
      return reject(HighDimensionIntentStatus::IllegalAdvance);
    }
    tick_ = intent.target_tick;
    advance_head();
    return {.status = HighDimensionIntentStatus::Committed,
            .canonical_head = canonical_head_, .committed_tick = tick_};
  }
  if (intent.kind == HighDimensionIntentKind::SelectRoute) {
    if (transit_pending_ || intent.route_id == 0U ||
        intent.transition_id != 0U || intent.target_tick != 0U)
      return reject(HighDimensionIntentStatus::IllegalRoute);
    for (const auto& route : policy_.routes) {
      if (route.route_id == intent.route_id) {
        if (selected_route_id_ != 0U) {
          // D7's admitted changing-cutset mechanic may invalidate the first
          // selected route before transit.  Reselection is legal only while
          // still at the same bounded route step and only when the alternate
          // transition starts at the current canonical node.  D6 and D8-D12
          // retain the original single-selection behavior.
          const auto* candidate = route_transition_at_step(
              route.route_id, next_route_step_);
          if (policy_.successor_schema.dimension != 7U ||
              route.route_id == selected_route_id_ || candidate == nullptr ||
              candidate->from_node_id != node_id_) {
            return reject(HighDimensionIntentStatus::IllegalRoute);
          }
        }
        selected_route_id_ = route.route_id;
        advance_head();
        return {.status = HighDimensionIntentStatus::Committed,
                .canonical_head = canonical_head_, .committed_tick = tick_};
      }
    }
    return reject(HighDimensionIntentStatus::IllegalRoute);
  }
  if (intent.kind == HighDimensionIntentKind::CommitTransition) {
    const auto preview = transition_preview();
    if (!preview.ready || intent.route_id != selected_route_id_ ||
        intent.transition_id != preview.transition_id || intent.target_tick != tick_)
      return reject(HighDimensionIntentStatus::IllegalTransition);
    if (traversal_consequences) {
      if (tick_ < inherited_cooldown_until_tick_)
        return reject(HighDimensionIntentStatus::CooldownActive);
      if (inherited_energy_ < preview.energy_cost)
        return reject(HighDimensionIntentStatus::InsufficientEnergy);
      if (preview.cooldown_ticks >
          std::numeric_limits<std::uint64_t>::max() - tick_)
        return reject(HighDimensionIntentStatus::ArithmeticOverflow);
      inherited_energy_ -= preview.energy_cost;
      inherited_cooldown_until_tick_ = tick_ + preview.cooldown_ticks;
    }
    transit_pending_ = true;
    pending_transition_id_ = preview.transition_id;
    arrival_tick_ = preview.arrival_tick;
    advance_head();
    return {.status = HighDimensionIntentStatus::Committed,
            .canonical_head = canonical_head_, .committed_tick = tick_};
  }
  if (intent.kind != HighDimensionIntentKind::SettleTransition || !transit_pending_ ||
      intent.route_id != selected_route_id_ || intent.transition_id != 0U)
    return reject(HighDimensionIntentStatus::IllegalTransit);
  if (intent.target_tick != arrival_tick_)
    return reject(intent.target_tick < arrival_tick_
                      ? HighDimensionIntentStatus::TransitNotDue
                      : HighDimensionIntentStatus::IllegalTransit);
  const auto* transition = find_transition(pending_transition_id_);
  const auto* destination = transition == nullptr ? nullptr : find_node(transition->to_node_id);
  if (transition == nullptr || destination == nullptr ||
      transition->from_node_id != node_id_)
    return reject(HighDimensionIntentStatus::IllegalTransit);
  if (next_route_step_ == std::numeric_limits<std::uint8_t>::max())
    return reject(HighDimensionIntentStatus::ArithmeticOverflow);
  tick_ = arrival_tick_;
  node_id_ = destination->id;
  axes_ = destination->coordinate.axes;
  used_axis_mask_ = static_cast<std::uint16_t>(used_axis_mask_ |
                                               transition_axis_mask(*transition));
  transit_pending_ = false;
  pending_transition_id_ = 0U;
  arrival_tick_ = 0U;
  ++next_route_step_;
  const auto* route = selected_route();
  if (route != nullptr && next_route_step_ == route->step_count &&
      node_id_ == policy_.objective_node_id &&
      // Admission proves the full route family covers required_route_axis_mask
      // (D12 deliberately distributes all-axis evidence across alternatives).
      // A single selected route must, and does, use the newly operational axis;
      // a campaign-wide all-route objective remains external authority.
      (used_axis_mask_ & (UINT16_C(1) << policy_.added_axis.axis_index)) != 0U) {
    objective_complete_ = true;
  }
  advance_head();
  return {.status = HighDimensionIntentStatus::Committed,
          .canonical_head = canonical_head_, .committed_tick = tick_};
}

bool HighDimensionSessionAuthority::export_image(
    HighDimensionSessionImage& output) const noexcept {
  if (!active_) return false;
  HighDimensionSessionImage candidate{.active = active_,
                                      .objective_complete = objective_complete_,
                                      .dimension = policy_.successor_schema.dimension,
                                      .policy_digest = policy_.policy_digest,
                                      .migration_destination_digest = migration_destination_digest_,
                                      .external_authority_contract_id = external_authority_contract_id_,
                                      .external_authority_head = external_authority_head_,
                                      .external_attestation_digest = external_attestation_digest_,
                                      .substrate_manifest_digest = substrate_manifest_digest_,
                                      .substrate_chunk_digest = substrate_chunk_digest_,
                                      .substrate_evidence_head = substrate_evidence_head_,
                                      .tick = tick_,
                                      .canonical_head = canonical_head_,
                                      .actor_identity = actor_identity_,
                                      .predecessor_campaign_hash = predecessor_campaign_hash_,
                                      .runtime_scope =
                                          policy_.successor_schema.dimension == 6U
                                              ? HighDimensionRuntimeScope::TraversalConsequences
                                              : HighDimensionRuntimeScope::TopologyOnly,
                                      .inherited_energy = inherited_energy_,
                                      .inherited_cooldown_until_tick = inherited_cooldown_until_tick_,
                                      .threat_resolution_operational = false,
                                      .node_id = node_id_,
                                      .axes = axes_,
                                      .used_axis_mask = used_axis_mask_,
                                      .selected_route_id = selected_route_id_,
                                      .next_route_step = next_route_step_,
                                      .transit_pending = transit_pending_,
                                      .pending_transition_id = pending_transition_id_,
                                      .arrival_tick = arrival_tick_};
  candidate.image_digest = compute_high_dimension_session_image_digest(candidate);
  output = candidate;
  return true;
}

HighDimensionIntentReceipt HighDimensionSessionAuthority::reject(
    HighDimensionIntentStatus status) const noexcept {
  return {.status = status, .canonical_head = canonical_head_, .committed_tick = tick_};
}

const policy_ns::HighDimensionRoute*
HighDimensionSessionAuthority::selected_route() const noexcept {
  for (const auto& route : policy_.routes)
    if (route.route_id == selected_route_id_) return &route;
  return nullptr;
}

const policy_ns::HighDimensionTransition*
HighDimensionSessionAuthority::next_transition() const noexcept {
  const auto* route = selected_route();
  if (route == nullptr || next_route_step_ >= route->step_count) return nullptr;
  return find_transition(route->transition_ids[next_route_step_]);
}

const policy_ns::HighDimensionTransition*
HighDimensionSessionAuthority::route_transition_at_step(
    const std::uint64_t route_id, const std::uint8_t step) const noexcept {
  for (const auto& route : policy_.routes) {
    if (route.route_id != route_id || step >= route.step_count) continue;
    return find_transition(route.transition_ids[step]);
  }
  return nullptr;
}

const policy_ns::HighDimensionNode*
HighDimensionSessionAuthority::find_node(std::uint64_t id) const noexcept {
  for (std::size_t index = 0; index < policy_.node_count; ++index)
    if (policy_.nodes[index].id == id) return &policy_.nodes[index];
  return nullptr;
}

const policy_ns::HighDimensionTransition*
HighDimensionSessionAuthority::find_transition(std::uint64_t id) const noexcept {
  for (std::size_t index = 0; index < policy_.transition_count; ++index)
    if (policy_.transitions[index].id == id) return &policy_.transitions[index];
  return nullptr;
}

std::uint16_t HighDimensionSessionAuthority::transition_axis_mask(
    const policy_ns::HighDimensionTransition& transition) const noexcept {
  std::uint16_t mask = 0U;
  if (transition.plane_axis_a < universe::kMaximumDimension)
    mask = static_cast<std::uint16_t>(mask | (UINT16_C(1) << transition.plane_axis_a));
  if (transition.plane_axis_b < universe::kMaximumDimension)
    mask = static_cast<std::uint16_t>(mask | (UINT16_C(1) << transition.plane_axis_b));
  const auto* from = find_node(transition.from_node_id);
  const auto* to = find_node(transition.to_node_id);
  if (from == nullptr || to == nullptr) return mask;
  for (std::uint8_t axis = 0; axis < policy_.successor_schema.dimension; ++axis) {
    if (from->coordinate.axes[axis] != to->coordinate.axes[axis])
      mask = static_cast<std::uint16_t>(mask | (UINT16_C(1) << axis));
  }
  return mask;
}

void HighDimensionSessionAuthority::advance_head() noexcept {
  std::uint64_t value = canonical_head_;
  hash_u64(value, tick_);
  hash_u64(value, node_id_);
  hash_u16(value, used_axis_mask_);
  hash_u64(value, selected_route_id_);
  hash_u8(value, next_route_step_);
  hash_u8(value, transit_pending_ ? 1U : 0U);
  hash_u64(value, pending_transition_id_);
  hash_u64(value, arrival_tick_);
  hash_u64(value, inherited_energy_);
  hash_u64(value, inherited_cooldown_until_tick_);
  hash_u8(value, objective_complete_ ? 1U : 0U);
  canonical_head_ = value;
}

} // namespace latticewake::sim::progression::high_dimensions
