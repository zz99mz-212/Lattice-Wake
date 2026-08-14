#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "persistence/migrations/high_dimensions/high_dimension_migration.hpp"
#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::sim {
class Simulation;
}

namespace latticewake::sim::progression::d7::v1 {

constexpr std::uint32_t kD7ProgressionProposalVersionV1 = 1U;
constexpr std::uint32_t kD7ProductionPolicyVersionV1 = 1U;
constexpr std::uint32_t kD7CutsetPolicyVersionV1 = 1U;
constexpr std::uint8_t kD6PredecessorDimensionV1 = 6U;
constexpr std::uint8_t kD7DimensionV1 = 7U;
constexpr std::size_t kMaximumD7ProgressionProposalBytesV1 = 2U * 1024U;

// The schedule is canonical gameplay policy, not a presentation animation.
// Cutset identities name admitted topology partitions.  The first selected
// route is closed before transit, requiring one visible same-node reroute;
// each settlement then closes the traversed cutset.
struct D7CutsetPolicyV1 final {
  std::uint32_t version = kD7CutsetPolicyVersionV1;
  std::uint8_t cutset_count = 2U;
  std::uint8_t required_reroute_count = 1U;
  bool close_first_selected_cutset = true;
  bool close_traversed_cutset_on_settle = true;
  std::uint64_t policy_digest = 0U;

  friend constexpr bool operator==(const D7CutsetPolicyV1&,
                                   const D7CutsetPolicyV1&) = default;
};

struct D7ProductionPolicyV1 final {
  std::uint32_t version = kD7ProductionPolicyVersionV1;
  universe::progression::high_dimensions::HighDimensionPolicy policy{};
  universe::progression::high_dimensions::HighDimensionAdmission admission{};
  universe::worldgen::high_dimensions::v1::HighDimensionWorldManifestV1
      substrate{};
  D7CutsetPolicyV1 cutsets{};
  std::uint64_t production_digest = 0U;
};

enum class D7ProductionPolicyStatusV1 : std::uint8_t {
  Valid = 0U,
  InvalidD6Predecessor,
  InvalidPolicy,
  InvalidAdmission,
  InvalidSubstrate,
  InvalidCutsetPolicy,
  DigestMismatch,
};

[[nodiscard]] D7ProductionPolicyStatusV1 build_d7_production_policy_v1(
    D7ProductionPolicyV1& output) noexcept;
[[nodiscard]] std::uint64_t compute_d7_cutset_policy_digest_v1(
    const D7CutsetPolicyV1& policy) noexcept;
[[nodiscard]] std::uint64_t compute_d7_production_policy_digest_v1(
    const D7ProductionPolicyV1& policy) noexcept;

struct D7ProgressionProposalV1 final {
  std::uint32_t version = kD7ProgressionProposalVersionV1;
  std::uint8_t predecessor_dimension = kD6PredecessorDimensionV1;
  std::uint8_t successor_dimension = kD7DimensionV1;
  std::uint64_t actor_identity = 0U;
  std::uint64_t predecessor_d6_canonical_hash = 0U;
  std::uint64_t predecessor_d6_session_image_digest = 0U;
  std::uint64_t predecessor_d6_proposal_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt
      predecessor_d6_migration{};
  std::array<std::byte, 32U> predecessor_d6_wire_sha256{};
  persistence::migrations::high_dimensions::MigrationReceipt migration{};
  std::uint64_t successor_policy_digest = 0U;
  std::uint64_t successor_policy_evidence_head = 0U;
  std::uint64_t successor_schema_digest = 0U;
  std::uint64_t successor_start_node_id = 0U;
  std::uint64_t successor_objective_node_id = 0U;
  D7CutsetPolicyV1 cutsets{};
  high_dimensions::HighDimensionSubstrateEvidence substrate{};
  high_dimensions::HighDimensionExternalAttestation predecessor_attestation{};
  std::uint64_t proposal_digest = 0U;
};

struct D7ProgressionRequestV1;
struct D7ProgressionBundleV1;
enum class D7ProgressionStatusV1 : std::uint8_t;
[[nodiscard]] D7ProgressionStatusV1 seal_d6_to_d7_v1(
    const D7ProgressionRequestV1& request,
    D7ProgressionBundleV1& output) noexcept;

// In-process admission capability. It is copyable with an admitted bundle but
// has no wire encoding and cannot be minted by decoded persistence fields.
// Cold recovery must reconstruct/admit D6 and invoke the product sealer again.
class D7ProgressionAdmissionV1 final {
 public:
  constexpr D7ProgressionAdmissionV1() noexcept = default;
  [[nodiscard]] bool matches(const D7ProgressionProposalV1& proposal,
                             std::span<const std::byte> predecessor_wire) const
      noexcept;

