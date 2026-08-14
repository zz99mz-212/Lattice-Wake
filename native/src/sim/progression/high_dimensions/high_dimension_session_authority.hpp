#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_HIGH_DIMENSION_INTERNAL_VISIBILITY \
  __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_HIGH_DIMENSION_INTERNAL_VISIBILITY
#endif

namespace latticewake::sim::progression::high_dimensions {

// SIM-HIGH-001 is deliberately a source-local authority until Simulation,
// checkpoint, and ABI owners wire it to their respective versioned contracts.
// It never treats an unverified content receipt as proof that a campaign was
// completed.
constexpr std::uint32_t kHighDimensionSessionVersion = 3U;
// Version 3 binds the D5->D6 trust seam to the native-issued completion
// ledger.  A V2 attestation did not have enough information to distinguish a
// re-hashed completed D5 image from the sole recorded false->true edge.
constexpr std::uint32_t kHighDimensionExternalAttestationVersion = 3U;
constexpr std::uint32_t kHighDimensionProjectionAcceptanceVersion = 1U;
constexpr std::uint32_t kHighDimensionSubstrateEvidenceVersion = 1U;
constexpr std::size_t kHighDimensionSessionRoutePreviewCount =
    universe::progression::high_dimensions::kHighDimensionRouteCount;

struct HighDimensionExternalAttestation final {
  std::uint32_t version = kHighDimensionExternalAttestationVersion;
  std::uint8_t predecessor_dimension = 0;
  std::uint64_t predecessor_schema_digest = 0;
  persistence::migrations::high_dimensions::ContractHeads predecessor_heads{};
  // Required exactly at the D5 -> D6 boundary.  These are copies of the
  // native D5CompletionProvenanceV1 ledger fields, not a replacement trust
  // token.  Later high-dimension transitions must leave them zero rather
  // than smuggling a stale D5 claim into a different predecessor authority.
  std::uint64_t predecessor_completion_provenance_digest = 0;
  std::uint64_t predecessor_completion_issuance_sequence = 0;
  std::uint32_t predecessor_campaign_version = 0;
  std::uint64_t predecessor_campaign_hash = 0;
  std::uint64_t predecessor_d5_image_digest = 0;
  std::uint64_t source_document_digest = 0;
  std::uint64_t prior_policy_digest = 0;
  std::uint64_t prior_policy_evidence_head = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;
  std::uint64_t committed_tick = 0;
  std::uint64_t prior_session_head = 0;
  std::uint64_t actor_identity = 0;
  std::uint64_t actor_class = 0;
  std::uint64_t actor_node_id = 0;
  std::uint64_t actor_state_head = 0;
  std::uint64_t actor_energy = 0;
  std::uint64_t actor_cooldown_until_tick = 0;
  // A deterministic integrity witness, not a signature.  Trust is provided
  // only by the explicit verifier seam below.
  std::uint64_t attestation_digest = 0;
};

[[nodiscard]] std::uint64_t compute_high_dimension_external_attestation_digest(
    const HighDimensionExternalAttestation& attestation) noexcept;

struct HighDimensionAttestationVerification final {
  std::uint32_t version = kHighDimensionExternalAttestationVersion;
  bool accepted = false;
  std::uint64_t authority_contract_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t attestation_digest = 0;
};

// The callback is an intentionally external, fail-closed seam.  In
// production it must be backed by the authority that owns D5-D12 objective
// events and save/replay provenance.  This wrapper neither retains callback
// state nor substitutes a local campaign-complete flag for that authority.
using HighDimensionAttestationVerifier = bool (*) (
    const HighDimensionExternalAttestation&,
    HighDimensionAttestationVerification&, void*) noexcept;

struct HighDimensionProjectionAcceptance final {
  std::uint32_t version = kHighDimensionProjectionAcceptanceVersion;
  std::uint64_t schema_id = 0;
  std::uint16_t hidden_axis_mask = 0;
  std::uint8_t route_preview_capacity = 0;
  std::uint64_t disclosure_flags = 0;
};

// D6 owns traversal energy and cooldown consequences at the same canonical
// command boundary as topology. Later source-local dimensions remain
// topology-only until their own migration/admission contracts are promoted.
// Neither scope resolves combat or threat risk.
enum class HighDimensionRuntimeScope : std::uint8_t {
  TopologyOnly = 1,
  TraversalConsequences = 2,
};

// Fixed, pointer-free evidence emitted only after the CPU reference substrate
// generated and admitted the requested sparse chunk.  D6 activation binds it
// to the independently regenerated canonical manifest and admitted policy.
struct HighDimensionSubstrateEvidence final {
  std::uint32_t version = kHighDimensionSubstrateEvidenceVersion;
  std::uint8_t dimension = 0;
  std::uint64_t successor_schema_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t policy_evidence_head = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t generator_identity = 0;
  std::uint32_t generator_version = 0;
  std::uint64_t generation_key_digest = 0;
  std::uint64_t chunk_digest = 0;
  std::uint64_t chunk_evidence_head = 0;
  std::uint16_t reachable_node_count = 0;
  std::uint8_t inverse_seam_pair_count = 0;
  std::uint32_t logical_resident_bytes = 0;
  std::uint64_t generation_work_units = 0;

