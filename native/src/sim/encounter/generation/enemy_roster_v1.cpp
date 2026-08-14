#include "sim/encounter/generation/enemy_roster_v1.hpp"

#include <cstring>

namespace latticewake::sim::encounter::generation {
namespace {

using actors::embodiment::EmbodimentAdmissionReceiptV1;
using actors::embodiment::EmbodimentManifestV1;
using actors::embodiment::EmbodimentStatus;

constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;
constexpr std::uint16_t kNearCloneMinimumDomains = 3U;
constexpr std::uint16_t kEliteChampionMinimumDomains = 4U;
constexpr std::uint16_t kEliteChampionMinimumGameplayDomains = 2U;

void mix_byte(std::uint64_t &hash, const std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T> void mix_integral(std::uint64_t &hash, const T value) noexcept {
  static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0; index < sizeof(normalized); ++index)
    mix_byte(hash, static_cast<std::uint8_t>(normalized >> (index * 8U)));
}

template <typename T, std::size_t N>
void mix_array(std::uint64_t &hash, const std::array<T, N> &values) noexcept {
  for (const auto value : values) mix_integral(hash, value);
}

template <std::size_t N>
bool is_zero(const std::array<std::uint8_t, N> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}

template <std::size_t N>
bool is_zero(const std::array<std::uint64_t, N> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}

bool valid_tier(const EnemyTierV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(EnemyTierV1::MultiBodyBoss);
}
bool valid_doctrine(const EnemyDoctrineV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(EnemyDoctrineV1::ObjectivePressure);
}
bool valid_team_role(const EnemyTeamRoleV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(EnemyTeamRoleV1::Specialist);
}
bool valid_sensory_profile(const SensoryProfileV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(SensoryProfileV1::FieldResonance);
}
bool valid_counter(const PlayerCounterClassV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(PlayerCounterClassV1::FieldStabilization);
}
bool valid_field_interaction(const FieldInteractionV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(FieldInteractionV1::Resonant);
}
bool valid_dimensional_strategy(const DimensionalStrategyV1 value) noexcept {
  return static_cast<unsigned>(value) <= static_cast<unsigned>(DimensionalStrategyV1::CrossStratumPressure);
}

bool valid_receipts(const EnemyRosterLawReceiptsV1 &receipts) noexcept {
  if (receipts.law_generation_head == 0U || receipts.habitat_receipt_id == 0U ||
      receipts.faction_receipt_id == 0U || receipts.objective_receipt_id == 0U ||
      receipts.doctrine_receipt_id == 0U || receipts.dimensional_receipt_id == 0U)
    return false;
  return is_zero(receipts.reserved);
}

bool is_elite_or_champion(const EnemyTierV1 tier) noexcept {
  return tier == EnemyTierV1::Elite || tier == EnemyTierV1::EnemyChampion;
}

std::uint64_t digest_entry(const EnemyRosterEntryV1 &entry) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix_integral(hash, entry.stable_enemy_identity);
  // The two embodiment records are independently sealed by their contract;
  // their canonical bytes have no padding-dependent semantic role here.
  mix_integral(hash, entry.embodiment.canonical_digest);
  mix_integral(hash, entry.embodiment_admission.manifest_digest);
  mix_integral(hash, entry.embodiment_admission.stable_identity);
  mix_integral(hash, entry.embodiment_admission.law_generation_head);
  mix_integral(hash, entry.embodiment_admission.habitat_receipt_id);
  mix_integral(hash, entry.embodiment_admission.mechanical_domain_count);
  mix_integral(hash, entry.tier); mix_integral(hash, entry.doctrine);
  mix_integral(hash, entry.team_role); mix_integral(hash, entry.sensory_profile);
  mix_integral(hash, entry.primary_counter); mix_integral(hash, entry.secondary_counter);
  mix_integral(hash, entry.field_interaction); mix_integral(hash, entry.dimensional_strategy);
  mix_integral(hash, entry.squad_index); mix_integral(hash, entry.has_multi_body_graph);
  mix_array(hash, entry.reserved0);
  mix_integral(hash, entry.multi_body_graph.canonical_digest);
  mix_array(hash, entry.reserved1);
  return hash;
}

std::uint64_t digest_roster(const EnemyRosterV1 &roster) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix_integral(hash, roster.contract_version); mix_integral(hash, sizeof(roster));
  mix_integral(hash, roster.roster_identity); mix_integral(hash, roster.explicit_seed);
  mix_integral(hash, roster.receipts.law_generation_head);
  mix_integral(hash, roster.receipts.habitat_receipt_id);
  mix_integral(hash, roster.receipts.faction_receipt_id);
  mix_integral(hash, roster.receipts.objective_receipt_id);
  mix_integral(hash, roster.receipts.doctrine_receipt_id);
  mix_integral(hash, roster.receipts.dimensional_receipt_id);
  mix_array(hash, roster.receipts.reserved);
  mix_integral(hash, roster.entry_count);
  mix_integral(hash, roster.mechanical_signature_count);
  mix_integral(hash, roster.doctrine_role_count);
  mix_integral(hash, roster.sensory_profile_count);
  mix_integral(hash, roster.counter_class_count);
  mix_array(hash, roster.reserved0);
  for (const auto &entry : roster.entries) mix_integral(hash, digest_entry(entry));
  mix_array(hash, roster.reserved1);
  return hash;
}

