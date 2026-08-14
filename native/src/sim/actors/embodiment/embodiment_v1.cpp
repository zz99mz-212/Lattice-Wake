#include "sim/actors/embodiment/embodiment_v1.hpp"

#include <limits>

namespace latticewake::sim::actors::embodiment {
namespace {

constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;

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

bool is_zero(const std::array<std::uint8_t, 5> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}
bool is_zero(const std::array<std::uint8_t, 2> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}
bool is_zero(const std::array<std::uint64_t, 4> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}
bool is_zero(const std::array<std::uint8_t, 6> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}
bool is_zero(const std::array<std::uint64_t, 2> &values) noexcept {
  for (const auto value : values) if (value != 0U) return false;
  return true;
}

bool valid_superfamily(const MorphologySuperfamilyV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(MorphologySuperfamilyV1::FieldFluidHybrid);
}
bool valid_medium(const SupportMediumV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(SupportMediumV1::FieldLattice);
}
bool valid_respiration(const RespirationModeV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(RespirationModeV1::FieldSustained);
}
bool valid_origin(const OriginGrammarV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(OriginGrammarV1::FieldCondensation);
}
bool valid_locomotion(const LocomotionModeV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(LocomotionModeV1::PhaseCompatibleTransit);
}
bool valid_link_kind(const BossLinkKindV1 value) noexcept {
  return static_cast<unsigned>(value) <=
      static_cast<unsigned>(BossLinkKindV1::Coherence);
}

bool has_locomotion(const EmbodimentManifestV1 &manifest,
                    const LocomotionModeV1 sought) noexcept {
  for (std::size_t index = 0; index < manifest.locomotion_count; ++index)
    if (manifest.locomotion[index] == sought) return true;
  return false;
}

std::uint64_t digest_embodiment(const EmbodimentManifestV1 &m) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix_integral(hash, m.contract_version); mix_integral(hash, sizeof(m));
  mix_integral(hash, m.stable_identity); mix_integral(hash, m.generation_seed);
  mix_integral(hash, m.receipts.law_generation_head);
  mix_integral(hash, m.receipts.habitat_receipt_id);
  mix_integral(hash, m.receipts.material_receipt_id);
  mix_integral(hash, m.receipts.climate_receipt_id);
  mix_integral(hash, m.superfamily); mix_integral(hash, m.support_medium);
  mix_integral(hash, m.respiration); mix_integral(hash, m.origin);
  mix_integral(hash, m.segment_count); mix_integral(hash, m.joint_or_interface_count);
  mix_integral(hash, m.sense_count); mix_integral(hash, m.equipment_interface_count);
  mix_integral(hash, m.locomotion_count); mix_integral(hash, m.hydration_required);
  mix_integral(hash, m.thermal_regulation); mix_integral(hash, m.metabolism_or_power);
  mix_integral(hash, m.manipulation_capability); mix_integral(hash, m.damage_repair_capability);
  mix_integral(hash, m.observation_limit); mix_array(hash, m.reserved0);
  mix_integral(hash, m.culture_receipt_id); mix_integral(hash, m.faction_receipt_id);
  mix_integral(hash, m.role_receipt_id); mix_integral(hash, m.ethical_disposition_receipt_id);
  mix_integral(hash, m.dimensional_access.supported_axis_mask);
  mix_integral(hash, m.dimensional_access.stable_plane_mask);
  mix_integral(hash, m.dimensional_access.hidden_axis_sense_mask);
  mix_integral(hash, m.dimensional_access.transit_posture_id);
  mix_integral(hash, m.dimensional_access.equipment_retention);
  mix_array(hash, m.dimensional_access.reserved);
  for (const auto &segment : m.segments) {
    mix_integral(hash, segment.stable_segment_id); mix_integral(hash, segment.parent_segment_id);
    mix_integral(hash, segment.attachment_load_units); mix_integral(hash, segment.reachable_manipulation_units);
  }
  for (const auto value : m.locomotion) mix_integral(hash, value);
  mix_array(hash, m.senses); mix_array(hash, m.equipment_interfaces); mix_array(hash, m.reserved1);
  return hash;
}

std::uint64_t digest_boss(const MultiBodyBossGraphV1 &graph) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix_integral(hash, graph.contract_version); mix_integral(hash, sizeof(graph));
  mix_integral(hash, graph.encounter_identity); mix_integral(hash, graph.component_count);
  mix_integral(hash, graph.link_count); mix_array(hash, graph.reserved0);
  for (const auto &component : graph.components) {
    mix_integral(hash, component.stable_component_identity);
    mix_integral(hash, component.parent_encounter_identity);
    mix_integral(hash, component.topology_location);
    mix_integral(hash, component.legal_action_mask); mix_integral(hash, component.retired);
    mix_array(hash, component.reserved);
  }
  for (const auto &link : graph.links) {
    mix_integral(hash, link.from_component_index); mix_integral(hash, link.to_component_index);
    mix_integral(hash, link.kind); mix_integral(hash, link.reserved0);
    mix_integral(hash, link.transfer_cap_units); mix_integral(hash, link.reserved1);
  }
  mix_array(hash, graph.reserved1); return hash;
}