  friend constexpr bool operator==(const HighDimensionSubstrateEvidence &,
                                   const HighDimensionSubstrateEvidence &) =
      default;
};

enum class HighDimensionActivationStatus : std::uint8_t {
  Activated = 0,
  AlreadyActive,
  Cancelled,
  InvalidRequest,
  InvalidCurrentPolicy,
  InvalidPriorPolicy,
  InvalidMigration,
  InvalidMigrationChain,
  MissingExternalAttestationVerifier,
  InvalidExternalAttestation,
  ExternalAttestationRejected,
  InvalidSubstrateEvidence,
  ProjectionUnavailable,
  ActorUnavailable,
  ArithmeticOverflow,
};

struct HighDimensionActivationRequest final {
  const persistence::migrations::high_dimensions::MigrationResult* migration =
      nullptr;
  const universe::progression::high_dimensions::HighDimensionPolicy*
      current_policy = nullptr;
  const universe::progression::high_dimensions::HighDimensionAdmission*
      current_admission = nullptr;
  // D6 has no high-dimension predecessor policy.  D7-D12 require the exact
  // policy/admission which created the predecessor SAV-004 document.
  const universe::progression::high_dimensions::HighDimensionPolicy*
      prior_policy = nullptr;
  const universe::progression::high_dimensions::HighDimensionAdmission*
      prior_admission = nullptr;
  HighDimensionExternalAttestation prior_completion{};
  HighDimensionAttestationVerifier verify_prior_completion = nullptr;
  void* verifier_context = nullptr;
  std::uint64_t actor_identity = 0;
  HighDimensionProjectionAcceptance projection{};
  // Required for the live D5 -> D6 boundary. Later source-local D7-D12 tests
  // remain outside this production dependency-map step.
  const HighDimensionSubstrateEvidence* d6_substrate_evidence = nullptr;
  bool cancelled = false;
};

enum class HighDimensionIntentKind : std::uint8_t {
  SelectRoute = 1,
  CommitTransition,
  SettleTransition,
  AdvanceToCooldown,
};

enum class HighDimensionIntentStatus : std::uint8_t {
  Committed = 0,
  NotActive,
  ObjectiveComplete,
  StaleAuthority,
  IllegalRoute,
  IllegalTransition,
  IllegalTransit,
  TransitNotDue,
  ArithmeticOverflow,
  InsufficientEnergy,
  CooldownActive,
  IllegalAdvance,
};

struct HighDimensionIntent final {
  HighDimensionIntentKind kind = HighDimensionIntentKind::SelectRoute;
  std::uint64_t route_id = 0;
  std::uint64_t transition_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t target_tick = 0;
};

struct HighDimensionRoutePreview final {
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t projection_schema_id = 0;
  universe::progression::high_dimensions::HighDimensionRouteMetrics metrics{};
  std::uint16_t required_axis_mask = 0;
  std::uint64_t expires_at_tick = 0;
};

struct HighDimensionTransitionPreview final {
  bool ready = false;
  std::uint64_t route_id = 0;
  std::uint64_t transition_id = 0;
  std::uint64_t authority_head = 0;
  std::uint64_t from_node_id = 0;
  std::uint64_t to_node_id = 0;
  std::uint16_t affected_axis_mask = 0;
  // Zero means the transition is not governed by a changing cutset.  D7 uses
  // the admitted non-zero policy identity to disclose and reject a closed
  // route before canonical transit begins.
  std::uint8_t cutset_id = 0;
  std::uint64_t energy_cost = 0;
  std::uint64_t arrival_tick = 0;
  std::uint64_t cooldown_ticks = 0;
  std::uint32_t risk_basis_points = 0;
};

struct HighDimensionSnapshot final {
  bool active = false;
  bool objective_complete = false;
  std::uint8_t dimension = 0;
  std::uint64_t tick = 0;
  std::uint64_t canonical_head = 0;
  std::uint64_t actor_identity = 0;
  std::uint64_t predecessor_campaign_hash = 0;
  std::uint64_t node_id = 0;
  std::array<std::int64_t, universe::kAxisCapacity> axes{};
  std::uint16_t used_axis_mask = 0;
  std::uint64_t selected_route_id = 0;
  std::uint8_t next_route_step = 0;
  bool transit_pending = false;
  std::uint64_t pending_transition_id = 0;
  std::uint64_t pending_arrival_tick = 0;
  HighDimensionRuntimeScope runtime_scope =
      HighDimensionRuntimeScope::TopologyOnly;
  // Historical field names retained for fixed-image compatibility. In an
  // active D6 image these are the current balance and canonical deadline.
  std::uint64_t inherited_energy = 0;
  std::uint64_t inherited_cooldown_until_tick = 0;
  bool threat_resolution_operational = false;
};

struct HighDimensionIntentReceipt final {
  HighDimensionIntentStatus status = HighDimensionIntentStatus::NotActive;
  std::uint64_t canonical_head = 0;
  std::uint64_t committed_tick = 0;
};

// Fixed-size canonical state.  It is deliberately not a save format: the
// external save owner must preserve the corresponding SAV-004 bytes and the
// attestation verifier identity before importing this into live Simulation.
struct HighDimensionSessionImage final {
  std::uint32_t version = kHighDimensionSessionVersion;
  bool active = false;
  bool objective_complete = false;
  std::uint8_t dimension = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t migration_destination_digest = 0;
  std::uint64_t external_authority_contract_id = 0;
  std::uint64_t external_authority_head = 0;
  std::uint64_t external_attestation_digest = 0;
  std::uint64_t substrate_manifest_digest = 0;
  std::uint64_t substrate_chunk_digest = 0;
  std::uint64_t substrate_evidence_head = 0;
  std::uint64_t tick = 0;
  std::uint64_t canonical_head = 0;
  std::uint64_t actor_identity = 0;
  std::uint64_t predecessor_campaign_hash = 0;
  HighDimensionRuntimeScope runtime_scope =
      HighDimensionRuntimeScope::TopologyOnly;
  // Historical field names retained for fixed-image compatibility. In an
  // active D6 image these are the current balance and canonical deadline.
  std::uint64_t inherited_energy = 0;
  std::uint64_t inherited_cooldown_until_tick = 0;
  bool threat_resolution_operational = false;
  std::uint64_t node_id = 0;
  std::array<std::int64_t, universe::kAxisCapacity> axes{};
  std::uint16_t used_axis_mask = 0;
  std::uint64_t selected_route_id = 0;
  std::uint8_t next_route_step = 0;
  bool transit_pending = false;
  std::uint64_t pending_transition_id = 0;
  std::uint64_t arrival_tick = 0;
  std::uint64_t image_digest = 0;
};

[[nodiscard]] std::uint64_t compute_high_dimension_session_image_digest(
    const HighDimensionSessionImage& image) noexcept;

class HighDimensionSessionAuthority final {
public:
  HighDimensionSessionAuthority() noexcept = default;

