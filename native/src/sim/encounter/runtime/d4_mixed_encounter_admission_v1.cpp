#include "sim/encounter/runtime/d4_mixed_encounter_admission_v1.hpp"

#include <bit>

namespace latticewake::sim::encounter::runtime {
namespace {
constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;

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

[[nodiscard]] bool nonzero(actors::StableActorIdentity identity) noexcept {
  return identity.universe_generation != 0U && identity.spawn_serial != 0U;
}

[[nodiscard]] bool valid_role(actors::population::D4MixedRoleV1 role) noexcept {
  return static_cast<unsigned>(role) <=
         static_cast<unsigned>(actors::population::D4MixedRoleV1::BossComponentB);
}

[[nodiscard]] std::uint64_t digest_boss(
    const generation::D4BossComponentWitnessV1 &value) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, value.stable_identity);
  mix(hash, value.parent_encounter_identity);
  mix(hash, value.legal_action_mask);
  mix(hash, value.retired);
  for (const auto byte : value.reserved) mix(hash, byte);
  return hash;
}

[[nodiscard]] std::uint64_t digest_binding(
    const D4MixedRuntimeBindingV1 &value) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, value.contract_version);
  mix(hash, value.canonical_size);
  mix(hash, value.source_plan_digest);
  mix(hash, value.encounter_identity);
  mix(hash, value.source_stable_identity);
  mix(hash, value.transit_state_head);
  mix(hash, value.issuer_sequence_head);
  mix(hash, value.stable_actor_identity.universe_generation);
  mix(hash, value.stable_actor_identity.spawn_serial);
  mix(hash, value.actor_id.slot);
  mix(hash, value.actor_id.generation);
  mix(hash, value.readable_tell_mask);
  mix(hash, value.roster_slot);
  mix(hash, value.transit_lane);
  mix(hash, value.issuer_lane);
  mix(hash, value.role);
  mix(hash, value.counter_class);
  for (const auto byte : value.reserved) mix(hash, byte);
  return hash;
}

[[nodiscard]] std::uint64_t digest_result(
    const D4MixedRuntimeAdmissionResultV1 &value) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const auto &binding : value.bindings) mix(hash, binding.canonical_digest);
  for (const auto &boss : value.boss_components) mix(hash, digest_boss(boss));
  const auto &receipt = value.receipt;
  mix(hash, receipt.contract_version);
  mix(hash, receipt.canonical_size);
  mix(hash, receipt.source_plan_digest);
  mix(hash, receipt.encounter_identity);
  mix(hash, receipt.boss_graph_digest);
  mix(hash, receipt.retained_bytes);
  mix(hash, receipt.scratch_bytes);
  mix(hash, receipt.candidate_work_units);
  mix(hash, receipt.active_binding_count);
  mix(hash, receipt.unique_tell_count);
  mix(hash, receipt.boss_component_count);
  for (const auto byte : receipt.reserved) mix(hash, byte);
  return hash;
}

[[nodiscard]] bool empty_binding(const D4MixedRuntimeBindingV1 &value) noexcept {
  const D4MixedRuntimeBindingV1 empty{};
  return value.contract_version == empty.contract_version &&
         value.canonical_size == empty.canonical_size &&
         value.canonical_digest == empty.canonical_digest &&
         value.source_plan_digest == empty.source_plan_digest &&
         value.encounter_identity == empty.encounter_identity &&
         value.source_stable_identity == empty.source_stable_identity &&
         value.transit_state_head == empty.transit_state_head &&
         value.issuer_sequence_head == empty.issuer_sequence_head &&
         value.stable_actor_identity == empty.stable_actor_identity &&
         value.actor_id == empty.actor_id &&
         value.readable_tell_mask == empty.readable_tell_mask &&
         value.roster_slot == empty.roster_slot &&
         value.transit_lane == empty.transit_lane &&
         value.issuer_lane == empty.issuer_lane && value.role == empty.role &&
         value.counter_class == empty.counter_class && all_zero(value.reserved);
}

