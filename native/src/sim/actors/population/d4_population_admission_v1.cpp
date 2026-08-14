#include "sim/actors/population/d4_population_admission_v1.hpp"

#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::sim::actors::population {
namespace {

namespace lifecycle = ::latticewake::actors::population;
namespace roster = ::latticewake::sim::encounter::generation;
namespace embodiment = ::latticewake::sim::actors::embodiment;

constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;
constexpr std::uint8_t kNoRosterEntry = 0xFFU;

void mix_byte(std::uint64_t &hash, const std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T>
void mix(std::uint64_t &hash, const T value) noexcept {
  static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0U; index < sizeof(normalized); ++index) {
    mix_byte(hash, static_cast<std::uint8_t>(normalized >> (index * 8U)));
  }
}

template <typename T, std::size_t N>
bool all_zero(const std::array<T, N> &values) noexcept {
  for (const auto value : values) {
    if (value != static_cast<T>(0)) return false;
  }
  return true;
}

bool nonzero(const StableActorIdentity identity) noexcept {
  return identity.universe_generation != 0U && identity.spawn_serial != 0U;
}

bool valid_lifecycle(const lifecycle::ResidentLifecycleV1 value) noexcept {
  return value == lifecycle::ResidentLifecycleV1::Active ||
         value == lifecycle::ResidentLifecycleV1::Injured;
}

bool is_enemy_role(const lifecycle::ResidentRoleV1 value) noexcept {
  return value == lifecycle::ResidentRoleV1::OrdinaryEnemy ||
         value == lifecycle::ResidentRoleV1::EliteEnemy ||
         value == lifecycle::ResidentRoleV1::EnemyChampion ||
         value == lifecycle::ResidentRoleV1::Echo ||
         value == lifecycle::ResidentRoleV1::Rival ||
         value == lifecycle::ResidentRoleV1::Miniboss ||
         value == lifecycle::ResidentRoleV1::BossComponent;
}

bool valid_resident_role(const lifecycle::ResidentRoleV1 value) noexcept {
  return static_cast<unsigned>(value) <=
         static_cast<unsigned>(lifecycle::ResidentRoleV1::BossComponent);
}

bool role_matches_tier(const lifecycle::ResidentRoleV1 role,
                      const roster::EnemyTierV1 tier) noexcept {
  using lifecycle::ResidentRoleV1;
  using roster::EnemyTierV1;
  return (role == ResidentRoleV1::OrdinaryEnemy && tier == EnemyTierV1::Ordinary) ||
         (role == ResidentRoleV1::EliteEnemy && tier == EnemyTierV1::Elite) ||
         (role == ResidentRoleV1::EnemyChampion && tier == EnemyTierV1::EnemyChampion) ||
         (role == ResidentRoleV1::Echo && tier == EnemyTierV1::Echo) ||
         (role == ResidentRoleV1::Rival && tier == EnemyTierV1::RivalSquad) ||
         (role == ResidentRoleV1::Miniboss && tier == EnemyTierV1::Miniboss) ||
         (role == ResidentRoleV1::BossComponent && tier == EnemyTierV1::MultiBodyBoss);
}

bool valid_roster_receipt(const roster::EnemyRosterV1 &value,
                          const roster::EnemyRosterAdmissionReceiptV1 &receipt) noexcept {
  if (roster::validate_enemy_roster(value) != roster::EnemyRosterStatusV1::Ready) return false;
  roster::EnemyRosterRequestV1 request{};
  request.roster_identity = value.roster_identity;
  request.explicit_seed = value.explicit_seed;
  request.receipts = value.receipts;
  request.entry_count = value.entry_count;
  for (std::size_t index = 0U; index < value.entry_count; ++index) {
    request.entries[index] = value.entries[index];
  }
  roster::EnemyRosterGenerationResultV1 expected{};
  return roster::generate_enemy_roster(request, expected) == roster::EnemyRosterStatusV1::Ready &&
         std::memcmp(&expected.roster, &value, sizeof(value)) == 0 &&
         std::memcmp(&expected.admission, &receipt, sizeof(receipt)) == 0;
}

bool empty_binding(const D4PopulationResidentBindingV1 &value) noexcept {
  const D4PopulationResidentBindingV1 expected{};
  return std::memcmp(&value, &expected, sizeof(value)) == 0;
}

std::uint64_t digest_binding(const D4PopulationResidentBindingV1 &value) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, value.contract_version); mix(hash, value.canonical_size);
  mix(hash, value.population_identity); mix(hash, value.population_state_digest);
  mix(hash, value.enemy_roster_identity); mix(hash, value.enemy_roster_digest);
  mix(hash, value.resident_identity); mix(hash, value.law_generation_head);
  mix(hash, value.habitat_receipt_id); mix(hash, value.faction_receipt_id);
  mix(hash, value.doctrine_receipt_id); mix(hash, value.event_head);
  mix(hash, value.lifecycle_proper_time); mix(hash, value.transit_state_head);
  mix(hash, value.issuer_sequence_head);
  mix(hash, value.stable_actor_identity.universe_generation);
  mix(hash, value.stable_actor_identity.spawn_serial);
  mix(hash, value.actor_id.slot); mix(hash, value.actor_id.generation);
  mix(hash, value.resident_index); mix(hash, value.roster_entry_index);
  mix(hash, value.transit_lane); mix(hash, value.issuer_lane);
  mix(hash, value.resident_role); mix(hash, value.roster_tier);
  mix(hash, value.lifecycle); mix(hash, value.doctrine);
  for (const auto byte : value.reserved) mix(hash, byte);
  return hash;
}

