#include "actors/population/population_lifecycle_v1.hpp"

#include <cstring>
#include <limits>
#include <type_traits>

namespace latticewake::actors::population {
namespace {

constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;

void mix_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T> void mix(std::uint64_t &hash, T value) noexcept {
  static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0U; index < sizeof(normalized); ++index)
    mix_byte(hash, static_cast<std::uint8_t>(normalized >> (index * 8U)));
}

template <typename T, std::size_t N>
void mix_array(std::uint64_t &hash, const std::array<T, N> &values) noexcept {
  for (const auto value : values) mix(hash, value);
}

template <typename T, std::size_t N>
bool all_zero(const std::array<T, N> &values) noexcept {
  for (const auto value : values)
    if (value != static_cast<T>(0)) return false;
  return true;
}

bool valid_receipts(const PopulationLawReceiptsV1 &value) noexcept {
  return value.law_generation_head != 0U && value.habitat_receipt_id != 0U &&
         value.economy_receipt_id != 0U && value.campaign_receipt_id != 0U &&
         all_zero(value.reserved);
}

bool valid_role(const ResidentRoleV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(ResidentRoleV1::BossComponent);
}

bool valid_lifecycle(const ResidentLifecycleV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(ResidentLifecycleV1::Coarsened);
}

bool valid_event_kind(const PopulationEventKindV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(PopulationEventKindV1::CoarsenResident);
}

bool is_enemy_role(const ResidentRoleV1 value) noexcept {
  return value == ResidentRoleV1::OrdinaryEnemy || value == ResidentRoleV1::EliteEnemy ||
         value == ResidentRoleV1::EnemyChampion || value == ResidentRoleV1::Echo ||
         value == ResidentRoleV1::Rival || value == ResidentRoleV1::Miniboss ||
         value == ResidentRoleV1::BossComponent;
}

bool role_matches_tier(const ResidentRoleV1 role,
                       const sim::encounter::generation::EnemyTierV1 tier) noexcept {
  using sim::encounter::generation::EnemyTierV1;
  return (role == ResidentRoleV1::OrdinaryEnemy && tier == EnemyTierV1::Ordinary) ||
         (role == ResidentRoleV1::EliteEnemy && tier == EnemyTierV1::Elite) ||
         (role == ResidentRoleV1::EnemyChampion && tier == EnemyTierV1::EnemyChampion) ||
         (role == ResidentRoleV1::Echo && tier == EnemyTierV1::Echo) ||
         (role == ResidentRoleV1::Rival && tier == EnemyTierV1::RivalSquad) ||
         (role == ResidentRoleV1::Miniboss && tier == EnemyTierV1::Miniboss) ||
         (role == ResidentRoleV1::BossComponent && tier == EnemyTierV1::MultiBodyBoss);
}

bool valid_roster_binding(const EnemyRosterBindingV1 &binding,
                          std::uint64_t law_head) noexcept {
  namespace roster = sim::encounter::generation;
  if (!all_zero(binding.reserved) ||
      roster::validate_enemy_roster(binding.roster) != roster::EnemyRosterStatusV1::Ready ||
      binding.roster.receipts.law_generation_head != law_head)
    return false;
  roster::EnemyRosterRequestV1 request{};
  request.roster_identity = binding.roster.roster_identity;
  request.explicit_seed = binding.roster.explicit_seed;
  request.receipts = binding.roster.receipts;
  request.entry_count = binding.roster.entry_count;
  for (std::size_t index = 0U; index < request.entry_count; ++index)
    request.entries[index] = binding.roster.entries[index];
  roster::EnemyRosterGenerationResultV1 expected{};
  return roster::generate_enemy_roster(request, expected) == roster::EnemyRosterStatusV1::Ready &&
         std::memcmp(&expected.roster, &binding.roster, sizeof(expected.roster)) == 0 &&
         std::memcmp(&expected.admission, &binding.admission, sizeof(expected.admission)) == 0;
}

bool empty_roster_binding(const EnemyRosterBindingV1 &binding) noexcept {
  const EnemyRosterBindingV1 empty{};
  return std::memcmp(&binding, &empty, sizeof(binding)) == 0;
}

bool valid_origin_grammar(const sim::actors::embodiment::OriginGrammarV1 value) noexcept {
  return static_cast<unsigned>(value) <=
         static_cast<unsigned>(sim::actors::embodiment::OriginGrammarV1::FieldCondensation);
}

PopulationStatusV1 validate_candidate(const ResidentCandidateV1 &candidate,
                                      const PopulationLawReceiptsV1 &receipts) noexcept {
  namespace embodiment = sim::actors::embodiment;
  if (candidate.stable_identity == 0U || candidate.stable_identity != candidate.embodiment.stable_identity)
    return PopulationStatusV1::InvalidIdentity;
  if (!valid_role(candidate.role) || !all_zero(candidate.reserved)) return PopulationStatusV1::InvalidEnum;
  if (candidate.culture_receipt_id == 0U || candidate.faction_receipt_id == 0U ||
      candidate.role_receipt_id == 0U || candidate.ethical_disposition_receipt_id == 0U)
    return PopulationStatusV1::InvalidReceipt;
  if (embodiment::validate_embodiment(candidate.embodiment) != embodiment::EmbodimentStatus::Ready)
    return PopulationStatusV1::InvalidEmbodiment;
  embodiment::EmbodimentAdmissionReceiptV1 expected{};
  if (embodiment::admit_embodiment(candidate.embodiment, expected) != embodiment::EmbodimentStatus::Ready ||
      std::memcmp(&expected, &candidate.embodiment_admission, sizeof(expected)) != 0)
    return PopulationStatusV1::InvalidEmbodimentAdmission;
  if (candidate.embodiment_admission.law_generation_head != receipts.law_generation_head ||
      candidate.embodiment_admission.habitat_receipt_id != candidate.embodiment.receipts.habitat_receipt_id ||
      candidate.embodiment.receipts.habitat_receipt_id != receipts.habitat_receipt_id)
    return PopulationStatusV1::InvalidReceipt;
  if (!valid_origin_grammar(candidate.origin.grammar) ||
      candidate.origin.grammar != candidate.embodiment.origin ||
      candidate.origin.causal_event_identity == 0U || candidate.origin.habitat_receipt_id != receipts.habitat_receipt_id ||
      candidate.origin.mature_after_proper_time <= candidate.origin.commenced_proper_time ||
      (candidate.origin.matter_cost_units == 0U && candidate.origin.energy_cost_units == 0U) ||
      !all_zero(candidate.origin.reserved0) || !all_zero(candidate.origin.reserved1))
    return PopulationStatusV1::InvalidReceipt;
  if (is_enemy_role(candidate.role)) {
    if (!valid_roster_binding(candidate.enemy_roster, receipts.law_generation_head))
      return PopulationStatusV1::InvalidEnemyRosterReceipt;
    bool member = false;
    for (std::size_t index = 0U; index < candidate.enemy_roster.roster.entry_count; ++index) {
      const auto &entry = candidate.enemy_roster.roster.entries[index];
      if (entry.stable_enemy_identity == candidate.stable_identity &&
          entry.embodiment.canonical_digest == candidate.embodiment.canonical_digest &&
          entry.embodiment_admission.manifest_digest == candidate.embodiment_admission.manifest_digest &&
          role_matches_tier(candidate.role, entry.tier)) {
        member = true;
      }
    }
    if (!member) return PopulationStatusV1::InvalidEnemyRosterReceipt;
  } else if (!empty_roster_binding(candidate.enemy_roster)) {
    return PopulationStatusV1::InvalidEnemyRosterReceipt;
  }
  return PopulationStatusV1::Ready;
}

std::uint64_t digest_resident(const ResidentRecordV1 &resident) noexcept;

bool empty_resident(const ResidentRecordV1 &resident) noexcept {
  // Do not compare padding bytes: canonical empty means the fully declared
  // semantic record equals its value-initialized form, including reservations.
  const ResidentRecordV1 canonical_empty{};
  return digest_resident(resident) == digest_resident(canonical_empty) &&
         resident.candidate.embodiment.contract_version == sim::actors::embodiment::kEmbodimentContractVersion &&
         resident.candidate.embodiment.canonical_size == 0U &&
         resident.candidate.embodiment.canonical_digest == 0U &&
         resident.candidate.embodiment.stable_identity == 0U &&
         resident.candidate.embodiment.generation_seed == 0U &&
         resident.candidate.embodiment.receipts.law_generation_head == 0U &&
         resident.candidate.embodiment.receipts.habitat_receipt_id == 0U &&
         resident.candidate.embodiment.receipts.material_receipt_id == 0U &&
         resident.candidate.embodiment.receipts.climate_receipt_id == 0U &&
         all_zero(resident.candidate.embodiment.reserved0) &&
         all_zero(resident.candidate.embodiment.reserved1) &&
         all_zero(resident.candidate.embodiment.dimensional_access.reserved);
}

bool empty_aggregate(const AggregatePopulationCellV1 &aggregate) noexcept {
  return aggregate.cell_identity == 0U && aggregate.habitat_receipt_id == 0U &&
         aggregate.culture_receipt_id == 0U && aggregate.faction_receipt_id == 0U &&
         aggregate.causal_provenance_event_identity == 0U &&
         aggregate.aggregate_count == 0U && aggregate.matter_units == 0U &&
         aggregate.energy_units == 0U && all_zero(aggregate.reserved);
}

PopulationStatusV1 add_checked(std::uint64_t &total, std::uint64_t value) noexcept {
  if (value > std::numeric_limits<std::uint64_t>::max() - total)
    return PopulationStatusV1::RefinementDrift;
  total += value;
  return PopulationStatusV1::Ready;
}

PopulationStatusV1 resident_index(const PopulationLifecycleStateV1 &state,
                                  std::uint64_t identity, std::size_t &output) noexcept {
  for (std::size_t index = 0U; index < state.resident_record_count; ++index) {
    if (state.residents[index].candidate.stable_identity == identity) {
      output = index;
      return PopulationStatusV1::Ready;
    }
  }
  return PopulationStatusV1::OrphanedEvent;
}

bool has_resident_identity(const PopulationLifecycleStateV1 &state,
                           std::uint64_t identity) noexcept {
  std::size_t ignored = 0U;
  return resident_index(state, identity, ignored) == PopulationStatusV1::Ready;
}

std::uint64_t digest_candidate(const ResidentCandidateV1 &candidate) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, candidate.stable_identity); mix(hash, candidate.embodiment.canonical_digest);
  mix(hash, candidate.embodiment_admission.manifest_digest);
  mix(hash, candidate.embodiment_admission.stable_identity);
  mix(hash, candidate.embodiment_admission.law_generation_head);
  mix(hash, candidate.embodiment_admission.habitat_receipt_id);
  mix(hash, candidate.embodiment_admission.mechanical_domain_count);
  mix(hash, candidate.enemy_roster.roster.canonical_digest);
  mix(hash, candidate.enemy_roster.roster.roster_identity);
  mix(hash, candidate.enemy_roster.admission.contract_version);
  mix(hash, candidate.enemy_roster.admission.canonical_size);
  mix(hash, candidate.enemy_roster.admission.roster_digest);
  mix(hash, candidate.enemy_roster.admission.roster_identity);
  mix(hash, candidate.enemy_roster.admission.law_generation_head);
  mix(hash, candidate.enemy_roster.admission.retained_bytes);
  mix(hash, candidate.enemy_roster.admission.scratch_bytes);
  mix(hash, candidate.enemy_roster.admission.candidate_work_units);
  mix(hash, candidate.enemy_roster.admission.entry_count); mix(hash, candidate.enemy_roster.admission.boss_count);
  mix_array(hash, candidate.enemy_roster.admission.reserved); mix_array(hash, candidate.enemy_roster.reserved);
  mix(hash, candidate.origin.grammar); mix_array(hash, candidate.origin.reserved0);
  mix(hash, candidate.origin.causal_event_identity); mix(hash, candidate.origin.parent_or_predecessor_identity);
  mix(hash, candidate.origin.habitat_receipt_id); mix(hash, candidate.origin.commenced_proper_time);
  mix(hash, candidate.origin.mature_after_proper_time); mix(hash, candidate.origin.matter_cost_units);
  mix(hash, candidate.origin.energy_cost_units); mix_array(hash, candidate.origin.reserved1);
  mix(hash, candidate.culture_receipt_id); mix(hash, candidate.faction_receipt_id);
  mix(hash, candidate.role_receipt_id); mix(hash, candidate.ethical_disposition_receipt_id);
  mix(hash, candidate.role); mix_array(hash, candidate.reserved);
  return hash;
}