  // All cold document parsing and external attestation checks occur before a
  // fixed candidate is published.  Rejection/cancellation leaves this wrapper
  // and supplied migration vectors untouched.
  [[nodiscard]] LATTICEWAKE_HIGH_DIMENSION_INTERNAL_VISIBILITY
  HighDimensionActivationStatus activate(
      const HighDimensionActivationRequest& request) noexcept;
  [[nodiscard]] static bool cancel_before_activation(
      const HighDimensionActivationRequest& request) noexcept;

  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] HighDimensionSnapshot snapshot() const noexcept;
  [[nodiscard]] std::array<HighDimensionRoutePreview,
                           kHighDimensionSessionRoutePreviewCount>
  route_previews() const noexcept;
  [[nodiscard]] HighDimensionTransitionPreview transition_preview() const noexcept;
  [[nodiscard]] universe::progression::high_dimensions::HighDimensionProjectionContract
  projection_contract() const noexcept { return policy_.projection; }
  [[nodiscard]] LATTICEWAKE_HIGH_DIMENSION_INTERNAL_VISIBILITY
  HighDimensionIntentReceipt submit(
      const HighDimensionIntent& intent) noexcept;
  [[nodiscard]] bool export_image(HighDimensionSessionImage& output) const noexcept;

private:
  [[nodiscard]] HighDimensionIntentReceipt reject(
      HighDimensionIntentStatus status) const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::HighDimensionRoute*
  selected_route() const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::HighDimensionTransition*
  next_transition() const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::HighDimensionTransition*
  route_transition_at_step(std::uint64_t route_id,
                           std::uint8_t step) const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::HighDimensionNode*
  find_node(std::uint64_t id) const noexcept;
  [[nodiscard]] const universe::progression::high_dimensions::HighDimensionTransition*
  find_transition(std::uint64_t id) const noexcept;
  [[nodiscard]] std::uint16_t transition_axis_mask(
      const universe::progression::high_dimensions::HighDimensionTransition&
          transition) const noexcept;
  void advance_head() noexcept;

