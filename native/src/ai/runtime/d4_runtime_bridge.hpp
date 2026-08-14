#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "ai/command_admission/command_admission.hpp"
#include "ai/policy/policy.hpp"
#include "content/catalog/catalog.hpp"
#include "sim/checkpoint/canonical_state.hpp"

namespace latticewake::ai::runtime {

// AI-RT-D4-001 is a source-local composition contract. It reads a copied
// CanonicalBaseState and emits a candidate; it has no Simulation pointer and
// cannot publish canonical mutation.
constexpr std::uint32_t kD4RuntimeBridgeContractVersion = 1;
constexpr std::uint32_t kCanonicalActorAdmissionContractVersion = 1;
constexpr std::size_t kMaximumRuntimeActors = 2;
constexpr std::size_t kMaximumRuntimeEdges = 0;
constexpr std::size_t kMaximumRuntimeWeather = 0;
constexpr std::size_t kMaximumRuntimeObjectives = 1;
constexpr std::size_t kMaximumRuntimeIntents = 1;
constexpr std::size_t kMaximumRuntimeReceiptBytes = 512;

enum class D4RuntimeIdentity : std::uint8_t {
  PlayerChampion = 1,
  ResidentGhost,
  EnemyChampion,
  AnchorBoss,
};

struct D4RuntimeIdentityDescriptor final {
  D4RuntimeIdentity identity = D4RuntimeIdentity::PlayerChampion;
  content::catalog::EntryCategory category =
      content::catalog::EntryCategory::Unknown;
  policy::PolicyIdentity policy = policy::PolicyIdentity::PathfinderRouteWarden;
  std::string_view content_id{};
  std::uint64_t canonical_content_identity = 0;
  policy::StableActorId resident_actor{};
  bool content_admitted = false;
  bool resident = false;
};

// This dependency must be copied from the canonical resident-command
// authority, not inferred from a policy result. The bridge can form and encode
// a translation candidate without it, but it will never mark that candidate
// safe for Simulation submission. The receipt binds the exact stable actor,
// resident issuer lane, canonical hash, and next identity-bound issuer head.
struct CanonicalActorAdmission final {
  std::uint32_t contract_version = kCanonicalActorAdmissionContractVersion;
  std::uint64_t canonical_hash = 0;
  policy::StableActorId actor{};
  std::uint32_t issuer_id = 0;
  std::uint32_t actor_id = 0;
  std::uint64_t next_issuer_sequence = 0;
  bool admitted = false;
};

struct RuntimeRequest final {
  D4RuntimeIdentity identity = D4RuntimeIdentity::ResidentGhost;
  CanonicalActorAdmission actor_admission{};
  std::uint64_t deadline_universe_tick = 0;
  std::uint64_t work_budget_units = 0;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
  std::uint32_t logical_worker_count = 1;
  hpc::JobId job_id = 0;
  std::uint64_t job_submission_sequence = 0;
  std::array<hpc::ExecutorRef, hpc::kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 0;
  hpc::ExecutorRef scalar_fallback{};
};

enum class RuntimeStatus : std::uint8_t {
  Ready = 0,
  InvalidCanonicalCopy,
  InvalidContentCatalog,
  UnknownIdentity,
  ContentIdentityMissing,
  NonResidentIdentity,
  ResidentActorMissing,
  IssuerSequenceOverflow,
  PolicyRejected,
  WorkerParityMismatch,
  SchedulerRejected,
  CommandAdmissionRejected,
  CanonicalActorAdmissionRequired,
  InvalidCanonicalActorAdmission,
};

struct RuntimeOperationCounts final {
  std::uint64_t canonical_actor_slots_examined = 0;
  std::uint64_t observation_records = 0;
  std::uint64_t policy_records_examined = 0;
  std::uint64_t command_replay_records_examined = 0;
};

struct RuntimeReceipt final {
  RuntimeStatus status = RuntimeStatus::InvalidCanonicalCopy;
  D4RuntimeIdentityDescriptor identity{};
  policy::ObservationHeads heads{};
  std::uint64_t source_state_digest = 0;
  std::uint64_t source_canonical_hash = 0;
  std::uint64_t next_issuer_sequence = 0;
  policy::DecisionReceipt decision{};
  policy::PolicyJobPlan scheduler_plan{};
  command_admission::CommandAdmissionReceipt command_admission{};
  sim::Command candidate{};
  std::uint64_t command_admission_receipt_digest = 0;
  RuntimeOperationCounts operations{};
  bool worker_parity_verified = false;
  bool candidate_ready = false;
  bool simulation_submission_ready = false;
};

enum class WaitFallbackStatus : std::uint8_t {
  Ready = 0,
  InvalidCanonicalCopy,
  InvalidContentCatalog,
  ResidentActorMissing,
  IssuerSequenceOverflow,
};

struct WaitFallbackReceipt final {
  WaitFallbackStatus status = WaitFallbackStatus::InvalidCanonicalCopy;
  std::uint64_t source_canonical_hash = 0;
  policy::StableActorId actor{};
  sim::Command command{};
  bool simulation_submission_ready = false;
};

enum class EncodingStatus : std::uint8_t {
  Ready = 0,
  InvalidValue,
  BufferTooSmall,
};

struct EncodingReceipt final {
  EncodingStatus status = EncodingStatus::InvalidValue;
  std::size_t bytes_written = 0;
  std::uint64_t digest = 0;
};

// Resolves the bounded authored identity and, where one exists, its exact
// resident stable actor from a copied canonical image. It performs no policy
// work and retains neither argument.
[[nodiscard]] D4RuntimeIdentityDescriptor describe_d4_identity(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog,
    D4RuntimeIdentity identity) noexcept;

// O(E + A + W + O) with E=0, A<=2, W=0, O<=1 for this live bridge. The
// Counterfold resident telegraphs and commits only its exact observed
// objective; the player resident receives the intervening Guard opportunity.
// The scalar policy is replayed at logical worker counts 1/2/4; completion
// order cannot affect the selected candidate. All storage is fixed-capacity.
[[nodiscard]] RuntimeReceipt decide_d4_command_candidate(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog,
    const RuntimeRequest &request) noexcept;

// Deterministic non-policy fallback for the live composer. It derives only an
// actor-1 Wait from the copied canonical resident identity and next issuer
// head. Simulation still performs the final batch admission and is the only
// mutation authority.
[[nodiscard]] WaitFallbackReceipt make_d4_wait_fallback(
    const sim::checkpoint::CanonicalBaseState &state,
    const content::catalog::Catalog &catalog) noexcept;

// Packed little-endian semantic receipt. Failed encoding leaves output intact.
[[nodiscard]] EncodingReceipt encode_runtime_receipt_le(
    const RuntimeReceipt &receipt, std::span<std::byte> output) noexcept;

} // namespace latticewake::ai::runtime