EnemyRosterStatusV1 validate_admission(const EnemyRosterEntryV1 &entry) noexcept {
  const auto embodiment_status = actors::embodiment::validate_embodiment(entry.embodiment);
  if (embodiment_status != EmbodimentStatus::Ready) return EnemyRosterStatusV1::InvalidEmbodiment;
  EmbodimentAdmissionReceiptV1 expected{};
  if (actors::embodiment::admit_embodiment(entry.embodiment, expected) != EmbodimentStatus::Ready)
    return EnemyRosterStatusV1::InvalidAdmission;
  if (std::memcmp(&expected, &entry.embodiment_admission, sizeof(expected)) != 0)
    return EnemyRosterStatusV1::InvalidAdmission;
  return EnemyRosterStatusV1::Ready;
}

EnemyRosterStatusV1 validate_entry(const EnemyRosterEntryV1 &entry,
                                   const EnemyRosterLawReceiptsV1 &receipts,
                                   const std::uint64_t roster_identity) noexcept {
  if (entry.stable_enemy_identity == 0U || entry.stable_enemy_identity != entry.embodiment.stable_identity)
    return EnemyRosterStatusV1::InvalidIdentity;
  if (!valid_tier(entry.tier) || !valid_doctrine(entry.doctrine) || !valid_team_role(entry.team_role) ||
      !valid_sensory_profile(entry.sensory_profile) || !valid_counter(entry.primary_counter) ||
      !valid_counter(entry.secondary_counter) || !valid_field_interaction(entry.field_interaction) ||
      !valid_dimensional_strategy(entry.dimensional_strategy)) return EnemyRosterStatusV1::InvalidEnum;
  if (entry.primary_counter == entry.secondary_counter || entry.squad_index >= kMaximumCoordinatedSquads ||
      entry.has_multi_body_graph > 1U || !is_zero(entry.reserved0) || !is_zero(entry.reserved1))
    return EnemyRosterStatusV1::InvalidCount;
  const auto admission_status = validate_admission(entry);
  if (admission_status != EnemyRosterStatusV1::Ready) return admission_status;
  if (entry.embodiment.receipts.law_generation_head != receipts.law_generation_head ||
      entry.embodiment.receipts.habitat_receipt_id != receipts.habitat_receipt_id ||
      entry.embodiment.faction_receipt_id != receipts.faction_receipt_id)
    return EnemyRosterStatusV1::InvalidReceipt;
  if (entry.tier == EnemyTierV1::MultiBodyBoss) {
    if (entry.has_multi_body_graph == 0U || entry.multi_body_graph.encounter_identity != roster_identity ||
        actors::embodiment::validate_multi_body_boss(entry.multi_body_graph) != EmbodimentStatus::Ready)
      return EnemyRosterStatusV1::InvalidBossGraph;
  } else if (entry.has_multi_body_graph != 0U) {
    return EnemyRosterStatusV1::InvalidBossGraph;
  }
  return EnemyRosterStatusV1::Ready;
}

