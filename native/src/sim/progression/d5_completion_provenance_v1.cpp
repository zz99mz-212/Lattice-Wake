#include "sim/progression/d5_completion_provenance_v1.hpp"

namespace latticewake::sim::progression {
namespace {
constexpr std::uint64_t kOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kDomain = UINT64_C(0x4435434f4d503032); // D5COMP02
void hash_u8(std::uint64_t& hash, std::uint8_t value) noexcept { hash ^= value; hash *= kPrime; }
void hash_u32(std::uint64_t& hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0U; shift < 32U; shift += 8U) hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_u64(std::uint64_t& hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U) hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
[[nodiscard]] bool source_valid(const checkpoint::CanonicalBaseState& anchor,
                                const D4CompletionAttestation& completion,
                                const universe::progression::MandatoryAxisPolicy& policy,
                                const universe::progression::D5ProductWorldgenLink& worldgen,
                                const persistence::migrations::MigrationReceipt& migration,
                                const D5SessionStateImage& pre,
                                const D5Intent& intent, const D5SessionStateImage& final,
                                std::uint32_t predecessor_version,
                                std::uint64_t predecessor_hash) noexcept {
  return anchor.configuration.session_id != 0U && anchor.state_digest != 0U &&
         anchor.canonical_hash != 0U && completion.attestation_digest != 0U &&
         completion.session_id == anchor.configuration.session_id &&
         completion.d4_state_digest == anchor.state_digest &&
         completion.d4_canonical_hash == anchor.canonical_hash &&
         anchor.environment.content_setup == anchor.configuration.content_setup &&
         anchor.configuration.content_setup.catalog_digest != 0U &&
         policy.policy_digest != 0U && worldgen.policy_digest == policy.policy_digest &&
         worldgen.content_head == anchor.configuration.content_setup.catalog_digest &&
         worldgen.world_candidate_digest != 0U && worldgen.world_admission_evidence_head != 0U &&
         migration.source_digest != 0U && migration.destination_digest != 0U &&
         final.active && final.objective_complete && final.image_digest != 0U &&
         final.image_digest == compute_d5_session_state_image_digest(final) &&
         final.policy_digest == policy.policy_digest && final.canonical_head != 0U &&
         final.tick != 0U && final.actor.actor_id != 0U && pre.active &&
         !pre.objective_complete && pre.image_digest != 0U &&
         pre.image_digest == compute_d5_session_state_image_digest(pre) &&
         pre.policy_digest == final.policy_digest && pre.actor.actor_id == final.actor.actor_id &&
         intent.kind == D5IntentKind::SettleTransit &&
         intent.authority_head == pre.canonical_head && predecessor_version != 0U &&
         predecessor_hash != 0U;
}
} // namespace

std::uint64_t compute_d5_completion_provenance_digest_v1(
    const D5CompletionProvenanceV1& value) noexcept {
  std::uint64_t hash = kOffset;
  hash_u64(hash, kDomain); hash_u32(hash, value.version); hash_u8(hash, value.issued ? 1U : 0U);
  hash_u64(hash, value.issuance_sequence); hash_u64(hash, value.session_id);
  hash_u32(hash, value.predecessor_campaign_version); hash_u64(hash, value.predecessor_campaign_hash);
  hash_u64(hash, value.d4_anchor_state_digest); hash_u64(hash, value.d4_anchor_canonical_hash);
  hash_u64(hash, value.d4_completion_attestation_digest); hash_u64(hash, value.d4_completion_facts_digest);
  hash_u64(hash, value.content_digest); hash_u64(hash, value.climate_manifest_digest);
  hash_u64(hash, value.worldgen_candidate_digest); hash_u64(hash, value.worldgen_admission_head);
  hash_u64(hash, value.d4_to_d5_migration_source_digest); hash_u64(hash, value.d4_to_d5_migration_destination_digest);
  hash_u64(hash, value.d5_policy_digest); hash_u64(hash, value.d5_image_digest);
  hash_u64(hash, value.d5_canonical_head); hash_u64(hash, value.d5_committed_tick);
  hash_u64(hash, value.d5_actor_identity); hash_u64(hash, value.pre_completion_state.image_digest);
  hash_u64(hash, value.pre_completion_state.canonical_head); hash_u64(hash, value.pre_completion_state.tick);
  hash_u64(hash, static_cast<std::uint8_t>(value.completion_intent.kind));
  hash_u64(hash, value.completion_intent.route_id); hash_u64(hash, value.completion_intent.transition_id);
  hash_u64(hash, value.completion_intent.authority_head); hash_u64(hash, value.completion_intent.target_tick);
  hash_u64(hash, value.completion_event_identity); hash_u32(hash, value.completion_event_version);
  return hash;
}

D5CompletionProvenanceStatusV1 issue_d5_completion_provenance_v1(
    const checkpoint::CanonicalBaseState& anchor, const D4CompletionAttestation& completion,
    const universe::progression::MandatoryAxisPolicy& policy,
    const universe::progression::D5ProductWorldgenLink& worldgen,
    const persistence::migrations::MigrationReceipt& migration,
    const D5SessionStateImage& pre, const D5Intent& intent,
    const D5SessionStateImage& final, std::uint32_t predecessor_version,
    std::uint64_t predecessor_hash, D5CompletionProvenanceV1& output) noexcept {
  if (!final.objective_complete) return D5CompletionProvenanceStatusV1::NotCompleted;
  if (!source_valid(anchor, completion, policy, worldgen, migration, pre, intent,
                    final, predecessor_version, predecessor_hash))
    return D5CompletionProvenanceStatusV1::InvalidSource;
  D5CompletionProvenanceV1 candidate{};
  candidate.issued = true; candidate.issuance_sequence = 1U;
  candidate.session_id = anchor.configuration.session_id;
  candidate.predecessor_campaign_version = predecessor_version;
  candidate.predecessor_campaign_hash = predecessor_hash;
  candidate.d4_anchor_state_digest = anchor.state_digest; candidate.d4_anchor_canonical_hash = anchor.canonical_hash;
  candidate.d4_completion_attestation_digest = completion.attestation_digest;
  candidate.d4_completion_facts_digest = completion.completion_facts_digest;
  candidate.content_digest = anchor.configuration.content_setup.catalog_digest;
  candidate.climate_manifest_digest = anchor.environment.climate_manifest_digest;
  candidate.worldgen_candidate_digest = worldgen.world_candidate_digest;
  candidate.worldgen_admission_head = worldgen.world_admission_evidence_head;
  candidate.d4_to_d5_migration_source_digest = migration.source_digest;
  candidate.d4_to_d5_migration_destination_digest = migration.destination_digest;
  candidate.d5_policy_digest = policy.policy_digest; candidate.d5_image_digest = final.image_digest;
  candidate.d5_canonical_head = final.canonical_head; candidate.d5_committed_tick = final.tick;
  candidate.d5_actor_identity = final.actor.actor_id; candidate.pre_completion_state = pre;
  candidate.completion_intent = intent; candidate.completion_event_identity = policy.completion_event_identity;
  candidate.completion_event_version = policy.completion_event_version;
  candidate.provenance_digest = compute_d5_completion_provenance_digest_v1(candidate);
  if (candidate.provenance_digest == 0U) return D5CompletionProvenanceStatusV1::InvalidSource;
  output = candidate;
  return D5CompletionProvenanceStatusV1::Issued;
}

bool validate_d5_completion_provenance_v1(
    const D5CompletionProvenanceV1& value, const checkpoint::CanonicalBaseState& anchor,
    const D4CompletionAttestation& completion, const universe::progression::MandatoryAxisPolicy& policy,
    const universe::progression::D5ProductWorldgenLink& worldgen,
    const persistence::migrations::MigrationReceipt& migration,
    const D5SessionStateImage& exact_pre, const D5Intent& exact_intent,
    const D5SessionStateImage& final, std::uint32_t exact_predecessor_version,
    std::uint64_t exact_predecessor_hash) noexcept {
  if (!value.issued || value.issuance_sequence != 1U ||
      value.predecessor_campaign_version != exact_predecessor_version ||
      value.predecessor_campaign_hash != exact_predecessor_hash ||
      value.pre_completion_state.image_digest != exact_pre.image_digest ||
      value.pre_completion_state.canonical_head != exact_pre.canonical_head ||
      value.pre_completion_state.tick != exact_pre.tick ||
      value.completion_intent.kind != exact_intent.kind ||
      value.completion_intent.route_id != exact_intent.route_id ||
      value.completion_intent.transition_id != exact_intent.transition_id ||
      value.completion_intent.authority_head != exact_intent.authority_head ||
      value.completion_intent.target_tick != exact_intent.target_tick ||
      !source_valid(anchor, completion, policy, worldgen, migration, exact_pre,
                    exact_intent, final, exact_predecessor_version, exact_predecessor_hash) ||
      value.session_id != anchor.configuration.session_id ||
      value.d4_anchor_state_digest != anchor.state_digest ||
      value.d4_anchor_canonical_hash != anchor.canonical_hash ||
      value.d4_completion_attestation_digest != completion.attestation_digest ||
      value.d4_completion_facts_digest != completion.completion_facts_digest ||
      value.content_digest != anchor.configuration.content_setup.catalog_digest ||
      value.climate_manifest_digest != anchor.environment.climate_manifest_digest ||
      value.worldgen_candidate_digest != worldgen.world_candidate_digest ||
      value.worldgen_admission_head != worldgen.world_admission_evidence_head ||
      value.d4_to_d5_migration_source_digest != migration.source_digest ||
      value.d4_to_d5_migration_destination_digest != migration.destination_digest ||
      value.d5_policy_digest != policy.policy_digest || value.d5_image_digest != final.image_digest ||
      value.d5_canonical_head != final.canonical_head || value.d5_committed_tick != final.tick ||
      value.d5_actor_identity != final.actor.actor_id ||
      value.completion_event_identity != policy.completion_event_identity ||
      value.completion_event_version != policy.completion_event_version) return false;
  return value.provenance_digest != 0U &&
         value.provenance_digest == compute_d5_completion_provenance_digest_v1(value);
}

} // namespace latticewake::sim::progression
