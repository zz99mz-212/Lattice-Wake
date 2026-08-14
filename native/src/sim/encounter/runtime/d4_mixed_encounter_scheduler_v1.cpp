#include "sim/encounter/runtime/d4_mixed_encounter_scheduler_v1.hpp"

#include <array>

namespace latticewake::sim::encounter::runtime {
namespace {
constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;
constexpr std::uint8_t kMinimumDistinctDoctrines = 4U;

void mix_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T>
void mix(std::uint64_t &hash, T value) noexcept {
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0; index < sizeof(normalized); ++index) {
    mix_byte(hash, static_cast<std::uint8_t>(normalized >> (index * 8U)));
  }
}

template <typename T, std::size_t N>
[[nodiscard]] bool all_zero(const std::array<T, N> &values) noexcept {
  for (const auto value : values) {
    if (value != T{}) return false;
  }
  return true;
}

[[nodiscard]] bool valid_role(actors::population::D4MixedRoleV1 role) noexcept {
  return static_cast<unsigned>(role) <=
         static_cast<unsigned>(actors::population::D4MixedRoleV1::BossComponentB);
}

[[nodiscard]] bool valid_fallback(D4MixedScalarIntentV1 value) noexcept {
  return static_cast<unsigned>(value) <=
         static_cast<unsigned>(D4MixedScalarIntentV1::ScalarRecover);
}

[[nodiscard]] std::uint32_t scalar_order_key(std::uint64_t admission_digest,
                                              std::uint64_t scheduling_tick,
                                              std::uint64_t stable_identity,
                                              std::uint8_t witness_lane,
                                              std::uint8_t doctrine_id) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, admission_digest);
  mix(hash, scheduling_tick);
  mix(hash, stable_identity);
  mix(hash, witness_lane);
  mix(hash, doctrine_id);
  return static_cast<std::uint32_t>((hash >> 32U) ^ hash);
}

[[nodiscard]] bool comes_before(const D4MixedEncounterIntentEligibilityV1 &left,
                                const D4MixedEncounterIntentEligibilityV1 &right) noexcept {
  if (left.scalar_order_key != right.scalar_order_key) {
    return left.scalar_order_key < right.scalar_order_key;
  }
  if (left.stable_identity != right.stable_identity) {
    return left.stable_identity < right.stable_identity;
  }
  return left.witness_lane < right.witness_lane;
}

void mix_entry(std::uint64_t &hash,
               const D4MixedEncounterIntentEligibilityV1 &entry) noexcept {
  mix(hash, entry.stable_identity);
  mix(hash, entry.observed_transit_state_head);
  mix(hash, entry.observed_issuer_sequence_head);
  mix(hash, entry.observation_digest);
  mix(hash, entry.actor_id.slot);
  mix(hash, entry.actor_id.generation);
  mix(hash, entry.eligible_scalar_intent_mask);
  mix(hash, entry.observation_work_units);
  mix(hash, entry.scalar_order_key);
  mix(hash, entry.schedule_ordinal);
  mix(hash, entry.witness_lane);
  mix(hash, entry.doctrine_id);
  mix(hash, entry.role);
  mix(hash, entry.deterministic_fallback);
  for (const auto byte : entry.reserved) mix(hash, byte);
}

[[nodiscard]] std::uint64_t digest_result(
    const D4MixedEncounterScheduleResultV1 &value) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const auto &entry : value.schedule) mix_entry(hash, entry);
  const auto &receipt = value.receipt;
  mix(hash, receipt.contract_version);
  mix(hash, receipt.canonical_size);
  mix(hash, receipt.admission_digest);
  mix(hash, receipt.encounter_identity);
  mix(hash, receipt.scheduling_tick);
  mix(hash, receipt.retained_bytes);
  mix(hash, receipt.observation_work_units);
  mix(hash, receipt.scheduled_role_count);
  mix(hash, receipt.distinct_doctrine_count);
  mix(hash, receipt.reserved_lane);
  for (const auto byte : receipt.reserved) mix(hash, byte);
  return hash;
}