std::uint64_t digest_result(const D4PopulationAdmissionResultV1 &result) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (const auto &binding : result.bindings) {
    mix(hash, binding.canonical_digest);
  }
  const auto &receipt = result.receipt;
  mix(hash, receipt.contract_version); mix(hash, receipt.canonical_size);
  mix(hash, receipt.population_identity); mix(hash, receipt.population_state_digest);
  mix(hash, receipt.enemy_roster_digest); mix(hash, receipt.event_head);
  mix(hash, receipt.pending_event_identity); mix(hash, receipt.pending_event_sequence);
  mix(hash, receipt.retained_bytes); mix(hash, receipt.scratch_bytes);
  mix(hash, receipt.candidate_work_units); mix(hash, receipt.binding_count);
  mix(hash, receipt.pending_event_count);
  for (const auto byte : receipt.reserved) mix(hash, byte);
  return hash;
}

void seal_binding(D4PopulationResidentBindingV1 &value) noexcept {
  value.contract_version = kD4PopulationAdmissionContractVersion;
  value.canonical_size = static_cast<std::uint32_t>(sizeof(value));
  value.canonical_digest = digest_binding(value);
}

void seal_result(D4PopulationAdmissionResultV1 &result) noexcept {
  result.receipt.contract_version = kD4PopulationAdmissionContractVersion;
  result.receipt.canonical_size = static_cast<std::uint32_t>(sizeof(result.receipt));
  result.receipt.canonical_digest = digest_result(result);
}

bool valid_empty_binding(const D4PopulationResidentBindingV1 &value) noexcept {
  return empty_binding(value);
}

D4PopulationAdmissionStatusV1 validate_binding(const D4PopulationResidentBindingV1 &value) noexcept {
  if (value.contract_version != kD4PopulationAdmissionContractVersion ||
      value.canonical_size != sizeof(value) ||
      value.canonical_digest != digest_binding(value)) {
    return D4PopulationAdmissionStatusV1::NonCanonicalDigest;
  }
  if (value.population_identity == 0U || value.population_state_digest == 0U ||
      value.enemy_roster_identity == 0U || value.enemy_roster_digest == 0U ||
      value.resident_identity == 0U || value.law_generation_head == 0U ||
      value.habitat_receipt_id == 0U || value.faction_receipt_id == 0U ||
      value.doctrine_receipt_id == 0U || value.event_head == 0U ||
      value.lifecycle_proper_time == 0U || value.transit_state_head == 0U ||
      !nonzero(value.stable_actor_identity) || value.actor_id.generation == 0U) {
    return D4PopulationAdmissionStatusV1::InvalidIdentity;
  }
  if (value.resident_index >= lifecycle::kMaximumRefinedResidents ||
      value.transit_lane >= kD4PopulationAdmissionMaximumBindings ||
      value.issuer_lane != value.transit_lane ||
      value.actor_id.slot != value.transit_lane || !all_zero(value.reserved)) {
    return D4PopulationAdmissionStatusV1::InvalidLane;
  }
  if (!valid_resident_role(value.resident_role) || !valid_lifecycle(value.lifecycle) ||
      value.doctrine > static_cast<std::uint8_t>(roster::EnemyDoctrineV1::ObjectivePressure)) {
    return D4PopulationAdmissionStatusV1::InvalidRole;
  }
  if (is_enemy_role(value.resident_role)) {
    if (value.roster_entry_index >= roster::kMaximumRosterEntries ||
        !role_matches_tier(value.resident_role, value.roster_tier)) {
      return D4PopulationAdmissionStatusV1::InvalidRole;
    }
  } else if (value.roster_entry_index != kNoRosterEntry ||
             value.roster_tier != roster::EnemyTierV1::Ordinary || value.doctrine != 0U) {
    return D4PopulationAdmissionStatusV1::InvalidRole;
  }
  return D4PopulationAdmissionStatusV1::Ready;
}

} // namespace