  bool active_ = false;
  bool objective_complete_ = false;
  universe::progression::high_dimensions::HighDimensionPolicy policy_{};
  std::uint64_t migration_destination_digest_ = 0;
  std::uint64_t external_authority_contract_id_ = 0;
  std::uint64_t external_authority_head_ = 0;
  std::uint64_t external_attestation_digest_ = 0;
  std::uint64_t substrate_manifest_digest_ = 0;
  std::uint64_t substrate_chunk_digest_ = 0;
  std::uint64_t substrate_evidence_head_ = 0;
  std::uint64_t tick_ = 0;
  std::uint64_t canonical_head_ = 0;
  std::uint64_t actor_identity_ = 0;
  std::uint64_t predecessor_campaign_hash_ = 0;
  std::uint64_t inherited_energy_ = 0;
  std::uint64_t inherited_cooldown_until_tick_ = 0;
  std::uint64_t node_id_ = 0;
  std::array<std::int64_t, universe::kAxisCapacity> axes_{};
  std::uint16_t used_axis_mask_ = 0;
  std::uint64_t selected_route_id_ = 0;
  std::uint8_t next_route_step_ = 0;
  bool transit_pending_ = false;
  std::uint64_t pending_transition_id_ = 0;
  std::uint64_t arrival_tick_ = 0;
};

static_assert(sizeof(HighDimensionSessionAuthority) <= 8U * 1024U);

} // namespace latticewake::sim::progression::high_dimensions

#undef LATTICEWAKE_HIGH_DIMENSION_INTERNAL_VISIBILITY