[[nodiscard]] bool empty_entry(
    const D4MixedEncounterIntentEligibilityV1 &value) noexcept {
  const D4MixedEncounterIntentEligibilityV1 empty{};
  return value.stable_identity == empty.stable_identity &&
         value.observed_transit_state_head == empty.observed_transit_state_head &&
         value.observed_issuer_sequence_head == empty.observed_issuer_sequence_head &&
         value.observation_digest == empty.observation_digest &&
         value.actor_id == empty.actor_id &&
         value.eligible_scalar_intent_mask == empty.eligible_scalar_intent_mask &&
         value.observation_work_units == empty.observation_work_units &&
         value.scalar_order_key == empty.scalar_order_key &&
         value.schedule_ordinal == empty.schedule_ordinal &&
         value.witness_lane == empty.witness_lane &&
         value.doctrine_id == empty.doctrine_id && value.role == empty.role &&
         value.deterministic_fallback == empty.deterministic_fallback &&
         all_zero(value.reserved);
}

[[nodiscard]] bool empty_source(
    const D4MixedEncounterScheduleSourceV1 &value) noexcept {
  const D4MixedEncounterScheduleSourceV1 empty{};
  return value.actor_id == empty.actor_id &&
         value.stable_actor_identity == empty.stable_actor_identity &&
         value.observed_transit_state_head == empty.observed_transit_state_head &&
         value.observed_issuer_sequence_head == empty.observed_issuer_sequence_head &&
         value.observation_digest == empty.observation_digest &&
         value.eligible_scalar_intent_mask == empty.eligible_scalar_intent_mask &&
         value.observation_work_units == empty.observation_work_units &&
         value.doctrine_id == empty.doctrine_id &&
         value.boss_component_retired == empty.boss_component_retired &&
         all_zero(value.reserved);
}

[[nodiscard]] D4MixedEncounterSchedulerStatusV1 validate_source(
    const D4MixedEncounterScheduleSourceV1 &source,
    const D4MixedRuntimeBindingV1 &binding, std::size_t witness_lane) noexcept {
  if (!all_zero(source.reserved)) {
    return D4MixedEncounterSchedulerStatusV1::InvalidObservation;
  }
  if (source.actor_id != binding.actor_id ||
      source.stable_actor_identity != binding.stable_actor_identity ||
      source.observed_transit_state_head != binding.transit_state_head ||
      source.observed_issuer_sequence_head != binding.issuer_sequence_head) {
    return D4MixedEncounterSchedulerStatusV1::StaleHead;
  }
  if (binding.actor_id.slot != witness_lane || binding.transit_lane != witness_lane ||
      binding.issuer_lane != witness_lane) {
    return D4MixedEncounterSchedulerStatusV1::InvalidLane;
  }
  if (source.observation_digest == 0U || source.doctrine_id == 0U ||
      source.boss_component_retired > 1U) {
    return D4MixedEncounterSchedulerStatusV1::InvalidObservation;
  }
  if (source.observation_work_units == 0U ||
      source.observation_work_units > kD4MixedObservationWorkUnitsPerRole) {
    return D4MixedEncounterSchedulerStatusV1::WorkBudgetExceeded;
  }
  if ((source.eligible_scalar_intent_mask & ~kD4MixedScalarIntentMask) != 0U ||
      (source.eligible_scalar_intent_mask &
       d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarHold)) == 0U) {
    return D4MixedEncounterSchedulerStatusV1::InvalidEligibility;
  }
  if (witness_lane >= 5U && source.boss_component_retired != 0U) {
    return D4MixedEncounterSchedulerStatusV1::RetiredBossComponent;
  }
  if (witness_lane < 5U && source.boss_component_retired != 0U) {
    return D4MixedEncounterSchedulerStatusV1::InvalidObservation;
  }
  return D4MixedEncounterSchedulerStatusV1::Ready;
}

} // namespace