bool nonzero_identity(const LawHabitatReceiptV1 &r) noexcept {
  return r.law_generation_head != 0U && r.habitat_receipt_id != 0U &&
      r.material_receipt_id != 0U && r.climate_receipt_id != 0U;
}

} // namespace

void seal_embodiment(EmbodimentManifestV1 &manifest) noexcept {
  manifest.contract_version = kEmbodimentContractVersion;
  manifest.canonical_size = static_cast<std::uint32_t>(sizeof(manifest));
  manifest.canonical_digest = digest_embodiment(manifest);
}

EmbodimentStatus validate_embodiment(const EmbodimentManifestV1 &m) noexcept {
  if (m.contract_version != kEmbodimentContractVersion) return EmbodimentStatus::InvalidVersion;
  if (m.canonical_size != sizeof(m) || m.canonical_digest != digest_embodiment(m))
    return EmbodimentStatus::NonCanonicalDigest;
  if (m.stable_identity == 0U || m.generation_seed == 0U || !nonzero_identity(m.receipts))
    return EmbodimentStatus::InvalidIdentity;
  if (!valid_superfamily(m.superfamily) || !valid_medium(m.support_medium) ||
      !valid_respiration(m.respiration) || !valid_origin(m.origin)) return EmbodimentStatus::InvalidEnum;
  if (m.segment_count == 0U || m.segment_count > kMaximumSegments ||
      m.joint_or_interface_count > kMaximumJointsOrInterfaces || m.sense_count == 0U ||
      m.sense_count > kMaximumSenses || m.equipment_interface_count > kMaximumEquipmentInterfaces ||
      m.locomotion_count == 0U || m.locomotion_count > kMaximumLocomotionModes)
    return EmbodimentStatus::InvalidCount;
  if (m.hydration_required > 1U || m.thermal_regulation > 1U ||
      m.metabolism_or_power == 0U || m.manipulation_capability > 1U ||
      m.damage_repair_capability > 1U || m.observation_limit == 0U || !is_zero(m.reserved0) ||
      !is_zero(m.reserved1) || !is_zero(m.dimensional_access.reserved))
    return EmbodimentStatus::ReservedNonZero;
  if (m.dimensional_access.supported_axis_mask == 0U ||
      (m.dimensional_access.stable_plane_mask & ~m.dimensional_access.supported_axis_mask) != 0U ||
      (m.dimensional_access.hidden_axis_sense_mask & ~m.dimensional_access.supported_axis_mask) != 0U ||
      m.dimensional_access.transit_posture_id == 0U)
    return EmbodimentStatus::InvalidDimensionalAccess;
  for (std::size_t i = 0; i < m.segment_count; ++i) {
    const auto &segment = m.segments[i];
    if (segment.stable_segment_id == 0U || segment.attachment_load_units == 0U)
      return EmbodimentStatus::InvalidAttachment;
    for (std::size_t j = 0; j < i; ++j)
      if (m.segments[j].stable_segment_id == segment.stable_segment_id)
        return EmbodimentStatus::InvalidAttachment;
    if (i == 0U) {
      if (segment.parent_segment_id != segment.stable_segment_id)
        return EmbodimentStatus::DisconnectedTopology;
    } else {
      bool parent_found = false;
      for (std::size_t parent = 0; parent < i; ++parent)
        if (m.segments[parent].stable_segment_id == segment.parent_segment_id) parent_found = true;
      if (!parent_found) return EmbodimentStatus::DisconnectedTopology;
    }
  }
  for (std::size_t i = m.segment_count; i < kMaximumSegments; ++i)
    if (m.segments[i].stable_segment_id != 0U || m.segments[i].parent_segment_id != 0U ||
        m.segments[i].attachment_load_units != 0U || m.segments[i].reachable_manipulation_units != 0U)
      return EmbodimentStatus::InvalidCount;
  for (std::size_t i = 0; i < m.locomotion_count; ++i) {
    if (!valid_locomotion(m.locomotion[i])) return EmbodimentStatus::InvalidLocomotion;
    for (std::size_t j = 0; j < i; ++j)
      if (m.locomotion[j] == m.locomotion[i]) return EmbodimentStatus::InvalidLocomotion;
  }
  for (std::size_t i = m.locomotion_count; i < kMaximumLocomotionModes; ++i)
    if (static_cast<unsigned>(m.locomotion[i]) != 0U) return EmbodimentStatus::InvalidCount;
  for (std::size_t i = 0; i < m.sense_count; ++i) {
    if (m.senses[i] == 0U) return EmbodimentStatus::InvalidSense;
    for (std::size_t j = 0; j < i; ++j) if (m.senses[i] == m.senses[j]) return EmbodimentStatus::InvalidSense;
  }
  for (std::size_t i = m.sense_count; i < kMaximumSenses; ++i)
    if (m.senses[i] != 0U) return EmbodimentStatus::InvalidCount;
  for (std::size_t i = 0; i < m.equipment_interface_count; ++i) {
    if (m.equipment_interfaces[i] == 0U) return EmbodimentStatus::InvalidEquipment;
    for (std::size_t j = 0; j < i; ++j)
      if (m.equipment_interfaces[i] == m.equipment_interfaces[j]) return EmbodimentStatus::InvalidEquipment;
  }
  for (std::size_t i = m.equipment_interface_count; i < kMaximumEquipmentInterfaces; ++i)
    if (m.equipment_interfaces[i] != 0U) return EmbodimentStatus::InvalidCount;
  if (m.support_medium == SupportMediumV1::Atmosphere &&
      !(has_locomotion(m, LocomotionModeV1::Fly) || has_locomotion(m, LocomotionModeV1::Glide) ||
        has_locomotion(m, LocomotionModeV1::Jet))) return EmbodimentStatus::UnsupportedMedium;
  if ((m.support_medium == SupportMediumV1::FreshWater || m.support_medium == SupportMediumV1::SaltWater) &&
      !(has_locomotion(m, LocomotionModeV1::Swim) || has_locomotion(m, LocomotionModeV1::Dive) ||
        has_locomotion(m, LocomotionModeV1::Jet))) return EmbodimentStatus::UnsupportedMedium;
  if (m.support_medium == SupportMediumV1::FieldLattice &&
      !has_locomotion(m, LocomotionModeV1::PhaseCompatibleTransit)) return EmbodimentStatus::UnsupportedMedium;
  if (m.support_medium == SupportMediumV1::Vacuum &&
      !(m.respiration == RespirationModeV1::ClosedCycle ||
        m.respiration == RespirationModeV1::ElectricalStorage ||
        m.respiration == RespirationModeV1::FieldSustained)) return EmbodimentStatus::InvalidSurvival;
  return EmbodimentStatus::Ready;
}

