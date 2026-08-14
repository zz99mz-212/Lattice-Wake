#pragma once

#include "sim/encounter/runtime/d4_mixed_encounter_admission_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::encounter::runtime {

// POP-D4-005D is a pure proposal boundary.  It does not submit an intent,
// advance a transit, or retain an ActorRoster pointer.  Canonical simulation
// must independently validate every eventual command against current state.
constexpr std::uint32_t kD4MixedEncounterSchedulerContractVersion = 1;
constexpr std::size_t kD4MixedEncounterScheduleCapacity = 8;
constexpr std::size_t kD4MixedEncounterScheduledRoleCount = 7;
constexpr std::uint16_t kD4MixedObservationWorkUnitsPerRole = 16;
constexpr std::uint16_t kD4MixedObservationWorkUnitsTotal =
    kD4MixedObservationWorkUnitsPerRole * kD4MixedEncounterScheduledRoleCount;

enum class D4MixedEncounterSchedulerStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidArgument,
  InvalidAdmission,
  StaleHead,
  InvalidIdentity,
  InvalidLane,
  ReservedLaneUsed,
  RetiredBossComponent,
  InvalidObservation,
  WorkBudgetExceeded,
  InvalidEligibility,
  InsufficientDoctrineDiversity,
  NonCanonicalDigest,
  InvalidSchedule,
};

// These are not gameplay actions.  They are a bounded, opaque eligibility
// vocabulary for the future canonical command adapter.  ScalarHold is always
// present so failure or a missing policy cannot manufacture an action.
enum class D4MixedScalarIntentV1 : std::uint8_t {
  ScalarHold = 0,
  ScalarAdvance,
  ScalarGuard,
  ScalarSupport,
  ScalarProbe,
  ScalarBreak,
  ScalarRecover,
};

constexpr std::uint16_t d4_mixed_scalar_intent_bit(
    D4MixedScalarIntentV1 value) noexcept {
  return static_cast<std::uint16_t>(1U << static_cast<unsigned>(value));
}

constexpr std::uint16_t kD4MixedScalarIntentMask =
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarHold) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarAdvance) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarGuard) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarSupport) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarProbe) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarBreak) |
    d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarRecover);

// A source belongs to one fixed witness lane.  observation_digest is a
// caller-provided digest of bounded observation data; the observation itself
// remains outside this proposal and outside canonical state.
struct D4MixedEncounterScheduleSourceV1 final {
  actors::ActorId actor_id{};
  actors::StableActorIdentity stable_actor_identity{};
  std::uint64_t observed_transit_state_head = 0;
  std::uint64_t observed_issuer_sequence_head = 0;
  std::uint64_t observation_digest = 0;
  std::uint16_t eligible_scalar_intent_mask = 0;
  std::uint16_t observation_work_units = 0;
  std::uint8_t doctrine_id = 0;
  std::uint8_t boss_component_retired = 0;
  std::array<std::uint8_t, 6> reserved{};
};

struct D4MixedEncounterScheduleRequestV1 final {
  const D4MixedRuntimeAdmissionResultV1 *admission = nullptr;
  std::array<D4MixedEncounterScheduleSourceV1,
             kD4MixedEncounterScheduleCapacity>
      sources{};
  std::uint64_t scheduling_tick = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 7> reserved{};
};

struct D4MixedEncounterIntentEligibilityV1 final {
  std::uint64_t stable_identity = 0;
  std::uint64_t observed_transit_state_head = 0;
  std::uint64_t observed_issuer_sequence_head = 0;
  std::uint64_t observation_digest = 0;
  actors::ActorId actor_id{};
  std::uint16_t eligible_scalar_intent_mask = 0;
  std::uint16_t observation_work_units = 0;
  std::uint32_t scalar_order_key = 0;
  std::uint8_t schedule_ordinal = 0;
  std::uint8_t witness_lane = 0;
  std::uint8_t doctrine_id = 0;
  actors::population::D4MixedRoleV1 role =
      actors::population::D4MixedRoleV1::Wayfarer;
  D4MixedScalarIntentV1 deterministic_fallback =
      D4MixedScalarIntentV1::ScalarHold;
  std::array<std::uint8_t, 3> reserved{};
};

struct D4MixedEncounterScheduleReceiptV1 final {
  std::uint32_t contract_version = kD4MixedEncounterSchedulerContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t admission_digest = 0;
  std::uint64_t encounter_identity = 0;
  std::uint64_t scheduling_tick = 0;
  std::uint16_t retained_bytes = 0;
  std::uint16_t observation_work_units = 0;
  std::uint8_t scheduled_role_count = 0;
  std::uint8_t distinct_doctrine_count = 0;
  std::uint8_t reserved_lane = 0;
  std::array<std::uint8_t, 5> reserved{};
};

struct D4MixedEncounterScheduleResultV1 final {
  std::array<D4MixedEncounterIntentEligibilityV1,
             kD4MixedEncounterScheduleCapacity>
      schedule{};
  D4MixedEncounterScheduleReceiptV1 receipt{};
};

[[nodiscard]] D4MixedEncounterSchedulerStatusV1
propose_d4_mixed_encounter_schedule(
    const D4MixedEncounterScheduleRequestV1 &request,
    D4MixedEncounterScheduleResultV1 &output) noexcept;
[[nodiscard]] D4MixedEncounterSchedulerStatusV1
validate_d4_mixed_encounter_schedule(
    const D4MixedEncounterScheduleResultV1 &result) noexcept;

static_assert(std::is_trivially_copyable_v<D4MixedEncounterScheduleSourceV1>);
static_assert(std::is_trivially_copyable_v<D4MixedEncounterScheduleRequestV1>);
static_assert(
    std::is_trivially_copyable_v<D4MixedEncounterIntentEligibilityV1>);
static_assert(
    std::is_trivially_copyable_v<D4MixedEncounterScheduleReceiptV1>);
static_assert(std::is_trivially_copyable_v<D4MixedEncounterScheduleResultV1>);
static_assert(sizeof(D4MixedEncounterScheduleResultV1) <= 4U * 1024U);

} // namespace latticewake::sim::encounter::runtime