std::uint64_t digest_resident(const ResidentRecordV1 &resident) noexcept {
  std::uint64_t hash = digest_candidate(resident.candidate);
  mix(hash, resident.lifecycle); mix_array(hash, resident.reserved0);
  mix(hash, resident.current_habitat_receipt_id); mix(hash, resident.lifecycle_proper_time);
  mix(hash, resident.vitality_units); mix(hash, resident.maximum_vitality_units); mix(hash, resident.carried_matter_units);
  mix(hash, resident.carried_energy_units); mix_array(hash, resident.reserved1);
  return hash;
}

std::uint64_t digest_aggregate(const AggregatePopulationCellV1 &aggregate) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, aggregate.cell_identity); mix(hash, aggregate.habitat_receipt_id);
  mix(hash, aggregate.culture_receipt_id); mix(hash, aggregate.faction_receipt_id);
  mix(hash, aggregate.causal_provenance_event_identity);
  mix(hash, aggregate.aggregate_count); mix(hash, aggregate.matter_units); mix(hash, aggregate.energy_units);
  mix_array(hash, aggregate.reserved);
  return hash;
}

std::uint64_t digest_state(const PopulationLifecycleStateV1 &state) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, state.contract_version); mix(hash, sizeof(state)); mix(hash, state.population_identity);
  mix(hash, state.receipts.law_generation_head); mix(hash, state.receipts.habitat_receipt_id);
  mix(hash, state.receipts.economy_receipt_id); mix(hash, state.receipts.campaign_receipt_id);
  mix_array(hash, state.receipts.reserved); mix(hash, state.proper_time);
  mix(hash, state.last_event_identity); mix(hash, state.last_event_sequence);
  mix(hash, state.total_matter_units); mix(hash, state.total_energy_units);
  mix(hash, state.available_matter_units); mix(hash, state.available_energy_units);
  mix(hash, state.resident_record_count); mix(hash, state.aggregate_cell_count); mix_array(hash, state.reserved0);
  for (const auto &resident : state.residents) mix(hash, digest_resident(resident));
  for (const auto &aggregate : state.aggregates) mix(hash, digest_aggregate(aggregate));
  mix_array(hash, state.reserved1);
  return hash;
}