D4PopulationAdmissionStatusV1 validate_d4_population_result(
    const D4PopulationAdmissionResultV1 &result) noexcept {
  const auto &receipt = result.receipt;
  if (receipt.contract_version != kD4PopulationAdmissionContractVersion ||
      receipt.canonical_size != sizeof(receipt) ||
      receipt.canonical_digest != digest_result(result)) {
    return D4PopulationAdmissionStatusV1::NonCanonicalDigest;
  }
  if (receipt.population_identity == 0U || receipt.population_state_digest == 0U ||
      receipt.enemy_roster_digest == 0U || receipt.event_head == 0U ||
      receipt.binding_count == 0U || receipt.binding_count > kD4PopulationAdmissionMaximumBindings ||
      receipt.pending_event_count > kD4PopulationAdmissionMaximumPendingEvents ||
      receipt.retained_bytes != sizeof(result) || receipt.scratch_bytes != 0U ||
      receipt.candidate_work_units != static_cast<std::uint16_t>(receipt.binding_count * 4U) ||
      !all_zero(receipt.reserved)) {
    return D4PopulationAdmissionStatusV1::InvalidCount;
  }
  if ((receipt.pending_event_count == 0U &&
       (receipt.pending_event_identity != 0U || receipt.pending_event_sequence != 0U)) ||
      (receipt.pending_event_count == 1U &&
       (receipt.pending_event_identity <= receipt.event_head || receipt.pending_event_sequence == 0U))) {
    return D4PopulationAdmissionStatusV1::InvalidPendingEvent;
  }
  for (std::size_t index = 0U; index < receipt.binding_count; ++index) {
    const auto status = validate_binding(result.bindings[index]);
    if (status != D4PopulationAdmissionStatusV1::Ready) return status;
    const auto &binding = result.bindings[index];
    if (binding.population_identity != receipt.population_identity ||
        binding.population_state_digest != receipt.population_state_digest ||
        binding.enemy_roster_digest != receipt.enemy_roster_digest ||
        binding.event_head != receipt.event_head) {
      return D4PopulationAdmissionStatusV1::StaleReceipt;
    }
    for (std::size_t prior = 0U; prior < index; ++prior) {
      const auto &other = result.bindings[prior];
      if (binding.resident_identity == other.resident_identity || binding.actor_id == other.actor_id ||
          binding.stable_actor_identity == other.stable_actor_identity ||
          binding.transit_lane == other.transit_lane || binding.issuer_lane == other.issuer_lane ||
          (binding.roster_entry_index != kNoRosterEntry &&
           binding.roster_entry_index == other.roster_entry_index)) {
        return D4PopulationAdmissionStatusV1::DuplicateMapping;
      }
    }
  }
  for (std::size_t index = receipt.binding_count; index < result.bindings.size(); ++index) {
    if (!valid_empty_binding(result.bindings[index])) return D4PopulationAdmissionStatusV1::InvalidCount;
  }
  return D4PopulationAdmissionStatusV1::Ready;
}

