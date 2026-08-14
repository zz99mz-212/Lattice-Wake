#include "sim/tick/mixed_resident/mixed_resident_tick_v1.hpp"

#include <limits>

namespace latticewake::sim::tick::mixed_resident {
namespace {
namespace resident = state::mixed_resident;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Hash final {
  std::uint64_t value = kFnvOffset;
  std::uint32_t size = 0U;
  void byte(std::uint8_t input) noexcept { value = (value ^ input) * kFnvPrime; ++size; }
  void u64(std::uint64_t input) noexcept {
    for (std::uint32_t bit = 0U; bit < 64U; bit += 8U) byte(static_cast<std::uint8_t>(input >> bit));
  }
  void u32(std::uint32_t input) noexcept { u64(input); size -= 4U; }
};

template <std::size_t Count>
[[nodiscard]] bool zero(const std::array<std::uint8_t, Count>& value) noexcept {
  for (const auto byte : value) if (byte != 0U) return false;
  return true;
}

[[nodiscard]] bool add_u64(std::uint64_t value, std::uint64_t delta, std::uint64_t& output) noexcept {
  if (value > std::numeric_limits<std::uint64_t>::max() - delta) return false;
  output = value + delta;
  return true;
}
[[nodiscard]] bool add_i64(std::int64_t value, std::int8_t delta, std::int64_t& output) noexcept {
  if ((delta > 0 && value > std::numeric_limits<std::int64_t>::max() - delta) ||
      (delta < 0 && value < std::numeric_limits<std::int64_t>::min() - delta)) return false;
  output = value + delta;
  return true;
}
[[nodiscard]] bool add_u32(std::uint32_t value, std::uint32_t delta, std::uint32_t& output) noexcept {
  if (value > std::numeric_limits<std::uint32_t>::max() - delta) return false;
  output = value + delta;
  return true;
}
[[nodiscard]] bool cancelled(const MixedResidentTickRequestV1& request) noexcept {
  return request.cancellation_requested != 0U;
}

void hash_authority(Hash& hash, const MixedResidentTickAuthorityV1& value) noexcept {
  const auto& context = value.state_context;
  const auto& heads = context.expected_heads;
  hash.u64(heads.configuration_head); hash.u64(heads.content_catalog_head);
  hash.u64(heads.faction_catalog_head); hash.u64(heads.doctrine_catalog_head);
  hash.u64(heads.embodiment_catalog_head); hash.u64(heads.status_catalog_head);
  hash.u64(context.universe_id); hash.u64(context.world_id); hash.u64(context.axis_schema_digest);
  hash.u64(value.configuration_head); hash.u64(value.law_head); hash.u64(value.content_head);
  hash.u64(value.doctrine_head); hash.u64(value.law_identity);
  for (const auto byte : value.reserved) hash.byte(byte);
}
[[nodiscard]] std::uint64_t authority_digest(const MixedResidentTickAuthorityV1& value) noexcept {
  Hash hash{}; hash_authority(hash, value); return hash.value;
}

[[nodiscard]] bool equal_receipt(const resident::MixedResidentValidationReceiptV1& left,
                                  const resident::MixedResidentValidationReceiptV1& right) noexcept {
  return left.contract_version == right.contract_version && left.canonical_size == right.canonical_size &&
      left.canonical_digest == right.canonical_digest && left.status == right.status &&
      left.reserved == right.reserved && left.state_digest == right.state_digest &&
      left.context_digest == right.context_digest && left.work_units == right.work_units &&
      left.reserved1 == right.reserved1;
}
[[nodiscard]] bool valid_authority(const MixedResidentTickAuthorityV1& value) noexcept {
  const auto& heads = value.state_context.expected_heads;
  return zero(value.reserved) && value.configuration_head != 0U && value.law_head != 0U &&
      value.content_head != 0U && value.doctrine_head != 0U && value.law_identity != 0U &&
      value.configuration_head == heads.configuration_head && value.content_head == heads.content_catalog_head &&
      value.doctrine_head == heads.doctrine_catalog_head;
}
[[nodiscard]] bool legal_fallback(std::size_t lane, MixedResidentIntentV1 intent) noexcept {
  constexpr std::array<MixedResidentIntentV1, kMixedResidentTickActiveLaneCountV1> legal = {
      MixedResidentIntentV1::WayfarerCommand, MixedResidentIntentV1::AlliedSupport,
      MixedResidentIntentV1::HostilePressure, MixedResidentIntentV1::ChampionCounter,
      MixedResidentIntentV1::EchoMorph, MixedResidentIntentV1::BossTelegraph,
      MixedResidentIntentV1::BossTelegraph};
  return lane < legal.size() && intent == legal[lane];
}
[[nodiscard]] bool legal_wayfarer(const MixedResidentWayfarerCommandV1& command) noexcept {
  if (!zero(command.reserved) || command.content_identity == 0U || command.doctrine_identity == 0U) return false;
  for (const auto delta : command.axis_delta) if (delta < -1 || delta > 1) return false;
  if (command.kind == MixedResidentWayfarerCommandKindV1::Step) {
    bool moved = false;
    for (const auto delta : command.axis_delta) moved = moved || delta != 0;
    return moved;
  }
  for (const auto delta : command.axis_delta) if (delta != 0) return false;
  return command.kind == MixedResidentWayfarerCommandKindV1::Hold ||
      command.kind == MixedResidentWayfarerCommandKindV1::Strike ||
      command.kind == MixedResidentWayfarerCommandKindV1::Guard;
}
[[nodiscard]] bool contact(const resident::MixedResidentLaneV1& left,
                           const resident::MixedResidentLaneV1& right) noexcept {
  for (std::size_t axis = 0U; axis < 4U; ++axis) {
    const auto a = left.coordinate.axes[axis]; const auto b = right.coordinate.axes[axis];
    if ((a > b && static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b) > 1U) ||
        (b > a && static_cast<std::uint64_t>(b) - static_cast<std::uint64_t>(a) > 1U)) return false;
  }
  return true;
}
void decrease_health(resident::MixedResidentLaneV1& lane, std::uint32_t amount) noexcept {
  lane.health_status.current_health = lane.health_status.current_health > amount
      ? lane.health_status.current_health - amount : 0U;
}
[[nodiscard]] bool increase_health(resident::MixedResidentLaneV1& lane, std::uint32_t amount) noexcept {
  std::uint32_t next = 0U;
  if (!add_u32(lane.health_status.current_health, amount, next)) return false;
  lane.health_status.current_health = next > lane.health_status.maximum_health
      ? lane.health_status.maximum_health : next;
  return true;
}
[[nodiscard]] bool step_toward(std::int64_t& value, std::int64_t target) noexcept {
  if (value == target) return true;
  return add_i64(value, value < target ? 1 : -1, value);
}
[[nodiscard]] std::uint8_t boss_phase(const resident::MixedResidentLaneV1& lane) noexcept {
  if (lane.boss.retired != 0U) return 0U;
  return lane.boss.phase_generation % 3U == 1U ? 1U : 2U;
}
void hash_witness(Hash& hash, const MixedResidentLaneWitnessV1& value) noexcept {
  hash.u64(value.stable_identity); hash.u64(value.content_identity); hash.u64(value.doctrine_identity);
  hash.u64(value.event_digest); hash.u32(value.health_before); hash.u32(value.health_after);
  hash.byte(value.lane); hash.byte(static_cast<std::uint8_t>(value.admitted_intent)); hash.byte(value.contact);
  hash.byte(value.boss_phase_before); hash.byte(value.boss_phase_after);
  for (const auto byte : value.reserved) hash.byte(byte);
}
[[nodiscard]] std::uint64_t event_digest(std::uint64_t tick, const MixedResidentLaneWitnessV1& witness) noexcept {
  Hash hash{}; hash.u64(tick); hash_witness(hash, witness); return hash.value;
}
[[nodiscard]] std::uint64_t proposal_digest(const MixedResidentTickProposalV1& proposal) noexcept {
  Hash hash{};
  const auto& receipt = proposal.receipt;
  hash.u32(receipt.contract_version); hash.u32(receipt.canonical_size);
  hash.u64(receipt.source_state_digest); hash.u64(receipt.source_receipt_digest);
  hash.u64(receipt.next_state_digest); hash.u64(receipt.authority_digest); hash.u64(receipt.tick);
  hash.u32(receipt.work_units); hash.byte(receipt.active_lane_count); hash.byte(receipt.reserved_lane);
  for (const auto byte : receipt.reserved) hash.byte(byte);
  for (const auto& witness : proposal.witnesses) hash_witness(hash, witness);
  return hash.value;
}
[[nodiscard]] bool empty_witness(const MixedResidentLaneWitnessV1& witness) noexcept {
  return witness.stable_identity == 0U && witness.content_identity == 0U && witness.doctrine_identity == 0U &&
      witness.event_digest == 0U && witness.health_before == 0U && witness.health_after == 0U &&
      witness.lane == 0U && witness.admitted_intent == MixedResidentIntentV1::Hold && witness.contact == 0U &&
      witness.boss_phase_before == 0U && witness.boss_phase_after == 0U && zero(witness.reserved);
}
}  // namespace