PopulationStatusV1 check_event_header(const PopulationLifecycleStateV1 &state,
                                      const PopulationEventV1 &event) noexcept {
  if (event.cancellation_requested > 1U) return PopulationStatusV1::InvalidCancellation;
  if (event.cancellation_requested != 0U) return PopulationStatusV1::Cancelled;
  if (!valid_event_kind(event.kind) || !all_zero(event.reserved0) || !all_zero(event.reserved1) ||
      !all_zero(event.reserved2)) return PopulationStatusV1::InvalidEnum;
  if (event.event_identity == 0U || event.event_sequence == 0U) return PopulationStatusV1::InvalidIdentity;
  if (event.event_identity == state.last_event_identity || event.event_sequence == state.last_event_sequence)
    return PopulationStatusV1::DuplicateEvent;
  if (event.event_identity < state.last_event_identity || event.event_sequence < state.last_event_sequence ||
      event.proper_time < state.proper_time) return PopulationStatusV1::BackdatedEvent;
  if (state.last_event_sequence == std::numeric_limits<std::uint64_t>::max() ||
      event.event_sequence != state.last_event_sequence + 1U) return PopulationStatusV1::BackdatedEvent;
  if (event.aggregate_cell_index >= state.aggregate_cell_count &&
      (event.kind == PopulationEventKindV1::RefineAggregate || event.kind == PopulationEventKindV1::CoarsenResident))
    return PopulationStatusV1::AggregateUnavailable;
  return PopulationStatusV1::Ready;
}