D4MixedEncounterSchedulerStatusV1 validate_d4_mixed_encounter_schedule(
    const D4MixedEncounterScheduleResultV1 &result) noexcept {
  const auto &receipt = result.receipt;
  if (receipt.contract_version != kD4MixedEncounterSchedulerContractVersion ||
      receipt.canonical_size != sizeof(receipt) ||
      receipt.canonical_digest != digest_result(result)) {
    return D4MixedEncounterSchedulerStatusV1::NonCanonicalDigest;
  }
  if (receipt.admission_digest == 0U || receipt.encounter_identity == 0U ||
      receipt.retained_bytes != sizeof(result) ||
      receipt.observation_work_units == 0U ||
      receipt.observation_work_units > kD4MixedObservationWorkUnitsTotal ||
      receipt.scheduled_role_count != kD4MixedEncounterScheduledRoleCount ||
      receipt.distinct_doctrine_count < kMinimumDistinctDoctrines ||
      receipt.distinct_doctrine_count > kD4MixedEncounterScheduledRoleCount ||
      receipt.reserved_lane != kD4MixedEncounterScheduledRoleCount ||
      !all_zero(receipt.reserved)) {
    return D4MixedEncounterSchedulerStatusV1::InvalidSchedule;
  }

  std::uint16_t total_work = 0U;
  std::array<bool, kD4MixedEncounterScheduledRoleCount> seen_lanes{};
  std::array<bool, 256> seen_doctrines{};
  std::uint8_t doctrine_count = 0U;
  for (std::size_t index = 0; index < kD4MixedEncounterScheduledRoleCount; ++index) {
    const auto &entry = result.schedule[index];
    if (entry.stable_identity == 0U || entry.actor_id.generation == 0U ||
        entry.actor_id.slot >= kD4MixedEncounterScheduledRoleCount ||
        entry.witness_lane >= kD4MixedEncounterScheduledRoleCount ||
        entry.witness_lane != entry.actor_id.slot ||
        entry.schedule_ordinal != index || entry.doctrine_id == 0U ||
        !valid_role(entry.role) ||
        entry.role != static_cast<actors::population::D4MixedRoleV1>(entry.witness_lane) ||
        entry.observed_transit_state_head == 0U ||
        entry.observed_issuer_sequence_head == 0U || entry.observation_digest == 0U ||
        entry.observation_work_units == 0U ||
        entry.observation_work_units > kD4MixedObservationWorkUnitsPerRole ||
        (entry.eligible_scalar_intent_mask & ~kD4MixedScalarIntentMask) != 0U ||
        (entry.eligible_scalar_intent_mask &
         d4_mixed_scalar_intent_bit(D4MixedScalarIntentV1::ScalarHold)) == 0U ||
        entry.deterministic_fallback != D4MixedScalarIntentV1::ScalarHold ||
        !valid_fallback(entry.deterministic_fallback) || !all_zero(entry.reserved)) {
      return D4MixedEncounterSchedulerStatusV1::InvalidSchedule;
    }
    if (seen_lanes[entry.witness_lane]) {
      return D4MixedEncounterSchedulerStatusV1::InvalidLane;
    }
    seen_lanes[entry.witness_lane] = true;
    if (entry.scalar_order_key !=
        scalar_order_key(receipt.admission_digest, receipt.scheduling_tick,
                         entry.stable_identity, entry.witness_lane,
                         entry.doctrine_id)) {
      return D4MixedEncounterSchedulerStatusV1::NonCanonicalDigest;
    }
    if (index != 0U && comes_before(entry, result.schedule[index - 1U])) {
      return D4MixedEncounterSchedulerStatusV1::InvalidSchedule;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      if (entry.stable_identity == result.schedule[prior].stable_identity ||
          entry.actor_id == result.schedule[prior].actor_id) {
        return D4MixedEncounterSchedulerStatusV1::InvalidIdentity;
      }
    }
    total_work = static_cast<std::uint16_t>(
        total_work + entry.observation_work_units);
    if (!seen_doctrines[entry.doctrine_id]) {
      seen_doctrines[entry.doctrine_id] = true;
      ++doctrine_count;
    }
  }
  if (total_work != receipt.observation_work_units ||
      doctrine_count != receipt.distinct_doctrine_count) {
    return D4MixedEncounterSchedulerStatusV1::InvalidSchedule;
  }
  for (std::size_t index = kD4MixedEncounterScheduledRoleCount;
       index < result.schedule.size(); ++index) {
    if (!empty_entry(result.schedule[index])) {
      return D4MixedEncounterSchedulerStatusV1::ReservedLaneUsed;
    }
  }
  return D4MixedEncounterSchedulerStatusV1::Ready;
}