std::uint16_t differing_domains(const EnemyRosterEntryV1 &left,
                                const EnemyRosterEntryV1 &right,
                                std::uint16_t &gameplay_domains) noexcept {
  std::uint16_t count = 0U;
  gameplay_domains = 0U;
  const auto &a = left.embodiment;
  const auto &b = right.embodiment;
  if (a.superfamily != b.superfamily || a.segment_count != b.segment_count ||
      a.joint_or_interface_count != b.joint_or_interface_count) ++count;
  if (a.support_medium != b.support_medium || a.respiration != b.respiration ||
      a.hydration_required != b.hydration_required || a.thermal_regulation != b.thermal_regulation ||
      a.metabolism_or_power != b.metabolism_or_power) ++count;
  if (a.locomotion_count != b.locomotion_count || a.locomotion != b.locomotion) ++count;
  if (a.sense_count != b.sense_count || a.senses != b.senses || a.observation_limit != b.observation_limit) ++count;
  if (left.sensory_profile != right.sensory_profile) ++count;
  if (a.equipment_interface_count != b.equipment_interface_count ||
      a.equipment_interfaces != b.equipment_interfaces || a.manipulation_capability != b.manipulation_capability ||
      a.damage_repair_capability != b.damage_repair_capability) ++count;
  if (left.doctrine != right.doctrine) { ++count; ++gameplay_domains; }
  if (left.team_role != right.team_role) { ++count; ++gameplay_domains; }
  if (left.field_interaction != right.field_interaction) { ++count; ++gameplay_domains; }
  if (left.dimensional_strategy != right.dimensional_strategy) { ++count; ++gameplay_domains; }
  if (left.primary_counter != right.primary_counter || left.secondary_counter != right.secondary_counter) {
    ++count;
    ++gameplay_domains;
  }
  return count;
}

bool has_new_counter(const EnemyRosterEntryV1 &left,
                     const EnemyRosterEntryV1 &right) noexcept {
  return left.primary_counter != right.primary_counter && left.primary_counter != right.secondary_counter &&
      right.primary_counter != left.secondary_counter;
}

EnemyRosterStatusV1 validate_pair(const EnemyRosterEntryV1 &left,
                                  const EnemyRosterEntryV1 &right) noexcept {
  if (left.stable_enemy_identity == right.stable_enemy_identity) return EnemyRosterStatusV1::DuplicateEntry;
  std::uint16_t gameplay_domains = 0U;
  const auto domains = differing_domains(left, right, gameplay_domains);
  if (domains == 0U) return EnemyRosterStatusV1::DuplicateEntry;
  if (domains < kNearCloneMinimumDomains) return EnemyRosterStatusV1::NearCloneRejected;
  if (is_elite_or_champion(left.tier) && is_elite_or_champion(right.tier) &&
      (domains < kEliteChampionMinimumDomains || gameplay_domains < kEliteChampionMinimumGameplayDomains ||
       !has_new_counter(left, right))) return EnemyRosterStatusV1::InsufficientEliteChampionDiversity;
  return EnemyRosterStatusV1::Ready;
}

bool same_mechanical_signature(const EnemyRosterEntryV1 &left,
                               const EnemyRosterEntryV1 &right) noexcept {
  const auto &a = left.embodiment;
  const auto &b = right.embodiment;
  return a.superfamily == b.superfamily && a.support_medium == b.support_medium &&
      a.respiration == b.respiration && a.segment_count == b.segment_count &&
      a.joint_or_interface_count == b.joint_or_interface_count &&
      a.locomotion_count == b.locomotion_count && a.locomotion == b.locomotion &&
      a.sense_count == b.sense_count && a.senses == b.senses &&
      a.equipment_interface_count == b.equipment_interface_count &&
      a.equipment_interfaces == b.equipment_interfaces &&
      a.hydration_required == b.hydration_required && a.thermal_regulation == b.thermal_regulation &&
      a.metabolism_or_power == b.metabolism_or_power &&
      a.manipulation_capability == b.manipulation_capability &&
      a.damage_repair_capability == b.damage_repair_capability &&
      a.observation_limit == b.observation_limit && left.field_interaction == right.field_interaction &&
      left.dimensional_strategy == right.dimensional_strategy;
}

