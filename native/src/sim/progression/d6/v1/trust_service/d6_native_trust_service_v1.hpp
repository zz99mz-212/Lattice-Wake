#pragma once

#include <cstdint>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/d4_to_d5_cutover.hpp"
#include "sim/progression/d6/v1/d6_progression_adapter_v1.hpp"

namespace latticewake::sim::progression::d6::v1::trust_service {

// D6-TRUST-001 is deliberately a *preflight*, not an attestation authority.
// The current product contracts can derive and independently validate the D5
// completion, SAV-004 migration, D6 policy, and sparse substrate evidence,
// but they do not expose a non-circular owner of the D5-D12 completion ledger
// or of Simulation's monotonic tick.  This contract therefore stops after
// producing exact, pointer-free evidence; it never treats that evidence as a
// credential and never mints a verifier handle.
//
// A future composition target may consume this value only after it owns both
// missing authorities.  That target must keep registration, callbacks, tick
// providers, and `verifier_token_composition_v1.hpp` private.  This public
// production header intentionally exposes none of those types.
constexpr std::uint32_t kD6NativeTrustServiceVersionV1 = 1U;

enum class D6NativeTrustStatusV1 : std::uint8_t {
  // The deterministic product evidence is exact, but no token is issued.
  PreparedAuthorityUnavailable = 0U,
  InvalidRequest,
  Cancelled,
  InvalidD5Campaign,
  D5ObjectiveIncomplete,
  InvalidD5Image,
  InvalidD5Policy,
  InvalidD6ProductionPolicy,
  InvalidSav004Migration,
  ProposalRejected,
};

// All inputs are borrowed synchronously.  This request deliberately has no
// identity fields, callbacks, clock/tick, verifier context, or output token.
// Those values cannot be self-attested by a native caller.
struct D6NativeTrustRequestV1 final {
  const D4ToD5CampaignCutover* live_d5_campaign = nullptr;
  const persistence::migrations::high_dimensions::MigrationResult*
      sav004_migration = nullptr;
  bool cancellation_requested = false;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

// Pointer-free evidence for diagnostics and a future owned composition root.
// `authority_ready` is intentionally always false in V1: the present source
// graph has no non-circular D5-D12 attestation owner and no canonical monotonic
// tick-provider contract to bind to a token lease.
struct D6NativeTrustEvidenceV1 final {
  std::uint32_t version = kD6NativeTrustServiceVersionV1;
  std::uint64_t session_id = 0U;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t predecessor_d5_image_digest = 0U;
  std::uint64_t sav004_source_digest = 0U;
  std::uint64_t sav004_destination_digest = 0U;
  std::uint64_t d6_policy_digest = 0U;
  std::uint64_t d6_policy_evidence_head = 0U;
  std::uint64_t substrate_manifest_digest = 0U;
  std::uint64_t substrate_chunk_digest = 0U;
  std::uint64_t substrate_evidence_head = 0U;
  D6ProgressionProposalV1 proposal{};
  bool authority_ready = false;
};

// Performs only deterministic validation and proposal sealing.  On every
// result except PreparedAuthorityUnavailable, `output` is unchanged.  On the
// successful-preflight result it contains exact derived evidence, but no
// authorization.  Callers must fail closed rather than activate D6 through
// this API.
[[nodiscard]] D6NativeTrustStatusV1 prepare_d6_native_trust_v1(
    const D6NativeTrustRequestV1& request,
    D6NativeTrustEvidenceV1& output) noexcept;

}  // namespace latticewake::sim::progression::d6::v1::trust_service
