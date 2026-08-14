#pragma once

#include <cstdint>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/d6/v1/d6_progression_adapter_v1.hpp"

namespace latticewake::sim {
class Simulation;
}
namespace latticewake::persistence::d6::v1 {
struct D6PersistencePackageV1;
}

namespace latticewake::sim::progression::d6::v1::product_trust {

// D6-PRODUCT-TRUST-001 is a private native composition boundary.  It has no
// C ABI, managed projection, save wire image, or caller-supplied trust
// material.  Its sole mutation is the existing same-Simulation D5 -> D6
// publication point.
constexpr std::uint32_t kD6ProductTrustCompositionVersionV1 = 1U;
constexpr std::size_t kD6ProductTrustMaximumResidentBytesV1 = 32U * 1024U;

struct D6ProductTrustCutoverRequestV1 final {
  // Cancellation is observed before any source image, migration document, or
  // token is created.  The deterministic work limit is latency/test control,
  // never canonical state or a trust assertion.
  bool cancellation_requested = false;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

// Cold import accepts no admission callback, migration, token, or external
// authority assertion.  The package is evidence only: product trust rebuilds
// its D5 predecessor, re-derives SAV-004, and reissues a one-shot verifier
// token before the private D6 import seam can run.
struct D6ProductTrustColdImportRequestV1 final {
  bool cancellation_requested = false;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

enum class D6ProductTrustCutoverStatusV1 : std::uint8_t {
  CutOver = 0U,
  AlreadyInD6,
  Cancelled,
  D5NotActive,
  D5ObjectiveIncomplete,
  // No canonical D5 false→true completion provenance has been issued by the
  // campaign authority.  A composition-local comparison is never a substitute.
  CompletionProvenanceUnavailable,
  ProvenanceRejected,
  PolicyRejected,
  // Canonical D4 content/climate provenance did not meet the exact SAV-004
  // source-record derivation contract.
  Sav004ProvenanceRejected,
  MigrationRejected,
  ProposalRejected,
  TickGenerationRejected,
  TokenRegistrationRejected,
  VerificationRejected,
  CutoverRejected,
  AllocationFailure,
};

// Receipt is a copied diagnostic witness only.  It is deliberately incapable
// of activating D6 or verifying a cold save.  It changes only on CutOver.
struct D6ProductTrustCutoverReceiptV1 final {
  std::uint32_t version = kD6ProductTrustCompositionVersionV1;
  std::uint64_t session_id = 0U;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t predecessor_d5_image_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt sav004{};
  std::uint64_t proposal_digest = 0U;
  std::uint64_t authority_contract_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint64_t sampled_simulation_tick = 0U;
  bool one_shot_token_consumed = false;
};

// Performs a one-shot, same-handle production D5 -> D6 cutover.  The
// composition copies and independently revalidates canonical completed-D5
// evidence, derives SAV-004 itself, binds a generation-checked Simulation
// tick provider, and retires the verifier token during activation.  Every
// non-CutOver status leaves both Simulation and `output` unchanged.
//
// This API intentionally has no verifier, callback, clock/tick, token, or
// trust-boolean input.  Test/proposal seams cannot be injected here.
[[nodiscard]] D6ProductTrustCutoverStatusV1
cut_over_to_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const D6ProductTrustCutoverRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept;

[[nodiscard]] D6ProductTrustCutoverStatusV1 import_d6_product_trust_v1(
    ::latticewake::sim::Simulation& simulation,
    const ::latticewake::persistence::d6::v1::D6PersistencePackageV1& package,
    const D6ProductTrustColdImportRequestV1& request,
    D6ProductTrustCutoverReceiptV1& output) noexcept;

static_assert(sizeof(D6ProductTrustCutoverReceiptV1) <= 256U,
              "D6 product trust receipt must remain a bounded diagnostic copy");

}  // namespace latticewake::sim::progression::d6::v1::product_trust