MixedResidentTickStatusV1 validate_mixed_resident_tick_proposal_v1(
    const MixedResidentTickProposalV1& proposal) noexcept {
  const auto& receipt = proposal.receipt;
  if (receipt.contract_version != kMixedResidentTickContractVersionV1 ||
      receipt.canonical_size != sizeof(MixedResidentTickReceiptV1) ||
      receipt.canonical_digest != proposal_digest(proposal) || receipt.source_state_digest == 0U ||
      receipt.source_receipt_digest == 0U || receipt.next_state_digest != proposal.next_state.canonical_digest ||
      receipt.authority_digest == 0U || receipt.tick != proposal.next_state.state_tick ||
      receipt.work_units < kMixedResidentTickMinimumWorkV1 ||
      receipt.work_units > kMixedResidentTickMaximumWorkV1 ||
      receipt.active_lane_count != kMixedResidentTickActiveLaneCountV1 ||
      receipt.reserved_lane != kMixedResidentTickReservedLaneV1 || !zero(receipt.reserved))
    return MixedResidentTickStatusV1::InvalidProposal;
  const auto context = resident::MixedResidentImportContextV1{.expected_heads = proposal.next_state.heads,
      .universe_id = proposal.next_state.universe_id, .world_id = proposal.next_state.world_id,
      .axis_schema_digest = proposal.next_state.axis_schema_digest};
  if (resident::validate_mixed_resident_state_v1(proposal.next_state, context) != resident::MixedResidentStateStatusV1::Ready)
    return MixedResidentTickStatusV1::InvalidProposal;
  for (std::size_t lane = 0U; lane < kMixedResidentTickActiveLaneCountV1; ++lane) {
    const auto& witness = proposal.witnesses[lane];
    const auto& state_lane = proposal.next_state.lanes[lane];
    if (witness.lane != lane || witness.stable_identity != state_lane.stable_identity ||
        witness.content_identity == 0U || witness.doctrine_identity == 0U ||
        witness.health_after != state_lane.health_status.current_health || !zero(witness.reserved) ||
        witness.event_digest != event_digest(receipt.tick, MixedResidentLaneWitnessV1{
          .stable_identity = witness.stable_identity, .content_identity = witness.content_identity,
          .doctrine_identity = witness.doctrine_identity, .health_before = witness.health_before,
          .health_after = witness.health_after, .lane = witness.lane, .admitted_intent = witness.admitted_intent,
          .contact = witness.contact, .boss_phase_before = witness.boss_phase_before,
          .boss_phase_after = witness.boss_phase_after})) return MixedResidentTickStatusV1::InvalidProposal;
  }
  return empty_witness(proposal.witnesses[kMixedResidentTickReservedLaneV1])
      ? MixedResidentTickStatusV1::Ready : MixedResidentTickStatusV1::ReservedLaneUsed;
}