[[nodiscard]] D4MixedRuntimeAdmissionStatusV1 validate_source_plan(
    const generation::D4MixedEncounterPlanV1 &plan) noexcept {
  for (const auto &boss : plan.boss_components) {
    if (boss.retired != 0U) {
      return D4MixedRuntimeAdmissionStatusV1::RetiredBossComponent;
    }
  }
  if (generation::validate_d4_mixed_encounter_plan(plan) !=
      generation::D4MixedEncounterStatusV1::Ready) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidPlan;
  }
  if (plan.population.entry_count != kD4MixedRuntimeActiveResidentCount ||
      plan.population.encounter_identity == 0U ||
      plan.population.heads.content_head == 0U) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidPlan;
  }
  for (std::size_t index = 0; index < kD4MixedRuntimeActiveResidentCount; ++index) {
    const auto &entry = plan.population.entries[index];
    if (!valid_role(entry.role) ||
        entry.role != static_cast<actors::population::D4MixedRoleV1>(index) ||
        entry.roster_slot != index || entry.issuer_lane != index ||
        entry.stable_identity == 0U || entry.readable_tell_mask == 0U ||
        entry.counter_class == 0U ||
        plan.selected_candidate_indices[index] >= generation::kD4MixedCandidateLimitPerRole) {
      return D4MixedRuntimeAdmissionStatusV1::InvalidRolePlan;
    }
  }
  for (std::size_t index = 0; index < kD4MixedRuntimeBossComponentCount; ++index) {
    const auto &boss = plan.boss_components[index];
    if (boss.stable_identity != plan.population.entries[5U + index].stable_identity ||
        boss.parent_encounter_identity != plan.population.encounter_identity ||
        boss.retired != 0U ||
        generation::admit_d4_mixed_boss_component_action(boss, boss.legal_action_mask) !=
            generation::D4MixedEncounterStatusV1::Ready) {
      return boss.retired != 0U
                 ? D4MixedRuntimeAdmissionStatusV1::RetiredBossComponent
                 : D4MixedRuntimeAdmissionStatusV1::InvalidBossWitness;
    }
  }
  return D4MixedRuntimeAdmissionStatusV1::Ready;
}

[[nodiscard]] D4MixedRuntimeAdmissionStatusV1 validate_source_binding(
    const D4MixedRuntimeBindingSourceV1 &source,
    const actors::population::D4MixedPopulationEntryV1 &entry,
    const actors::ActorRoster &roster, std::size_t index,
    std::uint64_t content_head) noexcept {
  if (!all_zero(source.reserved)) {
    return D4MixedRuntimeAdmissionStatusV1::ReservedNonZero;
  }
  if (source.roster_slot != index || source.transit_lane != index ||
      source.issuer_lane != index || source.actor_id.slot != index) {
    return source.issuer_lane != source.transit_lane
               ? D4MixedRuntimeAdmissionStatusV1::ReboundLane
               : D4MixedRuntimeAdmissionStatusV1::InvalidLane;
  }
  if (source.actor_id.generation == 0U) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidActor;
  }
  if (!nonzero(source.stable_actor_identity) ||
      source.stable_actor_identity.spawn_serial != entry.stable_identity) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidIdentity;
  }
  if (source.transit_state_head == 0U || source.issuer_sequence_head == 0U) {
    return D4MixedRuntimeAdmissionStatusV1::StaleSource;
  }
  actors::ActorView live{};
  if (!roster.try_view(source.actor_id, live) || live.id != source.actor_id ||
      live.identity != source.stable_actor_identity || live.defeated) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidActor;
  }
  if (live.content_generation != content_head) {
    return D4MixedRuntimeAdmissionStatusV1::StaleSource;
  }
  return D4MixedRuntimeAdmissionStatusV1::Ready;
}
} // namespace