PopulationStatusV1 debit_available(PopulationLifecycleStateV1 &state,
                                   std::uint32_t matter, std::uint32_t energy) noexcept {
  if (matter > state.available_matter_units || energy > state.available_energy_units)
    return PopulationStatusV1::ResourceNegative;
  state.available_matter_units -= matter;
  state.available_energy_units -= energy;
  return PopulationStatusV1::Ready;
}

PopulationStatusV1 append_candidate(PopulationLifecycleStateV1 &state,
                                    const ResidentCandidateV1 &candidate,
                                    std::uint64_t event_time) noexcept {
  if (state.resident_record_count >= kMaximumRefinedResidents) return PopulationStatusV1::CapacityReached;
  if (has_resident_identity(state, candidate.stable_identity)) return PopulationStatusV1::RetiredResurrection;
  const auto candidate_status = validate_candidate(candidate, state.receipts);
  if (candidate_status != PopulationStatusV1::Ready) return candidate_status;
  if (candidate.origin.causal_event_identity != state.last_event_identity ||
      candidate.origin.commenced_proper_time != event_time) return PopulationStatusV1::OrphanedEvent;
  ResidentRecordV1 resident{};
  resident.candidate = candidate;
  resident.lifecycle = ResidentLifecycleV1::Developing;
  resident.current_habitat_receipt_id = candidate.origin.habitat_receipt_id;
  resident.lifecycle_proper_time = event_time;
  resident.vitality_units = 100U;
  resident.maximum_vitality_units = 100U;
  resident.carried_matter_units = candidate.origin.matter_cost_units;
  resident.carried_energy_units = candidate.origin.energy_cost_units;
  state.residents[state.resident_record_count] = resident;
  ++state.resident_record_count;
  return PopulationStatusV1::Ready;
}

} // namespace