D4MixedEncounterSchedulerStatusV1 propose_d4_mixed_encounter_schedule(
    const D4MixedEncounterScheduleRequestV1 &request,
    D4MixedEncounterScheduleResultV1 &output) noexcept {
  if (request.cancellation_requested > 1U) {
    return D4MixedEncounterSchedulerStatusV1::InvalidCancellation;
  }
  if (request.cancellation_requested != 0U) {
    return D4MixedEncounterSchedulerStatusV1::Cancelled;
  }
  if (!all_zero(request.reserved)) {
    return D4MixedEncounterSchedulerStatusV1::InvalidArgument;
  }
  if (request.admission == nullptr) {
    return D4MixedEncounterSchedulerStatusV1::InvalidArgument;
  }
  if (validate_d4_mixed_runtime_admission(*request.admission) !=
      D4MixedRuntimeAdmissionStatusV1::Ready) {
    return D4MixedEncounterSchedulerStatusV1::InvalidAdmission;
  }
  const auto &admission = *request.admission;
  if (!empty_source(request.sources[kD4MixedEncounterScheduledRoleCount])) {
    return D4MixedEncounterSchedulerStatusV1::ReservedLaneUsed;
  }

  std::uint16_t total_work = 0U;
  std::array<bool, 256> seen_doctrines{};
  std::uint8_t doctrine_count = 0U;
  for (std::size_t lane = 0; lane < kD4MixedEncounterScheduledRoleCount; ++lane) {
    const auto status = validate_source(request.sources[lane], admission.bindings[lane], lane);
    if (status != D4MixedEncounterSchedulerStatusV1::Ready) return status;
    total_work = static_cast<std::uint16_t>(
        total_work + request.sources[lane].observation_work_units);
    if (!seen_doctrines[request.sources[lane].doctrine_id]) {
      seen_doctrines[request.sources[lane].doctrine_id] = true;
      ++doctrine_count;
    }
  }
  if (total_work > kD4MixedObservationWorkUnitsTotal) {
    return D4MixedEncounterSchedulerStatusV1::WorkBudgetExceeded;
  }
  if (doctrine_count < kMinimumDistinctDoctrines) {
    return D4MixedEncounterSchedulerStatusV1::InsufficientDoctrineDiversity;
  }

  D4MixedEncounterScheduleResultV1 candidate{};
  for (std::size_t lane = 0; lane < kD4MixedEncounterScheduledRoleCount; ++lane) {
    const auto &source = request.sources[lane];
    const auto &binding = admission.bindings[lane];
    auto &entry = candidate.schedule[lane];
    entry.stable_identity = binding.source_stable_identity;
    entry.observed_transit_state_head = source.observed_transit_state_head;
    entry.observed_issuer_sequence_head = source.observed_issuer_sequence_head;
    entry.observation_digest = source.observation_digest;
    entry.actor_id = source.actor_id;
    entry.eligible_scalar_intent_mask = source.eligible_scalar_intent_mask;
    entry.observation_work_units = source.observation_work_units;
    entry.scalar_order_key = scalar_order_key(
        admission.receipt.canonical_digest, request.scheduling_tick,
        entry.stable_identity, static_cast<std::uint8_t>(lane), source.doctrine_id);
    entry.witness_lane = static_cast<std::uint8_t>(lane);
    entry.doctrine_id = source.doctrine_id;
    entry.role = binding.role;
  }
  // Seven entries make an insertion sort deterministic, fixed-cap, and free
  // of heap allocation.  The lane is retained, so ordering never rebinds it.
  for (std::size_t index = 1; index < kD4MixedEncounterScheduledRoleCount; ++index) {
    auto value = candidate.schedule[index];
    std::size_t cursor = index;
    while (cursor != 0U && comes_before(value, candidate.schedule[cursor - 1U])) {
      candidate.schedule[cursor] = candidate.schedule[cursor - 1U];
      --cursor;
    }
    candidate.schedule[cursor] = value;
  }
  for (std::size_t index = 0; index < kD4MixedEncounterScheduledRoleCount; ++index) {
    candidate.schedule[index].schedule_ordinal = static_cast<std::uint8_t>(index);
  }
  auto &receipt = candidate.receipt;
  receipt.admission_digest = admission.receipt.canonical_digest;
  receipt.encounter_identity = admission.receipt.encounter_identity;
  receipt.scheduling_tick = request.scheduling_tick;
  receipt.retained_bytes = static_cast<std::uint16_t>(sizeof(candidate));
  receipt.observation_work_units = total_work;
  receipt.scheduled_role_count = kD4MixedEncounterScheduledRoleCount;
  receipt.distinct_doctrine_count = doctrine_count;
  receipt.reserved_lane = kD4MixedEncounterScheduledRoleCount;
  receipt.canonical_size = static_cast<std::uint32_t>(sizeof(receipt));
  receipt.canonical_digest = digest_result(candidate);
  const auto status = validate_d4_mixed_encounter_schedule(candidate);
  if (status != D4MixedEncounterSchedulerStatusV1::Ready) return status;
  output = candidate;
  return D4MixedEncounterSchedulerStatusV1::Ready;
}

} // namespace latticewake::sim::encounter::runtime