EmbodimentStatus admit_embodiment(const EmbodimentManifestV1 &manifest,
                                  EmbodimentAdmissionReceiptV1 &output) noexcept {
  const auto status = validate_embodiment(manifest);
  if (status != EmbodimentStatus::Ready) return status;
  EmbodimentAdmissionReceiptV1 candidate{};
  candidate.canonical_size = static_cast<std::uint32_t>(sizeof(candidate));
  candidate.manifest_digest = manifest.canonical_digest;
  candidate.stable_identity = manifest.stable_identity;
  candidate.law_generation_head = manifest.receipts.law_generation_head;
  candidate.habitat_receipt_id = manifest.receipts.habitat_receipt_id;
  candidate.mechanical_domain_count = 10U;
  candidate.retained_bytes = static_cast<std::uint16_t>(sizeof(manifest));
  candidate.scratch_bytes = 0U;
  candidate.candidate_work_units = static_cast<std::uint64_t>(manifest.segment_count) +
      manifest.locomotion_count + manifest.sense_count + manifest.equipment_interface_count;
  output = candidate; return EmbodimentStatus::Ready;
}

std::uint16_t mechanical_distance(const EmbodimentManifestV1 &a,
                                  const EmbodimentManifestV1 &b) noexcept {
  std::uint16_t distance = 0U;
  if (a.superfamily != b.superfamily) ++distance;
  if (a.support_medium != b.support_medium) ++distance;
  if (a.respiration != b.respiration || a.hydration_required != b.hydration_required ||
      a.thermal_regulation != b.thermal_regulation || a.metabolism_or_power != b.metabolism_or_power) ++distance;
  if (a.segment_count != b.segment_count || a.joint_or_interface_count != b.joint_or_interface_count) ++distance;
  if (a.locomotion_count != b.locomotion_count || a.locomotion != b.locomotion) ++distance;
  if (a.sense_count != b.sense_count || a.senses != b.senses || a.observation_limit != b.observation_limit) ++distance;
  if (a.equipment_interface_count != b.equipment_interface_count ||
      a.equipment_interfaces != b.equipment_interfaces || a.manipulation_capability != b.manipulation_capability) ++distance;
  if (a.damage_repair_capability != b.damage_repair_capability) ++distance;
  if (a.dimensional_access.supported_axis_mask != b.dimensional_access.supported_axis_mask ||
      a.dimensional_access.stable_plane_mask != b.dimensional_access.stable_plane_mask ||
      a.dimensional_access.hidden_axis_sense_mask != b.dimensional_access.hidden_axis_sense_mask ||
      a.dimensional_access.transit_posture_id != b.dimensional_access.transit_posture_id) ++distance;
  if (a.origin != b.origin) ++distance;
  return distance;
}