void count_categories(const EnemyRosterV1 &roster, std::uint8_t &mechanical,
                      std::uint8_t &doctrine_role, std::uint8_t &sensory,
                      std::uint8_t &counter) noexcept {
  mechanical = 0U; doctrine_role = 0U; sensory = 0U; counter = 0U;
  std::array<std::uint16_t, kMaximumRosterEntries> doctrine_roles{};
  std::array<std::uint8_t, kMaximumRosterEntries> sensory_profiles{};
  std::array<std::uint8_t, kMaximumRosterEntries> counters{};
  for (std::size_t index = 0; index < roster.entry_count; ++index) {
    const auto &entry = roster.entries[index];
    bool seen = false;
    for (std::size_t prior = 0; prior < index; ++prior)
      if (same_mechanical_signature(roster.entries[prior], entry)) seen = true;
    if (!seen) ++mechanical;
    const auto role = static_cast<std::uint16_t>((static_cast<std::uint16_t>(entry.doctrine) << 8U) |
                                                  static_cast<std::uint16_t>(entry.team_role));
    seen = false;
    for (std::size_t prior = 0; prior < index; ++prior) if (doctrine_roles[prior] == role) seen = true;
    doctrine_roles[index] = role;
    if (!seen) ++doctrine_role;
    const auto sense = static_cast<std::uint8_t>(entry.sensory_profile);
    seen = false;
    for (std::size_t prior = 0; prior < index; ++prior) if (sensory_profiles[prior] == sense) seen = true;
    sensory_profiles[index] = sense;
    if (!seen) ++sensory;
    const auto primary = static_cast<std::uint8_t>(entry.primary_counter);
    seen = false;
    for (std::size_t prior = 0; prior < index; ++prior) if (counters[prior] == primary) seen = true;
    counters[index] = primary;
    if (!seen) ++counter;
  }
}

EnemyRosterStatusV1 validate_core(const EnemyRosterV1 &roster,
                                  const bool require_digest) noexcept {
  if (roster.contract_version != kEnemyRosterContractVersion) return EnemyRosterStatusV1::InvalidVersion;
  if (roster.canonical_size != sizeof(roster) ||
      (require_digest && roster.canonical_digest != digest_roster(roster))) return EnemyRosterStatusV1::NonCanonicalDigest;
  if (roster.roster_identity == 0U || roster.explicit_seed == 0U) return EnemyRosterStatusV1::InvalidIdentity;
  if (!valid_receipts(roster.receipts)) return EnemyRosterStatusV1::InvalidReceipt;
  if (roster.entry_count == 0U || roster.entry_count > kMaximumRosterEntries || !is_zero(roster.reserved0) ||
      !is_zero(roster.reserved1)) return EnemyRosterStatusV1::InvalidCount;
  for (std::size_t index = 0; index < roster.entry_count; ++index) {
    const auto status = validate_entry(roster.entries[index], roster.receipts, roster.roster_identity);
    if (status != EnemyRosterStatusV1::Ready) return status;
    for (std::size_t prior = 0; prior < index; ++prior) {
      const auto pair_status = validate_pair(roster.entries[index], roster.entries[prior]);
      if (pair_status != EnemyRosterStatusV1::Ready) return pair_status;
    }
  }
  std::uint8_t mechanical = 0U; std::uint8_t doctrine_role = 0U;
  std::uint8_t sensory = 0U; std::uint8_t counter = 0U;
  count_categories(roster, mechanical, doctrine_role, sensory, counter);
  if (roster.mechanical_signature_count != mechanical || roster.doctrine_role_count != doctrine_role ||
      roster.sensory_profile_count != sensory || roster.counter_class_count != counter)
    return EnemyRosterStatusV1::NonCanonicalDigest;
  if (roster.entry_count >= 4U && (mechanical < 3U || doctrine_role < 3U || sensory < 2U || counter < 3U))
    return EnemyRosterStatusV1::InsufficientRosterDiversity;
  for (std::size_t index = roster.entry_count; index < kMaximumRosterEntries; ++index)
    if (digest_entry(roster.entries[index]) != digest_entry(EnemyRosterEntryV1{}))
      return EnemyRosterStatusV1::InvalidCount;
  return EnemyRosterStatusV1::Ready;
}

} // namespace