 private:
  friend D7ProgressionStatusV1 seal_d6_to_d7_v1(
      const D7ProgressionRequestV1&, D7ProgressionBundleV1&) noexcept;
  std::uint32_t version_ = 0U;
  std::uint64_t proposal_digest_ = 0U;
  std::uint64_t predecessor_canonical_hash_ = 0U;
  std::array<std::byte, 32U> predecessor_wire_sha256_{};
};

struct D7ProgressionBundleV1 final {
  D7ProgressionProposalV1 proposal{};
  std::vector<std::byte> predecessor_d6_wire{};
  persistence::migrations::high_dimensions::MigrationResult migration{};
  D7ProgressionAdmissionV1 admission{};
};

// Canonical predecessor facts independently derived from an exact LWD6 wire.
// Both live cutover and durable D7 admission use this one decoder/binder so a
// transport codec cannot drift from campaign trust checks.
struct D7PredecessorD6IdentityV1 final {
  std::uint64_t canonical_hash = 0U;
  std::uint64_t session_image_digest = 0U;
  std::uint64_t proposal_digest = 0U;
  persistence::migrations::high_dimensions::MigrationReceipt migration{};
  std::uint64_t tick = 0U;
  std::uint64_t actor_identity = 0U;
  std::uint64_t node_id = 0U;
  std::array<std::int64_t, universe::kAxisCapacity> axes{};
  std::uint64_t session_head = 0U;
  std::uint64_t inherited_energy = 0U;
  std::uint64_t inherited_cooldown_until_tick = 0U;
};

[[nodiscard]] bool admit_d7_predecessor_d6_wire_v1(
    std::span<const std::byte> wire, const D7ProgressionProposalV1& proposal,
    D7PredecessorD6IdentityV1& output);

struct D7ProgressionRequestV1 final {
  const ::latticewake::sim::Simulation* d6_simulation = nullptr;
  std::span<const std::byte> predecessor_d6_wire{};
  const std::atomic_bool* cancel_requested = nullptr;
  std::uint64_t cancel_after_work_units = 0U;
  std::uint16_t worker_count_hint = 1U;
};

enum class D7ProgressionStatusV1 : std::uint8_t {
  Sealed = 0U,
  Cancelled,
  InvalidRequest,
  D6NotActive,
  D6ObjectiveIncomplete,
  InvalidD6Wire,
  D6WireStateMismatch,
  InvalidProductionPolicy,
  InvalidMigration,
  InvalidSubstrate,
  WorkBudgetExceeded,
  AllocationFailure,
};

[[nodiscard]] std::uint64_t compute_d7_progression_proposal_digest_v1(
    const D7ProgressionProposalV1& proposal) noexcept;

// This is the only product proposal builder.  It accepts a live D6 authority
// and the exact durable D6 bytes, derives the current D6 SAV-004 source from
// their common state, migrates one dimension, and publishes all owned bytes
// together.  Output is unchanged on every failure.
static_assert(sizeof(D7ProgressionProposalV1) <=
              kMaximumD7ProgressionProposalBytesV1);

}  // namespace latticewake::sim::progression::d7::v1