D4MixedRuntimeAdmissionStatusV1 validate_d4_mixed_runtime_admission(
    const D4MixedRuntimeAdmissionResultV1 &result) noexcept {
  const auto &receipt = result.receipt;
  if (receipt.contract_version != kD4MixedRuntimeAdmissionContractVersion ||
      receipt.canonical_size != sizeof(receipt) ||
      receipt.canonical_digest != digest_result(result)) {
    return D4MixedRuntimeAdmissionStatusV1::NonCanonicalDigest;
  }
  if (receipt.source_plan_digest == 0U || receipt.encounter_identity == 0U ||
      receipt.boss_graph_digest == 0U || receipt.retained_bytes != sizeof(result) ||
      receipt.scratch_bytes != 0U ||
      receipt.candidate_work_units != kD4MixedRuntimeActiveResidentCount ||
      receipt.active_binding_count != kD4MixedRuntimeActiveResidentCount ||
      receipt.unique_tell_count == 0U ||
      receipt.unique_tell_count > kD4MixedRuntimeTellCapacity ||
      receipt.boss_component_count != kD4MixedRuntimeBossComponentCount ||
      !all_zero(receipt.reserved)) {
    return D4MixedRuntimeAdmissionStatusV1::ResourceLimit;
  }

  std::uint16_t tells = 0U;
  for (std::size_t index = 0; index < kD4MixedRuntimeActiveResidentCount; ++index) {
    const auto &binding = result.bindings[index];
    if (binding.contract_version != kD4MixedRuntimeAdmissionContractVersion ||
        binding.canonical_size != sizeof(binding) ||
        binding.canonical_digest != digest_binding(binding)) {
      return D4MixedRuntimeAdmissionStatusV1::NonCanonicalDigest;
    }
    if (binding.source_plan_digest != receipt.source_plan_digest ||
        binding.encounter_identity != receipt.encounter_identity ||
        binding.source_stable_identity == 0U || !nonzero(binding.stable_actor_identity) ||
        binding.stable_actor_identity.spawn_serial != binding.source_stable_identity ||
        binding.actor_id.slot != index || binding.actor_id.generation == 0U ||
        binding.roster_slot != index || binding.transit_lane != index ||
        binding.issuer_lane != index ||
        binding.role != static_cast<actors::population::D4MixedRoleV1>(index) ||
        !valid_role(binding.role) || !all_zero(binding.reserved)) {
      return D4MixedRuntimeAdmissionStatusV1::InvalidLane;
    }
    if (binding.readable_tell_mask == 0U) {
      return D4MixedRuntimeAdmissionStatusV1::MissingTell;
    }
    if (binding.counter_class == 0U) {
      return D4MixedRuntimeAdmissionStatusV1::MissingCounter;
    }
    tells = static_cast<std::uint16_t>(tells | binding.readable_tell_mask);
    for (std::size_t prior = 0; prior < index; ++prior) {
      const auto &other = result.bindings[prior];
      if (binding.actor_id == other.actor_id ||
          binding.stable_actor_identity == other.stable_actor_identity ||
          binding.source_stable_identity == other.source_stable_identity) {
        return D4MixedRuntimeAdmissionStatusV1::DuplicateBinding;
      }
    }
  }
  if (std::popcount(tells) != receipt.unique_tell_count) {
    return D4MixedRuntimeAdmissionStatusV1::NonCanonicalDigest;
  }
  for (std::size_t index = kD4MixedRuntimeActiveResidentCount;
       index < result.bindings.size(); ++index) {
    if (!empty_binding(result.bindings[index])) {
      return D4MixedRuntimeAdmissionStatusV1::InvalidSlot;
    }
  }
  for (std::size_t index = 0; index < result.boss_components.size(); ++index) {
    const auto &boss = result.boss_components[index];
    if (boss.stable_identity != result.bindings[5U + index].source_stable_identity ||
        boss.parent_encounter_identity != receipt.encounter_identity) {
      return D4MixedRuntimeAdmissionStatusV1::InvalidBossWitness;
    }
    if (boss.retired != 0U) {
      return D4MixedRuntimeAdmissionStatusV1::RetiredBossComponent;
    }
    if (generation::admit_d4_mixed_boss_component_action(
            boss, boss.legal_action_mask) !=
        generation::D4MixedEncounterStatusV1::Ready) {
      return D4MixedRuntimeAdmissionStatusV1::InvalidBossWitness;
    }
  }
  return D4MixedRuntimeAdmissionStatusV1::Ready;
}