EmbodimentStatus reject_near_clone(const EmbodimentManifestV1 &candidate,
                                   const EmbodimentManifestV1 *admitted,
                                   const std::size_t admitted_count,
                                   const std::uint16_t minimum_distance) noexcept {
  if ((admitted == nullptr && admitted_count != 0U) || admitted_count > kMaximumResidentEmbodiments ||
      minimum_distance == 0U) return EmbodimentStatus::InvalidCount;
  const auto status = validate_embodiment(candidate);
  if (status != EmbodimentStatus::Ready) return status;
  for (std::size_t index = 0; index < admitted_count; ++index) {
    if (validate_embodiment(admitted[index]) != EmbodimentStatus::Ready) return EmbodimentStatus::InvalidIdentity;
    if (candidate.stable_identity == admitted[index].stable_identity ||
        mechanical_distance(candidate, admitted[index]) < minimum_distance)
      return EmbodimentStatus::NearCloneRejected;
  }
  return EmbodimentStatus::Ready;
}

void seal_multi_body_boss(MultiBodyBossGraphV1 &graph) noexcept {
  graph.contract_version = kEmbodimentContractVersion;
  graph.canonical_size = static_cast<std::uint32_t>(sizeof(graph));
  graph.canonical_digest = digest_boss(graph);
}