void seal_population_state(PopulationLifecycleStateV1 &state) noexcept {
  state.contract_version = kPopulationLifecycleContractVersion;
  state.canonical_size = static_cast<std::uint32_t>(sizeof(state));
  state.canonical_digest = digest_state(state);
}

PopulationStatusV1 validate_population_state(const PopulationLifecycleStateV1 &state) noexcept {
  if (state.contract_version != kPopulationLifecycleContractVersion) return PopulationStatusV1::InvalidVersion;
  if (state.canonical_size != sizeof(state) || state.canonical_digest != digest_state(state))
    return PopulationStatusV1::NonCanonicalDigest;
  if (state.population_identity == 0U || !valid_receipts(state.receipts) || !all_zero(state.reserved0) ||
      !all_zero(state.reserved1)) return PopulationStatusV1::InvalidReceipt;
  if (state.resident_record_count > kMaximumRefinedResidents ||
      state.aggregate_cell_count > kMaximumAggregatePopulationCells)
    return PopulationStatusV1::InvalidCount;
  std::uint64_t matter = state.available_matter_units;
  std::uint64_t energy = state.available_energy_units;
  for (std::size_t index = 0U; index < state.aggregate_cell_count; ++index) {
    const auto &aggregate = state.aggregates[index];
    if (aggregate.cell_identity == 0U || aggregate.habitat_receipt_id != state.receipts.habitat_receipt_id ||
        aggregate.culture_receipt_id == 0U || aggregate.faction_receipt_id == 0U ||
        aggregate.causal_provenance_event_identity == 0U || !all_zero(aggregate.reserved))
      return PopulationStatusV1::InvalidReceipt;
    for (std::size_t prior = 0U; prior < index; ++prior)
      if (state.aggregates[prior].cell_identity == aggregate.cell_identity)
        return PopulationStatusV1::DuplicateIdentity;
    if (add_checked(matter, aggregate.matter_units) != PopulationStatusV1::Ready ||
        add_checked(energy, aggregate.energy_units) != PopulationStatusV1::Ready)
      return PopulationStatusV1::RefinementDrift;
  }
  for (std::size_t index = state.aggregate_cell_count; index < kMaximumAggregatePopulationCells; ++index)
    if (!empty_aggregate(state.aggregates[index])) return PopulationStatusV1::InvalidCount;
  for (std::size_t index = 0U; index < state.resident_record_count; ++index) {
    const auto &resident = state.residents[index];
    if (validate_candidate(resident.candidate, state.receipts) != PopulationStatusV1::Ready ||
        !valid_lifecycle(resident.lifecycle) || !all_zero(resident.reserved0) ||
        !all_zero(resident.reserved1) || resident.current_habitat_receipt_id == 0U ||
        resident.lifecycle_proper_time > state.proper_time ||
        ((resident.lifecycle != ResidentLifecycleV1::Retired && resident.lifecycle != ResidentLifecycleV1::Coarsened) &&
         (resident.maximum_vitality_units == 0U || resident.vitality_units > resident.maximum_vitality_units)) ||
        resident.candidate.origin.causal_event_identity > state.last_event_identity)
      return PopulationStatusV1::InvalidReceipt;
    if ((resident.lifecycle == ResidentLifecycleV1::Active || resident.lifecycle == ResidentLifecycleV1::Injured ||
         resident.lifecycle == ResidentLifecycleV1::Dormant || resident.lifecycle == ResidentLifecycleV1::Migrating) &&
        resident.lifecycle_proper_time < resident.candidate.origin.mature_after_proper_time)
      return PopulationStatusV1::InstantMaturity;
    if ((resident.lifecycle == ResidentLifecycleV1::Retired || resident.lifecycle == ResidentLifecycleV1::Coarsened) &&
        (resident.carried_matter_units != 0U || resident.carried_energy_units != 0U || resident.vitality_units != 0U ||
         resident.maximum_vitality_units != 0U))
      return PopulationStatusV1::RefinementDrift;
    for (std::size_t prior = 0U; prior < index; ++prior)
      if (state.residents[prior].candidate.stable_identity == resident.candidate.stable_identity)
        return PopulationStatusV1::DuplicateIdentity;
    if (add_checked(matter, resident.carried_matter_units) != PopulationStatusV1::Ready ||
        add_checked(energy, resident.carried_energy_units) != PopulationStatusV1::Ready)
      return PopulationStatusV1::RefinementDrift;
  }
  for (std::size_t index = state.resident_record_count; index < kMaximumRefinedResidents; ++index)
    if (!empty_resident(state.residents[index])) return PopulationStatusV1::InvalidCount;
  if (matter != state.total_matter_units || energy != state.total_energy_units)
    return PopulationStatusV1::RefinementDrift;
  return PopulationStatusV1::Ready;
}