D4MixedRuntimeAdmissionStatusV1 admit_d4_mixed_runtime(
    const D4MixedRuntimeAdmissionRequestV1 &request,
    D4MixedRuntimeAdmissionResultV1 &output) noexcept {
  if (request.cancellation_requested > 1U) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidCancellation;
  }
  if (request.cancellation_requested != 0U) {
    return D4MixedRuntimeAdmissionStatusV1::Cancelled;
  }
  if (!all_zero(request.reserved)) {
    return D4MixedRuntimeAdmissionStatusV1::ReservedNonZero;
  }
  if (request.plan == nullptr || request.actor_roster == nullptr) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidArgument;
  }
  const auto source_status = validate_source_plan(*request.plan);
  if (source_status != D4MixedRuntimeAdmissionStatusV1::Ready) return source_status;
  const auto &plan = *request.plan;
  if (request.actor_roster->content_generation() != plan.population.heads.content_head) {
    return D4MixedRuntimeAdmissionStatusV1::StaleSource;
  }
  for (std::size_t index = 0; index < kD4MixedRuntimeActiveResidentCount; ++index) {
    if (request.bindings[index].issuer_lane != request.bindings[index].transit_lane) {
      return D4MixedRuntimeAdmissionStatusV1::ReboundLane;
    }
    for (std::size_t prior = 0; prior < index; ++prior) {
      const auto &binding = request.bindings[index];
      const auto &other = request.bindings[prior];
      if (binding.actor_id == other.actor_id ||
          binding.stable_actor_identity == other.stable_actor_identity ||
          binding.transit_lane == other.transit_lane ||
          binding.issuer_lane == other.issuer_lane) {
        return D4MixedRuntimeAdmissionStatusV1::DuplicateBinding;
      }
    }
    const auto status = validate_source_binding(
        request.bindings[index], plan.population.entries[index],
        *request.actor_roster, index, plan.population.heads.content_head);
    if (status != D4MixedRuntimeAdmissionStatusV1::Ready) return status;
  }
  if (!all_zero(request.bindings[kD4MixedRuntimeActiveResidentCount].reserved) ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].actor_id != actors::ActorId{} ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].stable_actor_identity !=
          actors::StableActorIdentity{} ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].transit_state_head != 0U ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].issuer_sequence_head != 0U ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].roster_slot != 0U ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].transit_lane != 0U ||
      request.bindings[kD4MixedRuntimeActiveResidentCount].issuer_lane != 0U) {
    return D4MixedRuntimeAdmissionStatusV1::InvalidSlot;
  }

  D4MixedRuntimeAdmissionResultV1 candidate{};
  std::uint16_t tells = 0U;
  for (std::size_t index = 0; index < kD4MixedRuntimeActiveResidentCount; ++index) {
    const auto &source = request.bindings[index];
    const auto &entry = plan.population.entries[index];
    auto &binding = candidate.bindings[index];
    binding.source_plan_digest = plan.canonical_digest;
    binding.encounter_identity = plan.population.encounter_identity;
    binding.source_stable_identity = entry.stable_identity;
    binding.transit_state_head = source.transit_state_head;
    binding.issuer_sequence_head = source.issuer_sequence_head;
    binding.stable_actor_identity = source.stable_actor_identity;
    binding.actor_id = source.actor_id;
    binding.readable_tell_mask = entry.readable_tell_mask;
    binding.roster_slot = source.roster_slot;
    binding.transit_lane = source.transit_lane;
    binding.issuer_lane = source.issuer_lane;
    binding.role = entry.role;
    binding.counter_class = entry.counter_class;
    binding.canonical_size = static_cast<std::uint32_t>(sizeof(binding));
    binding.canonical_digest = digest_binding(binding);
    tells = static_cast<std::uint16_t>(tells | binding.readable_tell_mask);
  }
  const auto tell_count = static_cast<std::uint8_t>(std::popcount(tells));
  if (tell_count > kD4MixedRuntimeTellCapacity) {
    return D4MixedRuntimeAdmissionStatusV1::ResourceLimit;
  }
  candidate.boss_components = plan.boss_components;
  auto &receipt = candidate.receipt;
  receipt.source_plan_digest = plan.canonical_digest;
  receipt.encounter_identity = plan.population.encounter_identity;
  receipt.boss_graph_digest = plan.boss_graph_digest;
  receipt.retained_bytes = static_cast<std::uint16_t>(sizeof(candidate));
  receipt.scratch_bytes = 0U;
  receipt.candidate_work_units = kD4MixedRuntimeActiveResidentCount;
  receipt.active_binding_count = kD4MixedRuntimeActiveResidentCount;
  receipt.unique_tell_count = tell_count;
  receipt.boss_component_count = kD4MixedRuntimeBossComponentCount;
  receipt.canonical_size = static_cast<std::uint32_t>(sizeof(receipt));
  receipt.canonical_digest = digest_result(candidate);
  const auto status = validate_d4_mixed_runtime_admission(candidate);
  if (status != D4MixedRuntimeAdmissionStatusV1::Ready) return status;
  output = candidate;
  return D4MixedRuntimeAdmissionStatusV1::Ready;
}

} // namespace latticewake::sim::encounter::runtime