EmbodimentStatus validate_multi_body_boss(const MultiBodyBossGraphV1 &graph) noexcept {
  if (graph.contract_version != kEmbodimentContractVersion) return EmbodimentStatus::InvalidVersion;
  if (graph.canonical_size != sizeof(graph) || graph.canonical_digest != digest_boss(graph))
    return EmbodimentStatus::NonCanonicalDigest;
  if (graph.encounter_identity == 0U) return EmbodimentStatus::InvalidIdentity;
  if (graph.component_count < 2U || graph.component_count > kMaximumBossComponents ||
      graph.link_count == 0U || graph.link_count > kMaximumBossLinks || !is_zero(graph.reserved0) ||
      !is_zero(graph.reserved1)) return EmbodimentStatus::InvalidBossGraph;
  std::array<bool, kMaximumBossComponents> connected{};
  bool has_energy = false; bool has_command = false;
  for (std::size_t i = 0; i < graph.component_count; ++i) {
    const auto &component = graph.components[i];
    if (component.stable_component_identity == 0U || component.parent_encounter_identity != graph.encounter_identity ||
        component.topology_location == 0U || component.retired > 1U || !is_zero(component.reserved))
      return EmbodimentStatus::InvalidBossGraph;
    if (component.retired == 0U && component.legal_action_mask == 0U) return EmbodimentStatus::InvalidBossGraph;
    for (std::size_t j = 0; j < i; ++j)
      if (graph.components[j].stable_component_identity == component.stable_component_identity ||
          graph.components[j].topology_location == component.topology_location) return EmbodimentStatus::InvalidBossGraph;
  }
  for (std::size_t i = graph.component_count; i < kMaximumBossComponents; ++i)
    if (graph.components[i].stable_component_identity != 0U || graph.components[i].parent_encounter_identity != 0U ||
        graph.components[i].topology_location != 0U || graph.components[i].legal_action_mask != 0U ||
        graph.components[i].retired != 0U) return EmbodimentStatus::InvalidBossGraph;
  for (std::size_t i = 0; i < graph.link_count; ++i) {
    const auto &link = graph.links[i];
    if (link.from_component_index >= graph.component_count || link.to_component_index >= graph.component_count ||
        link.from_component_index == link.to_component_index || !valid_link_kind(link.kind) || link.reserved0 != 0U ||
        link.reserved1 != 0U || link.transfer_cap_units == 0U ||
        graph.components[link.from_component_index].retired != 0U ||
        graph.components[link.to_component_index].retired != 0U) return EmbodimentStatus::InvalidBossGraph;
    connected[link.from_component_index] = true; connected[link.to_component_index] = true;
    has_energy = has_energy || link.kind == BossLinkKindV1::Energy;
    has_command = has_command || link.kind == BossLinkKindV1::Command;
    for (std::size_t j = 0; j < i; ++j)
      if (graph.links[j].from_component_index == link.from_component_index &&
          graph.links[j].to_component_index == link.to_component_index && graph.links[j].kind == link.kind)
        return EmbodimentStatus::InvalidBossGraph;
  }
  for (std::size_t i = graph.link_count; i < kMaximumBossLinks; ++i)
    if (graph.links[i].transfer_cap_units != 0U || graph.links[i].from_component_index != 0U ||
        graph.links[i].to_component_index != 0U || static_cast<unsigned>(graph.links[i].kind) != 0U)
      return EmbodimentStatus::InvalidBossGraph;
  if (!has_energy || !has_command) return EmbodimentStatus::InvalidBossGraph;
  for (std::size_t i = 0; i < graph.component_count; ++i)
    if (graph.components[i].retired == 0U && !connected[i]) return EmbodimentStatus::InvalidBossGraph;
  return EmbodimentStatus::Ready;
}

EmbodimentStatus admit_boss_component_action(const MultiBodyBossGraphV1 &graph,
                                              const std::uint8_t component_index,
                                              const std::uint16_t action_mask) noexcept {
  const auto status = validate_multi_body_boss(graph);
  if (status != EmbodimentStatus::Ready) return status;
  if (component_index >= graph.component_count || action_mask == 0U ||
      graph.components[component_index].retired != 0U ||
      (action_mask & ~graph.components[component_index].legal_action_mask) != 0U)
    return EmbodimentStatus::InvalidBossAction;
  return EmbodimentStatus::Ready;
}

} // namespace latticewake::sim::actors::embodiment