void seal_enemy_roster(EnemyRosterV1 &roster) noexcept {
  roster.contract_version = kEnemyRosterContractVersion;
  roster.canonical_size = static_cast<std::uint32_t>(sizeof(roster));
  std::uint8_t mechanical = 0U; std::uint8_t doctrine_role = 0U;
  std::uint8_t sensory = 0U; std::uint8_t counter = 0U;
  if (roster.entry_count <= kMaximumRosterEntries)
    count_categories(roster, mechanical, doctrine_role, sensory, counter);
  roster.mechanical_signature_count = mechanical;
  roster.doctrine_role_count = doctrine_role;
  roster.sensory_profile_count = sensory;
  roster.counter_class_count = counter;
  roster.canonical_digest = digest_roster(roster);
}

EnemyRosterStatusV1 validate_enemy_roster(const EnemyRosterV1 &roster) noexcept {
  return validate_core(roster, true);
}

EnemyRosterStatusV1 generate_enemy_roster(const EnemyRosterRequestV1 &request,
                                           EnemyRosterGenerationResultV1 &output) noexcept {
  if (request.cancellation_requested > 1U) return EnemyRosterStatusV1::InvalidCancellation;
  if (request.cancellation_requested != 0U) return EnemyRosterStatusV1::Cancelled;
  if (request.roster_identity == 0U || request.explicit_seed == 0U) return EnemyRosterStatusV1::InvalidIdentity;
  if (!valid_receipts(request.receipts)) return EnemyRosterStatusV1::InvalidReceipt;
  if (request.entry_count == 0U || request.entry_count > kMaximumRosterEntries || !is_zero(request.reserved0) ||
      !is_zero(request.reserved1)) return EnemyRosterStatusV1::InvalidCount;
  EnemyRosterV1 candidate{};
  candidate.roster_identity = request.roster_identity;
  candidate.explicit_seed = request.explicit_seed;
  candidate.receipts = request.receipts;
  candidate.entry_count = request.entry_count;
  for (std::size_t index = 0; index < request.entry_count; ++index)
    candidate.entries[index] = request.entries[index];
  seal_enemy_roster(candidate);
  const auto status = validate_enemy_roster(candidate);
  if (status != EnemyRosterStatusV1::Ready) return status;
  EnemyRosterAdmissionReceiptV1 admission{};
  admission.canonical_size = static_cast<std::uint32_t>(sizeof(admission));
  admission.roster_digest = candidate.canonical_digest;
  admission.roster_identity = candidate.roster_identity;
  admission.law_generation_head = candidate.receipts.law_generation_head;
  admission.retained_bytes = static_cast<std::uint16_t>(sizeof(candidate));
  admission.candidate_work_units = static_cast<std::uint32_t>(candidate.entry_count) * 16U;
  admission.entry_count = candidate.entry_count;
  for (std::size_t index = 0; index < candidate.entry_count; ++index)
    if (candidate.entries[index].tier == EnemyTierV1::MultiBodyBoss) ++admission.boss_count;
  EnemyRosterGenerationResultV1 candidate_output{};
  candidate_output.roster = candidate;
  candidate_output.admission = admission;
  output = candidate_output;
  return EnemyRosterStatusV1::Ready;
}

EnemyRosterStatusV1 admit_enemy_roster_boss_action(const EnemyRosterV1 &roster,
                                                    const std::uint8_t entry_index,
                                                    const std::uint8_t component_index,
                                                    const std::uint16_t action_mask) noexcept {
  const auto status = validate_enemy_roster(roster);
  if (status != EnemyRosterStatusV1::Ready) return status;
  if (entry_index >= roster.entry_count || roster.entries[entry_index].tier != EnemyTierV1::MultiBodyBoss ||
      roster.entries[entry_index].has_multi_body_graph == 0U) return EnemyRosterStatusV1::InvalidBossAction;
  if (actors::embodiment::admit_boss_component_action(roster.entries[entry_index].multi_body_graph,
                                                       component_index, action_mask) != EmbodimentStatus::Ready)
    return EnemyRosterStatusV1::InvalidBossAction;
  return EnemyRosterStatusV1::Ready;
}

} // namespace latticewake::sim::encounter::generation
