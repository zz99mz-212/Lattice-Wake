#pragma once

#include "sim/state/mixed_resident/mixed_resident_state_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::tick::mixed_resident {

// Pure fixed-tick proposal contract. It has no Simulation dependency and is
// deliberately not a second mutable authority: Simulation independently
// revalidates and commits the complete proposal at its fixed-tick boundary.
constexpr std::uint32_t kMixedResidentTickContractVersionV1 = 1U;
constexpr std::size_t kMixedResidentTickActiveLaneCountV1 = 7U;
constexpr std::size_t kMixedResidentTickLaneCapacityV1 = 8U;
constexpr std::uint8_t kMixedResidentTickReservedLaneV1 = 7U;
constexpr std::uint16_t kMixedResidentTickMinimumWorkV1 = 120U;
constexpr std::uint16_t kMixedResidentTickMaximumWorkV1 = 192U;

enum class MixedResidentTickStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  InvalidRequest,
  DeadlineExceeded,
  WorkCeilingExceeded,
  StaleOrForgedState,
  StaleOrForgedReceipt,
  StaleAuthorityHeads,
  IdentityOrDoctrineMismatch,
  IllegalWayfarerCommand,
  IllegalFallbackIntent,
  ReservedLaneUsed,
  ArithmeticOverflow,
  BossPhaseLaundering,
  InvalidProposal,
};

// The values are an explicit legal-intent vocabulary for this proposal only;
// they are not a public C ABI and do not submit a Simulation command.
enum class MixedResidentIntentV1 : std::uint8_t {
  Hold = 0U,
  WayfarerCommand,
  AlliedSupport,
  HostilePressure,
  ChampionCounter,
  EchoMorph,
  BossTelegraph,
  BossCommit,
  BossRetired,
};

enum class MixedResidentWayfarerCommandKindV1 : std::uint8_t {
  Hold = 0U,
  Step,
  Strike,
  Guard,
};

struct MixedResidentTickAuthorityV1 final {
  state::mixed_resident::MixedResidentImportContextV1 state_context{};
  std::uint64_t configuration_head = 0U;
  std::uint64_t law_head = 0U;
  std::uint64_t content_head = 0U;
  std::uint64_t doctrine_head = 0U;
  std::uint64_t law_identity = 0U;
  std::array<std::uint8_t, 8U> reserved{};
};

// The state only carries binding heads.  The separate exact identity pins
// prevent a same-head caller from substituting a different content/doctrine
// pair during proposal admission.
struct MixedResidentDoctrineContentPinV1 final {
  std::uint64_t content_identity = 0U;
  std::uint64_t doctrine_identity = 0U;
  std::uint64_t content_head = 0U;
  std::uint64_t doctrine_head = 0U;
  std::uint8_t lane = 0U;
  std::array<std::uint8_t, 7U> reserved{};
};

struct MixedResidentWayfarerCommandV1 final {
  std::uint64_t issuer_sequence = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t doctrine_identity = 0U;
  std::array<std::int8_t, 4U> axis_delta{};
  MixedResidentWayfarerCommandKindV1 kind =
      MixedResidentWayfarerCommandKindV1::Hold;
  std::array<std::uint8_t, 7U> reserved{};
};

// Inputs may arrive in any array order.  `lane` is the authority; worker_hint
// is intentionally ignored by canonical processing and receipt encoding.
struct MixedResidentFallbackInputV1 final {
  std::uint64_t content_identity = 0U;
  std::uint64_t doctrine_identity = 0U;
  std::uint64_t deterministic_fallback_identity = 0U;
  std::uint8_t lane = 0U;
  std::uint8_t worker_hint = 0U;
  MixedResidentIntentV1 intent = MixedResidentIntentV1::Hold;
  std::array<std::uint8_t, 5U> reserved{};
};

struct MixedResidentTickRequestV1 final {
  const state::mixed_resident::MixedResidentStateV1* state = nullptr;
  const state::mixed_resident::MixedResidentValidationReceiptV1* state_receipt = nullptr;
  MixedResidentTickAuthorityV1 authority{};
  std::array<MixedResidentDoctrineContentPinV1,
             kMixedResidentTickActiveLaneCountV1> pins{};
  MixedResidentWayfarerCommandV1 wayfarer_command{};
  std::array<MixedResidentFallbackInputV1,
             kMixedResidentTickActiveLaneCountV1> fallbacks{};
  std::uint64_t tick = 0U;
  std::uint64_t deadline_tick = 0U;
  std::uint16_t work_ceiling = 0U;
  std::uint8_t cancellation_requested = 0U;
  std::array<std::uint8_t, 5U> reserved{};
};

struct MixedResidentLaneWitnessV1 final {
  std::uint64_t stable_identity = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t doctrine_identity = 0U;
  std::uint64_t event_digest = 0U;
  std::uint32_t health_before = 0U;
  std::uint32_t health_after = 0U;
  std::uint8_t lane = 0U;
  MixedResidentIntentV1 admitted_intent = MixedResidentIntentV1::Hold;
  std::uint8_t contact = 0U;
  std::uint8_t boss_phase_before = 0U;  // 0 retired, 1 telegraph, 2 commit
  std::uint8_t boss_phase_after = 0U;
  std::array<std::uint8_t, 3U> reserved{};
};

struct MixedResidentTickReceiptV1 final {
  std::uint32_t contract_version = kMixedResidentTickContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  std::uint64_t source_state_digest = 0U;
  std::uint64_t source_receipt_digest = 0U;
  std::uint64_t next_state_digest = 0U;
  std::uint64_t authority_digest = 0U;
  std::uint64_t tick = 0U;
  std::uint16_t work_units = 0U;
  std::uint8_t active_lane_count = 0U;
  std::uint8_t reserved_lane = 0U;
  std::array<std::uint8_t, 4U> reserved{};
};

struct MixedResidentTickProposalV1 final {
  state::mixed_resident::MixedResidentStateV1 next_state{};
  MixedResidentTickReceiptV1 receipt{};
  std::array<MixedResidentLaneWitnessV1, kMixedResidentTickLaneCapacityV1> witnesses{};
};

[[nodiscard]] MixedResidentTickStatusV1 validate_mixed_resident_tick_proposal_v1(
    const MixedResidentTickProposalV1& proposal) noexcept;
[[nodiscard]] MixedResidentTickStatusV1 propose_mixed_resident_tick_v1(
    const MixedResidentTickRequestV1& request,
    MixedResidentTickProposalV1& output) noexcept;

static_assert(std::is_trivially_copyable_v<MixedResidentTickRequestV1>);
static_assert(std::is_trivially_copyable_v<MixedResidentTickProposalV1>);
static_assert(sizeof(MixedResidentTickProposalV1) <= 16U * 1024U);

}  // namespace latticewake::sim::tick::mixed_resident
