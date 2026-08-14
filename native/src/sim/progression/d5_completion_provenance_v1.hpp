#pragma once

#include <cstdint>

#include "persistence/migrations/d4_to_d5.hpp"
#include "sim/checkpoint/canonical_state.hpp"
#include "sim/progression/d4_completion_attestation.hpp"
#include "sim/progression/d5_session_authority.hpp"
#include "universe/progression/d5_fixture.hpp"

namespace latticewake::sim::progression {

// D5-COMPLETION-PROVENANCE-001 is a D5 campaign-root record, not a D6 trust
// token.  The D6 product lane may consume it, but it cannot issue or replace
// it.  It binds the only objective false->true edge admitted by the V1 D5
// route and keeps the predecessor image/intent required for cold replay.
constexpr std::uint32_t kD5CompletionProvenanceVersionV1 = 1U;

struct D5CompletionProvenanceV1 final {
  std::uint32_t version = kD5CompletionProvenanceVersionV1;
  bool issued = false;
  std::uint64_t issuance_sequence = 0U;
  std::uint64_t session_id = 0U;
  std::uint32_t predecessor_campaign_version = 0U;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t d4_anchor_state_digest = 0U;
  std::uint64_t d4_anchor_canonical_hash = 0U;
  std::uint64_t d4_completion_attestation_digest = 0U;
  std::uint64_t d4_completion_facts_digest = 0U;
  std::uint64_t content_digest = 0U;
  std::uint64_t climate_manifest_digest = 0U;
  std::uint64_t worldgen_candidate_digest = 0U;
  std::uint64_t worldgen_admission_head = 0U;
  std::uint64_t d4_to_d5_migration_source_digest = 0U;
  std::uint64_t d4_to_d5_migration_destination_digest = 0U;
  std::uint64_t d5_policy_digest = 0U;
  std::uint64_t d5_image_digest = 0U;
  std::uint64_t d5_canonical_head = 0U;
  std::uint64_t d5_committed_tick = 0U;
  std::uint64_t d5_actor_identity = 0U;
  D5SessionStateImage pre_completion_state{};
  D5Intent completion_intent{};
  std::uint64_t completion_event_identity = 0U;
  std::uint32_t completion_event_version = 0U;
  // FNV is a deterministic consistency witness, never an authentication
  // primitive.  Campaign import independently replays the stored edge.
  std::uint64_t provenance_digest = 0U;
};

enum class D5CompletionProvenanceStatusV1 : std::uint8_t {
  Issued = 0U, NotCompleted, InvalidSource, InvalidProvenance,
};

[[nodiscard]] std::uint64_t compute_d5_completion_provenance_digest_v1(
    const D5CompletionProvenanceV1& value) noexcept;

[[nodiscard]] D5CompletionProvenanceStatusV1 issue_d5_completion_provenance_v1(
    const checkpoint::CanonicalBaseState& d4_anchor,
    const D4CompletionAttestation& d4_completion,
    const universe::progression::MandatoryAxisPolicy& d5_policy,
    const universe::progression::D5ProductWorldgenLink& worldgen,
    const persistence::migrations::MigrationReceipt& d4_to_d5_migration,
    const D5SessionStateImage& pre_completion_d5,
    const D5Intent& completion_intent, const D5SessionStateImage& completed_d5,
    std::uint32_t predecessor_campaign_version,
    std::uint64_t predecessor_campaign_hash,
    D5CompletionProvenanceV1& output) noexcept;

[[nodiscard]] bool validate_d5_completion_provenance_v1(
    const D5CompletionProvenanceV1& value,
    const checkpoint::CanonicalBaseState& d4_anchor,
    const D4CompletionAttestation& d4_completion,
    const universe::progression::MandatoryAxisPolicy& d5_policy,
    const universe::progression::D5ProductWorldgenLink& worldgen,
    const persistence::migrations::MigrationReceipt& d4_to_d5_migration,
    const D5SessionStateImage& exact_pre_completion_d5,
    const D5Intent& exact_completion_intent,
    const D5SessionStateImage& completed_d5,
    std::uint32_t exact_predecessor_campaign_version,
    std::uint64_t exact_predecessor_campaign_hash) noexcept;

static_assert(sizeof(D5CompletionProvenanceV1) <= 1024U);

}  // namespace latticewake::sim::progression