PopulationStatusV1 initialize_population(const PopulationInitializeRequestV1 &request,
                                         PopulationLifecycleStateV1 &output) noexcept {
  if (request.cancellation_requested > 1U) return PopulationStatusV1::InvalidCancellation;
  if (request.cancellation_requested != 0U) return PopulationStatusV1::Cancelled;
  if (request.population_identity == 0U) return PopulationStatusV1::InvalidIdentity;
  if (!valid_receipts(request.receipts) || !all_zero(request.reserved0) || !all_zero(request.reserved1))
    return PopulationStatusV1::InvalidReceipt;
  if (request.aggregate_cell_count > kMaximumAggregatePopulationCells) return PopulationStatusV1::InvalidCount;
  PopulationLifecycleStateV1 candidate{};
  candidate.population_identity = request.population_identity;
  candidate.receipts = request.receipts;
  candidate.total_matter_units = request.initial_matter_units;
  candidate.total_energy_units = request.initial_energy_units;
  candidate.available_matter_units = request.initial_matter_units;
  candidate.available_energy_units = request.initial_energy_units;
  candidate.aggregate_cell_count = request.aggregate_cell_count;
  for (std::size_t index = 0U; index < request.aggregate_cell_count; ++index) {
    candidate.aggregates[index] = request.aggregates[index];
    const auto &aggregate = candidate.aggregates[index];
    if (aggregate.matter_units > candidate.available_matter_units ||
        aggregate.energy_units > candidate.available_energy_units) return PopulationStatusV1::ResourceNegative;
    candidate.available_matter_units -= aggregate.matter_units;
    candidate.available_energy_units -= aggregate.energy_units;
  }
  seal_population_state(candidate);
  const auto status = validate_population_state(candidate);
  if (status != PopulationStatusV1::Ready) return status;
  output = candidate;
  return PopulationStatusV1::Ready;
}