D4PopulationAdmissionStatusV1 admit_d4_population(
    const D4PopulationAdmissionRequestV1 &request,
    D4PopulationAdmissionResultV1 &output) noexcept {
  if (request.cancellation_requested > 1U) return D4PopulationAdmissionStatusV1::InvalidCancellation;
  if (request.cancellation_requested != 0U) return D4PopulationAdmissionStatusV1::Cancelled;
  if (request.population == nullptr || request.roster == nullptr || request.roster_receipt == nullptr ||
      request.actor_roster == nullptr) return D4PopulationAdmissionStatusV1::InvalidArgument;
  if (!all_zero(request.reserved) || request.binding_count == 0U ||
      request.binding_count > kD4PopulationAdmissionMaximumBindings ||
      request.pending_event_count > kD4PopulationAdmissionMaximumPendingEvents) {
    return D4PopulationAdmissionStatusV1::InvalidCount;
  }
  const auto &population = *request.population;
  const auto &enemy_roster = *request.roster;
  const auto &roster_receipt = *request.roster_receipt;
  if (::latticewake::actors::population::validate_population_state(population) !=
      lifecycle::PopulationStatusV1::Ready) return D4PopulationAdmissionStatusV1::InvalidPopulation;
  if (!valid_roster_receipt(enemy_roster, roster_receipt)) return D4PopulationAdmissionStatusV1::InvalidRosterReceipt;
  if (enemy_roster.receipts.law_generation_head != population.receipts.law_generation_head ||
      enemy_roster.receipts.habitat_receipt_id != population.receipts.habitat_receipt_id) {
    return D4PopulationAdmissionStatusV1::StaleReceipt;
  }
  if ((request.pending_event_count == 0U &&
       (request.pending_event_identity != 0U || request.pending_event_sequence != 0U)) ||
      (request.pending_event_count == 1U &&
       (population.last_event_sequence == std::numeric_limits<std::uint64_t>::max() ||
        request.pending_event_identity <= population.last_event_identity ||
        request.pending_event_sequence != population.last_event_sequence + 1U))) {
    return D4PopulationAdmissionStatusV1::InvalidPendingEvent;
  }

  D4PopulationAdmissionResultV1 candidate{};
  std::size_t hostile_count = 0U;
  for (std::size_t index = 0U; index < request.binding_count; ++index) {
    const auto &selector = request.bindings[index];
    if (!all_zero(selector.reserved) || selector.resident_index >= population.resident_record_count ||
        selector.transit_lane >= kD4PopulationAdmissionMaximumBindings ||
        selector.issuer_lane != selector.transit_lane) {
      return D4PopulationAdmissionStatusV1::InvalidLane;
    }
    for (std::size_t prior = 0U; prior < index; ++prior) {
      const auto &other_selector = request.bindings[prior];
      if (selector.resident_index == other_selector.resident_index ||
          selector.transit_lane == other_selector.transit_lane ||
          selector.issuer_lane == other_selector.issuer_lane ||
          (selector.roster_entry_index != kNoRosterEntry &&
           selector.roster_entry_index == other_selector.roster_entry_index)) {
        return D4PopulationAdmissionStatusV1::DuplicateMapping;
      }
    }
    const auto &lane = request.lanes[selector.transit_lane];
    if (!all_zero(lane.reserved) || lane.actor_id.generation == 0U || !nonzero(lane.stable_actor_identity) ||
        lane.transit_state_head == 0U || lane.actor_id.slot != selector.transit_lane) {
      return D4PopulationAdmissionStatusV1::InvalidLane;
    }
    ActorView actor{};
    if (!request.actor_roster->try_view(lane.actor_id, actor) || actor.defeated ||
        actor.id != lane.actor_id || actor.identity != lane.stable_actor_identity) {
      return D4PopulationAdmissionStatusV1::InvalidActor;
    }
    const auto &resident = population.residents[selector.resident_index];
    if (!valid_lifecycle(resident.lifecycle)) return D4PopulationAdmissionStatusV1::InvalidLifecycle;
    const auto &resident_candidate = resident.candidate;
    if (embodiment::validate_embodiment(resident_candidate.embodiment) != embodiment::EmbodimentStatus::Ready) {
      return D4PopulationAdmissionStatusV1::InvalidEmbodiment;
    }
    embodiment::EmbodimentAdmissionReceiptV1 expected_embodiment{};
    if (embodiment::admit_embodiment(resident_candidate.embodiment, expected_embodiment) !=
            embodiment::EmbodimentStatus::Ready ||
        std::memcmp(&expected_embodiment, &resident_candidate.embodiment_admission,
                    sizeof(expected_embodiment)) != 0) {
      return D4PopulationAdmissionStatusV1::InvalidEmbodiment;
    }
    if (lane.stable_actor_identity.universe_generation != population.population_identity ||
        lane.stable_actor_identity.spawn_serial != resident_candidate.stable_identity) {
      return D4PopulationAdmissionStatusV1::InvalidIdentity;
    }
    roster::EnemyTierV1 tier = roster::EnemyTierV1::Ordinary;
    std::uint8_t doctrine = 0U;
    if (is_enemy_role(resident_candidate.role)) {
      if (selector.roster_entry_index >= enemy_roster.entry_count) return D4PopulationAdmissionStatusV1::InvalidRoster;
      const auto &entry = enemy_roster.entries[selector.roster_entry_index];
      if (std::memcmp(&resident_candidate.enemy_roster.roster, &enemy_roster, sizeof(enemy_roster)) != 0 ||
          std::memcmp(&resident_candidate.enemy_roster.admission, &roster_receipt, sizeof(roster_receipt)) != 0 ||
          entry.stable_enemy_identity != resident_candidate.stable_identity ||
          entry.embodiment.canonical_digest != resident_candidate.embodiment.canonical_digest ||
          entry.embodiment_admission.manifest_digest != resident_candidate.embodiment_admission.manifest_digest ||
          !role_matches_tier(resident_candidate.role, entry.tier)) {
        return D4PopulationAdmissionStatusV1::InvalidRoster;
      }
      tier = entry.tier;
      doctrine = static_cast<std::uint8_t>(entry.doctrine);
      ++hostile_count;
      if (hostile_count > kD4PopulationAdmissionMaximumGeneratedHostiles) {
        return D4PopulationAdmissionStatusV1::InvalidCount;
      }
    } else if (selector.roster_entry_index != kNoRosterEntry) {
      return D4PopulationAdmissionStatusV1::InvalidRole;
    }
    for (std::size_t prior = 0U; prior < index; ++prior) {
      const auto &other = candidate.bindings[prior];
      if (other.resident_identity == resident_candidate.stable_identity || other.actor_id == lane.actor_id ||
          other.stable_actor_identity == lane.stable_actor_identity || other.transit_lane == selector.transit_lane ||
          other.issuer_lane == selector.issuer_lane ||
          (selector.roster_entry_index != kNoRosterEntry &&
           other.roster_entry_index == selector.roster_entry_index)) {
        return D4PopulationAdmissionStatusV1::DuplicateMapping;
      }
    }
    D4PopulationResidentBindingV1 binding{};
    binding.population_identity = population.population_identity;
    binding.population_state_digest = population.canonical_digest;
    binding.enemy_roster_identity = enemy_roster.roster_identity;
    binding.enemy_roster_digest = enemy_roster.canonical_digest;
    binding.resident_identity = resident_candidate.stable_identity;
    binding.law_generation_head = population.receipts.law_generation_head;
    binding.habitat_receipt_id = resident.current_habitat_receipt_id;
    binding.faction_receipt_id = resident_candidate.faction_receipt_id;
    binding.doctrine_receipt_id = enemy_roster.receipts.doctrine_receipt_id;
    binding.event_head = population.last_event_identity;
    binding.lifecycle_proper_time = resident.lifecycle_proper_time;
    binding.transit_state_head = lane.transit_state_head;
    binding.issuer_sequence_head = lane.issuer_sequence_head;
    binding.stable_actor_identity = lane.stable_actor_identity;
    binding.actor_id = lane.actor_id;
    binding.resident_index = selector.resident_index;
    binding.roster_entry_index = selector.roster_entry_index;
    binding.transit_lane = selector.transit_lane;
    binding.issuer_lane = selector.issuer_lane;
    binding.resident_role = resident_candidate.role;
    binding.roster_tier = tier;
    binding.lifecycle = resident.lifecycle;
    binding.doctrine = doctrine;
    seal_binding(binding);
    candidate.bindings[index] = binding;
  }
  candidate.receipt.population_identity = population.population_identity;
  candidate.receipt.population_state_digest = population.canonical_digest;
  candidate.receipt.enemy_roster_digest = enemy_roster.canonical_digest;
  candidate.receipt.event_head = population.last_event_identity;
  candidate.receipt.pending_event_identity = request.pending_event_identity;
  candidate.receipt.pending_event_sequence = request.pending_event_sequence;
  candidate.receipt.retained_bytes = static_cast<std::uint16_t>(sizeof(candidate));
  candidate.receipt.scratch_bytes = 0U;
  candidate.receipt.candidate_work_units = static_cast<std::uint16_t>(request.binding_count * 4U);
  candidate.receipt.binding_count = request.binding_count;
  candidate.receipt.pending_event_count = request.pending_event_count;
  seal_result(candidate);
  const auto status = validate_d4_population_result(candidate);
  if (status != D4PopulationAdmissionStatusV1::Ready) return status;
  output = candidate;
  return D4PopulationAdmissionStatusV1::Ready;
}

} // namespace latticewake::sim::actors::population