MixedResidentTickStatusV1 propose_mixed_resident_tick_v1(
    const MixedResidentTickRequestV1& request, MixedResidentTickProposalV1& output) noexcept {
  if (request.cancellation_requested > 1U) return MixedResidentTickStatusV1::InvalidRequest;
  if (cancelled(request)) return MixedResidentTickStatusV1::Cancelled;
  if (request.state == nullptr || request.state_receipt == nullptr || !zero(request.reserved))
    return MixedResidentTickStatusV1::InvalidRequest;
  if (request.work_ceiling < kMixedResidentTickMinimumWorkV1 || request.work_ceiling > kMixedResidentTickMaximumWorkV1)
    return MixedResidentTickStatusV1::WorkCeilingExceeded;
  if (request.deadline_tick < request.tick || !valid_authority(request.authority))
    return request.deadline_tick < request.tick ? MixedResidentTickStatusV1::DeadlineExceeded : MixedResidentTickStatusV1::StaleAuthorityHeads;
  const auto source_validation = resident::validate_mixed_resident_state_v1(
      *request.state, request.authority.state_context, resident::kMixedResidentValidationWorkCeilingV1);
  if (source_validation.status != resident::MixedResidentStateStatusV1::Ready)
    return MixedResidentTickStatusV1::StaleOrForgedState;
  if (!equal_receipt(source_validation, *request.state_receipt))
    return MixedResidentTickStatusV1::StaleOrForgedReceipt;
  std::uint64_t expected_tick = 0U;
  if (!add_u64(request.state->state_tick, 1U, expected_tick)) return MixedResidentTickStatusV1::ArithmeticOverflow;
  if (request.tick != expected_tick) return MixedResidentTickStatusV1::StaleOrForgedState;
  if (!legal_wayfarer(request.wayfarer_command) ||
      request.wayfarer_command.content_identity != request.pins[0].content_identity ||
      request.wayfarer_command.doctrine_identity != request.pins[0].doctrine_identity)
    return MixedResidentTickStatusV1::IllegalWayfarerCommand;
  if (!add_u64(request.state->lanes[0].issuer_sequence, 1U, expected_tick))
    return MixedResidentTickStatusV1::ArithmeticOverflow;
  if (request.wayfarer_command.issuer_sequence != expected_tick)
    return MixedResidentTickStatusV1::IllegalWayfarerCommand;

  std::array<const MixedResidentFallbackInputV1*, kMixedResidentTickActiveLaneCountV1> ordered{};
  for (const auto& input : request.fallbacks) {
    if (!zero(input.reserved) || input.lane >= kMixedResidentTickActiveLaneCountV1 || ordered[input.lane] != nullptr)
      return input.lane == kMixedResidentTickReservedLaneV1 ? MixedResidentTickStatusV1::ReservedLaneUsed
                                                             : MixedResidentTickStatusV1::IllegalFallbackIntent;
    ordered[input.lane] = &input;
  }
  for (std::size_t lane = 0U; lane < kMixedResidentTickActiveLaneCountV1; ++lane) {
    const auto& pin = request.pins[lane]; const auto* fallback = ordered[lane];
    if (pin.lane != lane || !zero(pin.reserved) || pin.content_identity == 0U || pin.doctrine_identity == 0U ||
        pin.content_head != request.authority.content_head || pin.doctrine_head != request.authority.doctrine_head ||
        request.state->lanes[lane].content_binding_head != pin.content_head ||
        request.state->lanes[lane].doctrine_binding_head != pin.doctrine_head || fallback == nullptr ||
        fallback->content_identity != pin.content_identity || fallback->doctrine_identity != pin.doctrine_identity ||
        fallback->deterministic_fallback_identity == 0U)
      return MixedResidentTickStatusV1::IdentityOrDoctrineMismatch;
    if (!legal_fallback(lane, fallback->intent)) return MixedResidentTickStatusV1::IllegalFallbackIntent;
  }
  if (cancelled(request)) return MixedResidentTickStatusV1::Cancelled;

  MixedResidentTickProposalV1 candidate{};
  candidate.next_state = *request.state;
  candidate.next_state.state_tick = request.tick;
  auto& lanes = candidate.next_state.lanes;
  for (std::size_t lane = 0U; lane < kMixedResidentTickActiveLaneCountV1; ++lane) {
    std::uint64_t value = 0U;
    if (!add_u64(lanes[lane].issuer_sequence, 1U, value) || !add_u64(lanes[lane].issuer_sequence_head, 1U, value))
      return MixedResidentTickStatusV1::ArithmeticOverflow;
    lanes[lane].issuer_sequence += 1U;
    lanes[lane].issuer_sequence_head += 1U;
  }
  // Wayfarer command boundary: all four literal D4 axes are admitted, bounded,
  // and overflow checked before any combat/contact result is calculated.
  if (request.wayfarer_command.kind == MixedResidentWayfarerCommandKindV1::Step) {
    for (std::size_t axis = 0U; axis < 4U; ++axis) {
      if (!add_i64(lanes[0].coordinate.axes[axis], request.wayfarer_command.axis_delta[axis],
                   lanes[0].coordinate.axes[axis])) return MixedResidentTickStatusV1::ArithmeticOverflow;
    }
  }
  if (!add_u64(lanes[0].coordinate.coordinate_head, 1U, lanes[0].coordinate.coordinate_head))
    return MixedResidentTickStatusV1::ArithmeticOverflow;
  // Allied support uses x1, ordinary pressure x0, counterplay x2, and Echo
  // morphology x3.  Each remains an ordinary fixed-point/integer coordinate.
  if (!step_toward(lanes[1].coordinate.axes[1], lanes[0].coordinate.axes[1]) ||
      !step_toward(lanes[2].coordinate.axes[0], lanes[0].coordinate.axes[0]) ||
      !step_toward(lanes[3].coordinate.axes[2], lanes[0].coordinate.axes[2]) ||
      !step_toward(lanes[4].coordinate.axes[3], lanes[0].coordinate.axes[3]))
    return MixedResidentTickStatusV1::ArithmeticOverflow;
  for (std::size_t lane = 1U; lane < 5U; ++lane)
    if (!add_u64(lanes[lane].coordinate.coordinate_head, 1U, lanes[lane].coordinate.coordinate_head))
      return MixedResidentTickStatusV1::ArithmeticOverflow;

  const bool allied_contact = contact(lanes[1], lanes[0]);
  const bool hostile_contact = contact(lanes[2], lanes[0]);
  const bool champion_contact = contact(lanes[3], lanes[0]);
  const bool echo_contact = contact(lanes[4], lanes[0]);
  // Q is one bounded canonical combat ability for the MixedSeven profile.
  // It never invents a target: after all movement for this tick, select the
  // first living contacted opponent in fixed lane order.  That order is part
  // of the deterministic contract (ordinary hostile, champion, Echo, boss
  // components), so save/replay and worker scheduling cannot retarget it.
  if (request.wayfarer_command.kind == MixedResidentWayfarerCommandKindV1::Strike) {
    constexpr std::uint32_t kSpectralStrikeDamageV1 = 12U;
    for (std::size_t target = 2U; target < kMixedResidentTickActiveLaneCountV1; ++target) {
      if (lanes[target].health_status.current_health != 0U &&
          contact(lanes[target], lanes[0])) {
        decrease_health(lanes[target], kSpectralStrikeDamageV1);
        break;
      }
    }
  }
  if (allied_contact && !increase_health(lanes[0], 4U)) return MixedResidentTickStatusV1::ArithmeticOverflow;
  if (hostile_contact) decrease_health(lanes[0], 3U);
  if (champion_contact) decrease_health(lanes[0], request.wayfarer_command.kind == MixedResidentWayfarerCommandKindV1::Strike ? 2U : 1U);
  if (echo_contact) decrease_health(lanes[0], 2U);
  if ((lanes[5].boss.retired == 0U && lanes[5].boss.phase_generation % 3U == 0U) ||
      (lanes[6].boss.retired == 0U && lanes[6].boss.phase_generation % 3U == 0U))
    return MixedResidentTickStatusV1::BossPhaseLaundering;
  const auto prior_boss_phase = boss_phase(lanes[5]);
  if (prior_boss_phase != boss_phase(lanes[6])) return MixedResidentTickStatusV1::BossPhaseLaundering;
  if (prior_boss_phase != 0U) {
    for (std::size_t lane = 5U; lane < 7U; ++lane) {
      if (!add_u64(lanes[lane].boss.phase_head, 1U, lanes[lane].boss.phase_head) ||
          lanes[lane].boss.phase_generation == std::numeric_limits<std::uint32_t>::max())
        return MixedResidentTickStatusV1::ArithmeticOverflow;
      ++lanes[lane].boss.phase_generation;
    }
    if (prior_boss_phase == 2U) {
      if (contact(lanes[5], lanes[0])) decrease_health(lanes[0], 5U);
      if (contact(lanes[6], lanes[0])) decrease_health(lanes[0], 5U);
      for (std::size_t lane = 5U; lane < 7U; ++lane) {
        lanes[lane].boss.active = 0U; lanes[lane].boss.retired = 1U;
        lanes[lane].health_status.current_health = 0U;
        lanes[lane].health_status.status_mask |= resident::kStatusRetiredBitV1;
      }
    }
  }
  if (cancelled(request)) return MixedResidentTickStatusV1::Cancelled;
  resident::seal_mixed_resident_state_v1(candidate.next_state);
  for (std::size_t lane = 0U; lane < kMixedResidentTickActiveLaneCountV1; ++lane) {
    auto& witness = candidate.witnesses[lane]; const auto& prior = request.state->lanes[lane];
    witness.stable_identity = lanes[lane].stable_identity;
    witness.content_identity = request.pins[lane].content_identity;
    witness.doctrine_identity = request.pins[lane].doctrine_identity;
    witness.health_before = prior.health_status.current_health;
    witness.health_after = lanes[lane].health_status.current_health;
    witness.lane = static_cast<std::uint8_t>(lane);
    witness.contact = lane == 1U ? allied_contact : lane == 2U ? hostile_contact :
        lane == 3U ? champion_contact : lane == 4U ? echo_contact : 0U;
    witness.admitted_intent = lane == 0U ? MixedResidentIntentV1::WayfarerCommand : ordered[lane]->intent;
    if (lane >= 5U) {
      witness.boss_phase_before = prior_boss_phase; witness.boss_phase_after = boss_phase(lanes[lane]);
      witness.admitted_intent = prior_boss_phase == 0U ? MixedResidentIntentV1::BossRetired :
          prior_boss_phase == 1U ? MixedResidentIntentV1::BossTelegraph : MixedResidentIntentV1::BossCommit;
    }
    witness.event_digest = event_digest(request.tick, witness);
  }
  auto& receipt = candidate.receipt;
  receipt.source_state_digest = request.state->canonical_digest;
  receipt.source_receipt_digest = request.state_receipt->canonical_digest;
  receipt.next_state_digest = candidate.next_state.canonical_digest;
  receipt.authority_digest = authority_digest(request.authority);
  receipt.tick = request.tick;
  receipt.work_units = kMixedResidentTickMinimumWorkV1;
  receipt.active_lane_count = kMixedResidentTickActiveLaneCountV1;
  receipt.reserved_lane = kMixedResidentTickReservedLaneV1;
  receipt.canonical_size = sizeof(MixedResidentTickReceiptV1);
  receipt.canonical_digest = proposal_digest(candidate);
  const auto result = validate_mixed_resident_tick_proposal_v1(candidate);
  if (result != MixedResidentTickStatusV1::Ready) return result;
  output = candidate;
  return MixedResidentTickStatusV1::Ready;
}

}  // namespace latticewake::sim::tick::mixed_resident
