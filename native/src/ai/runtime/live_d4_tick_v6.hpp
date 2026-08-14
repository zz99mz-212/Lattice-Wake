#pragma once

#include <array>
#include <cstdint>

#include "ai/runtime/d4_runtime_bridge.hpp"
#include "arena/simulation.h"
#include "content/catalog/catalog.hpp"
#include "sim/tick/simulation.hpp"

namespace latticewake::ai::runtime {

constexpr std::uint32_t kLiveD4GhostAiTickContractVersionV6 = 6;
constexpr std::uint64_t kLiveD4GhostAiPolicyIdentityV6 =
    UINT64_C(0x4149344454475636); // AI4DTGV6

struct LiveD4GhostAiConfigV6 final {
  std::uint32_t contract_version = kLiveD4GhostAiTickContractVersionV6;
  std::uint64_t policy_identity = kLiveD4GhostAiPolicyIdentityV6;
  std::uint64_t expected_catalog_digest = 0;
  // Two resident actors, one observable objective, and one legal intent.
  // This is an exact fixed D4 bound, not a hardware-facing cap.
  std::uint64_t work_budget_units = 4;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
  std::uint32_t logical_worker_count = 1;
  hpc::JobId job_id = 1;
  std::array<hpc::ExecutorRef, hpc::kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 1;
  hpc::ExecutorRef scalar_fallback{hpc::ExecutorId::ScalarCpu, 1};
};

enum class LiveD4GhostAiTickStatusV6 : std::uint8_t {
  PolicyCommandCommitted = 0,
  FallbackCommandCommitted,
  InvalidHandle,
  NotEnabled,
  InvalidConfiguration,
  CanonicalCopyUnavailable,
  StaleExpectedCanonicalHash,
  CommandBatchFull,
  GhostIssuerConflict,
  FallbackUnavailable,
  TickRejected,
};

struct LiveD4GhostAiTickRequestV6 final {
  // Zero accepts the canonical hash copied under the handle lock. A nonzero
  // value is a caller-side stale-source guard and never changes policy input.
  std::uint64_t expected_canonical_hash = 0;
};

struct LiveD4GhostAiTickReceiptV6 final {
  LiveD4GhostAiTickStatusV6 status =
      LiveD4GhostAiTickStatusV6::NotEnabled;
  std::uint32_t contract_version = kLiveD4GhostAiTickContractVersionV6;
  std::uint64_t policy_identity = 0;
  std::uint64_t catalog_digest = 0;
  std::uint64_t source_canonical_hash = 0;
  std::uint64_t source_state_digest = 0;
  std::uint64_t source_tick = 0;
  std::uint64_t work_budget_units = 0;
  std::uint64_t operations_examined = 0;
  std::uint32_t caller_command_count = 0;
  std::uint32_t submitted_command_count = 0;
  bool used_policy_command = false;
  bool used_wait_fallback = false;
  RuntimeReceipt policy{};
  WaitFallbackReceipt fallback{};
  sim::TickReceipt tick{};
};

// Copies the admitted catalog into handle-owned immutable configuration. This
// opt-in is allocation-bearing but never advances Simulation or alters v1-v5
// behavior for handles that do not opt in.
[[nodiscard]] arena_result enable_live_d4_ghost_ai_v6(
    arena_simulation_handle handle, const content::catalog::Catalog &catalog,
    const LiveD4GhostAiConfigV6 &config) noexcept;

// Composes caller commands and one ghost command under the registry lock.
// Pending commands survive preflight failures; after Simulation admission is
// attempted they follow the existing consume-on-advance handle contract.
[[nodiscard]] LiveD4GhostAiTickReceiptV6 advance_live_d4_ghost_ai_tick_v6(
    arena_simulation_handle handle,
    const LiveD4GhostAiTickRequestV6 &request = {}) noexcept;

} // namespace latticewake::ai::runtime