PopulationStatusV1 apply_population_event(const PopulationLifecycleStateV1 &state,
                                          const PopulationEventV1 &event,
                                          PopulationLifecycleStateV1 &output,
                                          PopulationEventReceiptV1 &receipt) noexcept {
  if (event.cancellation_requested > 1U) return PopulationStatusV1::InvalidCancellation;
  if (event.cancellation_requested != 0U) return PopulationStatusV1::Cancelled;
  const auto state_status = validate_population_state(state);
  if (state_status != PopulationStatusV1::Ready) return state_status;
  const auto header_status = check_event_header(state, event);
  if (header_status != PopulationStatusV1::Ready) return header_status;
  PopulationLifecycleStateV1 candidate = state;
  candidate.proper_time = event.proper_time;
  candidate.last_event_identity = event.event_identity;
  candidate.last_event_sequence = event.event_sequence;
  PopulationStatusV1 status = PopulationStatusV1::Ready;
  std::size_t resident_slot = 0U;
  switch (event.kind) {
  case PopulationEventKindV1::BeginOrigin:
  case PopulationEventKindV1::BeginReplacementOrigin: {
    if (event.target_resident_identity == 0U || event.target_resident_identity != event.candidate.stable_identity ||
        event.destination_habitat_receipt_id != 0U || event.vitality_delta_units != 0U ||
        event.repair_matter_units != 0U || event.repair_energy_units != 0U)
      return PopulationStatusV1::InvalidIdentity;
    if (event.candidate.origin.causal_event_identity != event.event_identity ||
        event.candidate.origin.commenced_proper_time != event.proper_time)
      return PopulationStatusV1::OrphanedEvent;
    if (event.kind == PopulationEventKindV1::BeginReplacementOrigin) {
      if (event.candidate.origin.parent_or_predecessor_identity == 0U ||
          resident_index(state, event.candidate.origin.parent_or_predecessor_identity, resident_slot) != PopulationStatusV1::Ready ||
          state.residents[resident_slot].lifecycle != ResidentLifecycleV1::Retired)
        return PopulationStatusV1::OrphanedEvent;
    } else if (event.candidate.origin.parent_or_predecessor_identity != 0U &&
               !has_resident_identity(state, event.candidate.origin.parent_or_predecessor_identity)) {
      return PopulationStatusV1::OrphanedEvent;
    }
    status = validate_candidate(event.candidate, state.receipts);
    if (status != PopulationStatusV1::Ready) return status;
    status = debit_available(candidate, event.candidate.origin.matter_cost_units,
                             event.candidate.origin.energy_cost_units);
    if (status != PopulationStatusV1::Ready) return status;
    status = append_candidate(candidate, event.candidate, event.proper_time);
    break;
  }
  case PopulationEventKindV1::RefineAggregate: {
    if (event.target_resident_identity == 0U || event.target_resident_identity != event.candidate.stable_identity ||
        event.candidate.origin.causal_event_identity != event.event_identity ||
        event.candidate.origin.commenced_proper_time != event.proper_time)
      return PopulationStatusV1::OrphanedEvent;
    status = validate_candidate(event.candidate, state.receipts);
    if (status != PopulationStatusV1::Ready) return status;
    auto &aggregate = candidate.aggregates[event.aggregate_cell_index];
    if (aggregate.aggregate_count == 0U || event.candidate.origin.habitat_receipt_id != aggregate.habitat_receipt_id ||
        event.candidate.culture_receipt_id != aggregate.culture_receipt_id ||
        event.candidate.faction_receipt_id != aggregate.faction_receipt_id)
      return PopulationStatusV1::AggregateUnavailable;
    if (event.candidate.origin.parent_or_predecessor_identity != aggregate.causal_provenance_event_identity)
      return PopulationStatusV1::OrphanedEvent;
    if (event.candidate.origin.matter_cost_units > aggregate.matter_units ||
        event.candidate.origin.energy_cost_units > aggregate.energy_units)
      return PopulationStatusV1::ResourceNegative;
    --aggregate.aggregate_count;
    aggregate.matter_units -= event.candidate.origin.matter_cost_units;
    aggregate.energy_units -= event.candidate.origin.energy_cost_units;
    status = append_candidate(candidate, event.candidate, event.proper_time);
    break;
  }
  default:
    status = resident_index(state, event.target_resident_identity, resident_slot);
    if (status != PopulationStatusV1::Ready) return status;
    break;
  }
  if (status != PopulationStatusV1::Ready) return status;
  if (event.kind != PopulationEventKindV1::BeginOrigin && event.kind != PopulationEventKindV1::BeginReplacementOrigin &&
      event.kind != PopulationEventKindV1::RefineAggregate) {
    auto &resident = candidate.residents[resident_slot];
    const auto old_lifecycle = resident.lifecycle;
    switch (event.kind) {
    case PopulationEventKindV1::Mature:
      if (old_lifecycle != ResidentLifecycleV1::Developing) return PopulationStatusV1::InvalidTransition;
      if (event.proper_time < resident.candidate.origin.mature_after_proper_time) return PopulationStatusV1::InstantMaturity;
      resident.lifecycle = ResidentLifecycleV1::Active;
      break;
    case PopulationEventKindV1::Injury:
      if ((old_lifecycle != ResidentLifecycleV1::Active && old_lifecycle != ResidentLifecycleV1::Injured) ||
          event.vitality_delta_units == 0U || event.vitality_delta_units > resident.vitality_units)
        return PopulationStatusV1::InvalidTransition;
      resident.vitality_units -= event.vitality_delta_units;
      resident.lifecycle = ResidentLifecycleV1::Injured;
      break;
    case PopulationEventKindV1::Repair:
      if (old_lifecycle != ResidentLifecycleV1::Injured || event.vitality_delta_units == 0U ||
          event.repair_matter_units == 0U || event.repair_energy_units == 0U)
        return PopulationStatusV1::InvalidTransition;
      status = debit_available(candidate, event.repair_matter_units, event.repair_energy_units);
      if (status != PopulationStatusV1::Ready) return status;
      if (event.vitality_delta_units > resident.maximum_vitality_units - resident.vitality_units)
        return PopulationStatusV1::ResourceNegative;
      if (event.repair_matter_units > std::numeric_limits<std::uint32_t>::max() - resident.carried_matter_units ||
          event.repair_energy_units > std::numeric_limits<std::uint32_t>::max() - resident.carried_energy_units)
        return PopulationStatusV1::ResourceNegative;
      resident.vitality_units += event.vitality_delta_units;
      resident.carried_matter_units += event.repair_matter_units;
      resident.carried_energy_units += event.repair_energy_units;
      resident.lifecycle = ResidentLifecycleV1::Active;
      break;
    case PopulationEventKindV1::EnterDormancy:
      if (old_lifecycle != ResidentLifecycleV1::Active && old_lifecycle != ResidentLifecycleV1::Injured)
        return PopulationStatusV1::InvalidTransition;
      resident.lifecycle = ResidentLifecycleV1::Dormant;
      break;
    case PopulationEventKindV1::Wake:
      if (old_lifecycle != ResidentLifecycleV1::Dormant && old_lifecycle != ResidentLifecycleV1::Migrating)
        return PopulationStatusV1::InvalidTransition;
      resident.lifecycle = ResidentLifecycleV1::Active;
      break;
    case PopulationEventKindV1::Migrate:
      if ((old_lifecycle != ResidentLifecycleV1::Active && old_lifecycle != ResidentLifecycleV1::Injured &&
           old_lifecycle != ResidentLifecycleV1::Dormant) || event.destination_habitat_receipt_id == 0U)
        return PopulationStatusV1::InvalidTransition;
      resident.current_habitat_receipt_id = event.destination_habitat_receipt_id;
      resident.lifecycle = ResidentLifecycleV1::Migrating;
      break;
    case PopulationEventKindV1::Retire:
      if (old_lifecycle == ResidentLifecycleV1::Retired || old_lifecycle == ResidentLifecycleV1::Coarsened)
        return PopulationStatusV1::RetiredResurrection;
      if (resident.carried_matter_units > std::numeric_limits<std::uint64_t>::max() - candidate.available_matter_units ||
          resident.carried_energy_units > std::numeric_limits<std::uint64_t>::max() - candidate.available_energy_units)
        return PopulationStatusV1::RefinementDrift;
      candidate.available_matter_units += resident.carried_matter_units;
      candidate.available_energy_units += resident.carried_energy_units;
      resident.carried_matter_units = 0U; resident.carried_energy_units = 0U; resident.vitality_units = 0U;
      resident.maximum_vitality_units = 0U;
      resident.lifecycle = ResidentLifecycleV1::Retired;
      break;
    case PopulationEventKindV1::CoarsenResident: {
      if (old_lifecycle == ResidentLifecycleV1::Retired || old_lifecycle == ResidentLifecycleV1::Coarsened)
        return PopulationStatusV1::RetiredResurrection;
      auto &aggregate = candidate.aggregates[event.aggregate_cell_index];
      if (aggregate.habitat_receipt_id != resident.current_habitat_receipt_id ||
          aggregate.culture_receipt_id != resident.candidate.culture_receipt_id ||
          aggregate.faction_receipt_id != resident.candidate.faction_receipt_id ||
          aggregate.aggregate_count == std::numeric_limits<std::uint32_t>::max() ||
          resident.carried_matter_units > std::numeric_limits<std::uint32_t>::max() - aggregate.matter_units ||
          resident.carried_energy_units > std::numeric_limits<std::uint32_t>::max() - aggregate.energy_units)
        return PopulationStatusV1::RefinementDrift;
      ++aggregate.aggregate_count;
      aggregate.matter_units += resident.carried_matter_units;
      aggregate.energy_units += resident.carried_energy_units;
      aggregate.causal_provenance_event_identity = event.event_identity;
      resident.carried_matter_units = 0U; resident.carried_energy_units = 0U; resident.vitality_units = 0U;
      resident.maximum_vitality_units = 0U;
      resident.lifecycle = ResidentLifecycleV1::Coarsened;
      break;
    }
    default: return PopulationStatusV1::InvalidTransition;
    }
    resident.lifecycle_proper_time = event.proper_time;
  }
  seal_population_state(candidate);
  status = validate_population_state(candidate);
  if (status != PopulationStatusV1::Ready) return status;
  PopulationEventReceiptV1 candidate_receipt{};
  candidate_receipt.canonical_size = static_cast<std::uint32_t>(sizeof(candidate_receipt));
  candidate_receipt.population_identity = state.population_identity;
  candidate_receipt.event_identity = event.event_identity;
  candidate_receipt.event_sequence = event.event_sequence;
  candidate_receipt.prior_state_digest = state.canonical_digest;
  candidate_receipt.resulting_state_digest = candidate.canonical_digest;
  candidate_receipt.retained_bytes = static_cast<std::uint32_t>(sizeof(candidate));
  candidate_receipt.candidate_work_units = 1U;
  output = candidate;
  receipt = candidate_receipt;
  return PopulationStatusV1::Ready;
}

} // namespace latticewake::actors::population
