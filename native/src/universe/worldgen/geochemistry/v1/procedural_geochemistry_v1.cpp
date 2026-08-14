#include "universe/worldgen/geochemistry/v1/procedural_geochemistry_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::universe::worldgen::geochemistry::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kCandidateDomain = UINT64_C(0x4743482d43414e31);
constexpr std::uint64_t kSeedDomain = UINT64_C(0x4743482d53454531);
constexpr std::uint32_t kKnownElementFlags =
    ElementResourceBearingV1 | ElementConductiveV1 | ElementCatalyticV1 |
    ElementOpticalV1 | ElementAcousticV1 | ElementRadioactiveV1 |
    ElementVolatileV1 | ElementCorrosiveV1 | ElementToxicV1 |
    ElementSolventAffinityV1;
constexpr std::uint32_t kKnownMaterialFlags =
    MaterialResourceBearingV1 | MaterialConductiveV1 | MaterialCatalyticV1 |
    MaterialOpticalV1 | MaterialAcousticV1 | MaterialRadioactiveV1 |
    MaterialVolatileV1 | MaterialCorrosiveV1 | MaterialToxicV1 |
    MaterialSolventAffinityV1;
constexpr std::uint16_t kKnownResourceMask =
    ResourceRawMatterV1 | ResourceEnergyStorageV1 | ResourceCatalystV1 |
    ResourceStructuralV1 | ResourceSolventV1 | ResourceOpticalV1 |
    ResourceAcousticV1;
constexpr std::uint16_t kKnownHazardMask =
    HazardThermalV1 | HazardPressureV1 | HazardRadiationV1 |
    HazardRedoxV1 | HazardCorrosiveV1 | HazardToxicV1 | HazardVolatileV1 |
    HazardExoticPhaseV1;
constexpr std::uint16_t kKnownIndustryMask =
    IndustryFabricationV1 | IndustryEnergyV1 | IndustryCatalysisV1 |
    IndustryShieldingV1 | IndustryMedicineV1 | IndustrySpectralV1 |
    IndustryAcousticV1;
constexpr std::uint16_t kKnownPhaseMask =
    phase_bit_v1(PhaseV1::Solid) | phase_bit_v1(PhaseV1::Liquid) |
    phase_bit_v1(PhaseV1::Gas) | phase_bit_v1(PhaseV1::Plasma) |
    phase_bit_v1(PhaseV1::Supercritical) | phase_bit_v1(PhaseV1::Exotic);
constexpr std::uint16_t kKnownAccessibilityCues = UINT16_C(0x001f);
constexpr std::uint64_t kMaximumEnvironmentComponent = UINT64_C(4000000000);
constexpr std::int64_t kMaximumHistoryDelta = INT64_C(1000000000);
constexpr std::uint8_t kMinimumDimension = 4U;
constexpr std::uint8_t kMaximumDimension = 12U;

struct Encoder final {
  std::uint64_t digest = kFnvOffset;

  void byte(std::uint8_t value) noexcept {
    digest ^= value;
    digest *= kFnvPrime;
  }
  void u16(std::uint16_t value) noexcept {
    for (unsigned shift = 0; shift < 16U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i16(std::int16_t value) noexcept {
    u16(static_cast<std::uint16_t>(value));
  }
  void i32(std::int32_t value) noexcept {
    u32(static_cast<std::uint32_t>(value));
  }
  void i64(std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
};

void encode_element(Encoder &encoder, const ElementRecordV1 &record) noexcept {
  encoder.u64(record.identity);
  encoder.u64(record.admission_receipt);
  encoder.u16(record.atomic_number);
  encoder.byte(record.admitted);
  encoder.byte(record.oxidation_state_count);
  for (std::size_t index = 0; index < record.oxidation_state_count; ++index)
    encoder.i16(record.oxidation_states_milli_electrons[index]);
  encoder.u64(record.mass_nano_u);
  encoder.u32(record.abundance_permille);
  encoder.u32(record.solidus_temperature_mk);
  encoder.u32(record.liquidus_temperature_mk);
  encoder.u32(record.vaporization_temperature_mk);
  encoder.u32(record.plasma_temperature_mk);
  encoder.u32(record.critical_pressure_milli_atm);
  encoder.u16(record.allowed_phase_mask);
  encoder.u16(record.solvent_affinity_mask);
  encoder.i16(record.preferred_redox_millivolts);
  encoder.u16(record.charge_capacity_milli_electrons);
  encoder.u32(record.flags);
}

void encode_term(Encoder &encoder, const CompositionTermV1 &term) noexcept {
  encoder.u64(term.element_identity);
  encoder.u16(term.atom_count);
  encoder.i16(term.formal_charge_milli_electrons);
}

void encode_material(Encoder &encoder,
                     const MaterialRecordV1 &record) noexcept {
  encoder.u64(record.identity);
  encoder.u64(record.admission_receipt);
  encoder.byte(record.admitted);
  encoder.byte(record.term_count);
  encoder.u16(record.allowed_phase_mask);
  encoder.u16(record.solvent_affinity_mask);
  for (std::size_t index = 0; index < record.term_count; ++index)
    encode_term(encoder, record.terms[index]);
  encoder.u32(record.minimum_temperature_mk);
  encoder.u32(record.maximum_temperature_mk);
  encoder.u32(record.minimum_pressure_milli_atm);
  encoder.u32(record.maximum_pressure_milli_atm);
  encoder.u32(record.flags);
  encoder.u16(record.resource_mask);
  encoder.u16(record.industry_mask);
  encoder.u16(record.hazard_mask);
  encoder.u16(record.minimum_accessibility_permille);
}

void encode_reaction(Encoder &encoder,
                     const ReactionRecordV1 &record) noexcept {
  encoder.u64(record.identity);
  encoder.u64(record.admission_receipt);
  encoder.byte(record.admitted);
  encoder.byte(record.minimum_dimension);
  encoder.u16(record.solvent_mask);
  encoder.u64(record.reactant_material_identity);
  encoder.u64(record.product_material_identity);
  encoder.u64(record.catalyst_element_identity);
  encoder.i32(record.minimum_temperature_mk);
  encoder.i32(record.maximum_temperature_mk);
  encoder.i32(record.minimum_redox_millivolts);
  encoder.i32(record.maximum_redox_millivolts);
  encoder.u32(record.minimum_energy_milli);
  encoder.u32(record.maximum_radiation_milli);
  encoder.u16(record.output_hazard_mask);
  encoder.u16(record.output_industry_mask);
  encoder.u32(record.activation_bias_permille);
}

void encode_history_record(Encoder &encoder,
                           const CelestialHistoryRecordV1 &record) noexcept {
  encoder.u64(record.identity);
  encoder.u64(record.provenance_receipt);
  encoder.u64(record.sequence);
  encoder.u64(record.source_body_identity);
  encoder.byte(static_cast<std::uint8_t>(record.kind));
  encoder.i32(record.temperature_delta_mk);
  encoder.i32(record.pressure_delta_milli_atm);
  encoder.i32(record.redox_delta_millivolts);
  encoder.i32(record.radiation_delta_milli);
  encoder.i32(record.solvent_delta_permille);
  encoder.i32(record.energy_delta_milli);
}

void encode_key(Encoder &encoder, const GenerationKeyV1 &key) noexcept {
  encoder.u32(key.version);
  encoder.u64(key.world_seed);
  encoder.u64(key.domain_key);
  encoder.u64(key.world_identity);
  encoder.u64(key.chunk_identity);
  encoder.byte(key.dimension);
  encoder.u16(key.active_axis_mask);
  encoder.u64(key.registry_digest);
  encoder.u64(key.history_digest);
  encoder.u64(key.law_identity);
  encoder.u64(key.law_generation);
}

void encode_candidate(Encoder &encoder,
                      const CompositionCandidateV1 &candidate) noexcept {
  encoder.u64(candidate.identity);
  encoder.u64(candidate.source_identity);
  encoder.u64(candidate.material_identity);
  encoder.u64(candidate.provenance_receipt);
  encoder.byte(static_cast<std::uint8_t>(candidate.source_kind));
  encoder.byte(static_cast<std::uint8_t>(candidate.phase));
  encoder.byte(candidate.term_count);
  encoder.byte(candidate.hazard_severity);
  encoder.u16(candidate.resource_mask);
  encoder.u16(candidate.hazard_mask);
  encoder.u16(candidate.industry_mask);
  encoder.u16(candidate.accessibility_cue_mask);
  for (std::size_t index = 0; index < candidate.term_count; ++index)
    encode_term(encoder, candidate.terms[index]);
  encoder.u64(candidate.mass_nano_u);
  encoder.i64(candidate.net_charge_milli_electrons);
  encoder.u32(candidate.stoichiometric_atom_count);
  encoder.u32(candidate.resource_yield_permille);
  encoder.u16(candidate.accessibility_permille);
  encoder.u16(candidate.solvability_permille);
  encoder.u32(candidate.rank_score_permille);
}

[[nodiscard]] bool checked_add_i64(std::int64_t left, std::int64_t right,
                                   std::int64_t &output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
    return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool checked_add_u64(std::uint64_t left, std::uint64_t right,
                                   std::uint64_t &output) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool checked_mul_u64(std::uint64_t left, std::uint64_t right,
                                   std::uint64_t &output) noexcept {
  if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left)
    return false;
  output = left * right;
  return true;
}

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t derive(std::uint64_t seed, std::uint64_t domain,
                                   std::uint64_t context) noexcept {
  const auto value = mix(seed ^ mix(domain) ^ mix(context));
  return value == 0U ? mix(domain + context + 1U) : value;
}

[[nodiscard]] std::uint16_t active_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT16_C(1) << dimension) - 1U);
}

[[nodiscard]] bool valid_phase(PhaseV1 phase) noexcept {
  return phase_bit_v1(phase) != 0U;
}

[[nodiscard]] bool valid_solvent(SolventClassV1 solvent) noexcept {
  return solvent_bit_v1(solvent) != 0U;
}

[[nodiscard]] bool valid_history_kind(CelestialEventKindV1 kind) noexcept {
  const auto value = static_cast<std::uint8_t>(kind);
  return value >= static_cast<std::uint8_t>(CelestialEventKindV1::Formation) &&
         value <= static_cast<std::uint8_t>(CelestialEventKindV1::DimensionalFold);
}

[[nodiscard]] bool valid_source_kind(CandidateSourceKindV1 source) noexcept {
  return source == CandidateSourceKindV1::Element ||
         source == CandidateSourceKindV1::Material ||
         source == CandidateSourceKindV1::ReactionProduct;
}

[[nodiscard]] bool cancelled(const GenerationControlV1 &control) noexcept {
  return control.cancel_requested != nullptr &&
         control.cancel_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] GeochemistryStatusV1 advance_work(
    const GenerationControlV1 &control, const GeochemistryLawV1 &law,
    std::uint32_t amount, std::uint32_t &work) noexcept {
  if (cancelled(control)) return GeochemistryStatusV1::Cancelled;
  if (amount > std::numeric_limits<std::uint32_t>::max() - work)
    return GeochemistryStatusV1::ArithmeticOverflow;
  work += amount;
  const auto maximum = control.maximum_work_units != 0U
                           ? control.maximum_work_units
                           : law.maximum_work_units;
  if (maximum != 0U && work > maximum)
    return GeochemistryStatusV1::WorkBudgetExceeded;
  if (cancelled(control)) return GeochemistryStatusV1::Cancelled;
  return GeochemistryStatusV1::Ready;
}

template <typename T, std::size_t N>
[[nodiscard]] bool inactive_zero(const std::array<T, N> &values,
                                 std::size_t active) noexcept {
  for (std::size_t index = active; index < N; ++index)
    if (!(values[index] == T{})) return false;
  return true;
}

[[nodiscard]] const ElementRecordV1 *find_element(const RegistryV1 &registry,
                                                  std::uint64_t identity) noexcept {
  const auto *begin = registry.elements.data();
  const auto *end = begin + registry.element_count;
  const auto *found = std::lower_bound(
      begin, end, identity,
      [](const ElementRecordV1 &record, std::uint64_t id) {
        return record.identity < id;
      });
  return found != end && found->identity == identity ? found : nullptr;
}

[[nodiscard]] const MaterialRecordV1 *find_material(
    const RegistryV1 &registry, std::uint64_t identity) noexcept {
  const auto *begin = registry.materials.data();
  const auto *end = begin + registry.material_count;
  const auto *found = std::lower_bound(
      begin, end, identity,
      [](const MaterialRecordV1 &record, std::uint64_t id) {
        return record.identity < id;
      });
  return found != end && found->identity == identity ? found : nullptr;
}

[[nodiscard]] std::int64_t absolute_i64(std::int64_t value) noexcept {
  return value == std::numeric_limits<std::int64_t>::min()
             ? std::numeric_limits<std::int64_t>::max()
             : (value < 0 ? -value : value);
}

[[nodiscard]] std::int64_t clamp_i64(std::int64_t value, std::int64_t minimum,
                                     std::int64_t maximum) noexcept {
  return std::min(maximum, std::max(minimum, value));
}

[[nodiscard]] std::uint16_t clamp_permille(std::int64_t value) noexcept {
  return static_cast<std::uint16_t>(clamp_i64(value, 0, 1000));
}

struct EffectiveEnvironment final {
  std::int64_t temperature_mk = 0;
  std::int64_t pressure_milli_atm = 0;
  std::int64_t redox_millivolts = 0;
  std::int64_t radiation_milli = 0;
  std::int64_t energy_milli = 0;
  std::int64_t solvent_affinity_permille = 1000;
};

[[nodiscard]] GeochemistryStatusV1 effective_environment(
    const EnvironmentV1 &environment, const CelestialHistoryV1 &history,
    EffectiveEnvironment &output) noexcept {
  EffectiveEnvironment value{
      static_cast<std::int64_t>(environment.temperature_mk),
      static_cast<std::int64_t>(environment.pressure_milli_atm),
      static_cast<std::int64_t>(environment.redox_millivolts),
      static_cast<std::int64_t>(environment.radiation_milli),
      static_cast<std::int64_t>(environment.energy_milli), 1000};
  for (std::size_t index = 0; index < history.record_count; ++index) {
    const auto &event = history.records[index];
    std::int64_t next = 0;
    if (!checked_add_i64(value.temperature_mk, event.temperature_delta_mk,
                         next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.temperature_mk = next;
    if (!checked_add_i64(value.pressure_milli_atm,
                         event.pressure_delta_milli_atm, next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.pressure_milli_atm = next;
    if (!checked_add_i64(value.redox_millivolts, event.redox_delta_millivolts,
                         next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.redox_millivolts = next;
    if (!checked_add_i64(value.radiation_milli, event.radiation_delta_milli,
                         next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.radiation_milli = next;
    if (!checked_add_i64(value.energy_milli, event.energy_delta_milli, next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.energy_milli = next;
    if (!checked_add_i64(value.solvent_affinity_permille,
                         event.solvent_delta_permille, next))
      return GeochemistryStatusV1::ArithmeticOverflow;
    value.solvent_affinity_permille = next;
  }
  value.temperature_mk = std::max<std::int64_t>(0, value.temperature_mk);
  value.pressure_milli_atm = std::max<std::int64_t>(0, value.pressure_milli_atm);
  value.radiation_milli = std::max<std::int64_t>(0, value.radiation_milli);
  value.energy_milli = std::max<std::int64_t>(0, value.energy_milli);
  value.solvent_affinity_permille =
      clamp_i64(value.solvent_affinity_permille, 0, 1000);
  output = value;
  return GeochemistryStatusV1::Ready;
}

[[nodiscard]] PhaseV1 select_phase(std::uint16_t allowed,
                                   std::uint16_t law_allowed,
                                   std::int64_t temperature_mk,
                                   std::int64_t pressure_milli_atm,
                                   std::uint64_t salt) noexcept {
  const auto mask = static_cast<std::uint16_t>(allowed & law_allowed);
  const auto prefer = [&mask](PhaseV1 phase) noexcept {
    return (mask & phase_bit_v1(phase)) != 0U;
  };
  if (temperature_mk < 250000 && prefer(PhaseV1::Solid))
    return PhaseV1::Solid;
  if (temperature_mk < 1000000 && prefer(PhaseV1::Liquid))
    return PhaseV1::Liquid;
  if (pressure_milli_atm > 5000 && prefer(PhaseV1::Supercritical))
    return PhaseV1::Supercritical;
  if (temperature_mk < 2500000 && prefer(PhaseV1::Gas)) return PhaseV1::Gas;
  if (temperature_mk < 10000000 && prefer(PhaseV1::Plasma))
    return PhaseV1::Plasma;
  if (prefer(PhaseV1::Exotic) && (salt & 3U) == 0U) return PhaseV1::Exotic;
  constexpr std::array<PhaseV1, 6U> order{
      PhaseV1::Solid, PhaseV1::Liquid, PhaseV1::Gas, PhaseV1::Plasma,
      PhaseV1::Supercritical, PhaseV1::Exotic};
  for (const auto phase : order)
    if (prefer(phase)) return phase;
  return static_cast<PhaseV1>(0);
}

void add_flags_to_candidate(std::uint32_t flags, std::uint16_t &resource,
                            std::uint16_t &hazard, std::uint16_t &industry) noexcept {
  if ((flags & ElementResourceBearingV1) != 0U) resource |= ResourceRawMatterV1;
  if ((flags & ElementConductiveV1) != 0U) {
    resource |= ResourceEnergyStorageV1 | ResourceStructuralV1;
    industry |= IndustryEnergyV1 | IndustryFabricationV1;
  }
  if ((flags & ElementCatalyticV1) != 0U) {
    resource |= ResourceCatalystV1;
    industry |= IndustryCatalysisV1;
  }
  if ((flags & ElementOpticalV1) != 0U) {
    resource |= ResourceOpticalV1;
    industry |= IndustrySpectralV1;
  }
  if ((flags & ElementAcousticV1) != 0U) {
    resource |= ResourceAcousticV1;
    industry |= IndustryAcousticV1;
  }
  if ((flags & ElementRadioactiveV1) != 0U) {
    hazard |= HazardRadiationV1;
    industry |= IndustryShieldingV1 | IndustryEnergyV1;
  }
  if ((flags & ElementVolatileV1) != 0U) hazard |= HazardVolatileV1;
  if ((flags & ElementCorrosiveV1) != 0U) hazard |= HazardCorrosiveV1;
  if ((flags & ElementToxicV1) != 0U) {
    hazard |= HazardToxicV1;
    industry |= IndustryMedicineV1;
  }
}

void add_material_flags_to_candidate(std::uint32_t flags,
                                     std::uint16_t &resource,
                                     std::uint16_t &hazard,
                                     std::uint16_t &industry) noexcept {
  if ((flags & MaterialResourceBearingV1) != 0U) resource |= ResourceRawMatterV1;
  if ((flags & MaterialConductiveV1) != 0U) {
    resource |= ResourceEnergyStorageV1 | ResourceStructuralV1;
    industry |= IndustryEnergyV1 | IndustryFabricationV1;
  }
  if ((flags & MaterialCatalyticV1) != 0U) {
    resource |= ResourceCatalystV1;
    industry |= IndustryCatalysisV1;
  }
  if ((flags & MaterialOpticalV1) != 0U) {
    resource |= ResourceOpticalV1;
    industry |= IndustrySpectralV1;
  }
  if ((flags & MaterialAcousticV1) != 0U) {
    resource |= ResourceAcousticV1;
    industry |= IndustryAcousticV1;
  }
  if ((flags & MaterialRadioactiveV1) != 0U) {
    hazard |= HazardRadiationV1;
    industry |= IndustryShieldingV1 | IndustryEnergyV1;
  }
  if ((flags & MaterialVolatileV1) != 0U) hazard |= HazardVolatileV1;
  if ((flags & MaterialCorrosiveV1) != 0U) hazard |= HazardCorrosiveV1;
  if ((flags & MaterialToxicV1) != 0U) {
    hazard |= HazardToxicV1;
    industry |= IndustryMedicineV1;
  }
}

[[nodiscard]] std::uint8_t hazard_severity(std::uint16_t hazard) noexcept {
  std::uint8_t count = 0;
  for (std::uint16_t bit = 1U; bit != 0U && bit <= HazardExoticPhaseV1;
       bit = static_cast<std::uint16_t>(bit << 1U))
    if ((hazard & bit) != 0U) ++count;
  return static_cast<std::uint8_t>(std::min<std::uint8_t>(3U, count));
}

[[nodiscard]] std::uint16_t cue_mask(std::uint16_t resource,
                                     std::uint16_t hazard) noexcept {
  // Shape, pattern, and text exist for every admitted candidate. Audio and
  // haptic channels are extra equivalent cues for non-visual hazards and
  // acoustic/spectral material; color is intentionally never the sole cue.
  std::uint16_t mask = UINT16_C(0x0007);
  if ((resource & (ResourceAcousticV1 | ResourceOpticalV1)) != 0U ||
      (hazard & HazardRadiationV1) != 0U)
    mask |= UINT16_C(0x0008);
  if (hazard != HazardNoneV1) mask |= UINT16_C(0x0010);
  return mask;
}

[[nodiscard]] std::uint32_t score_for_environment(
    std::uint32_t abundance, std::int64_t redox,
    std::int16_t preferred_redox, std::int64_t radiation,
    std::uint16_t solvent_mask, SolventClassV1 solvent, std::uint64_t salt) noexcept {
  std::int64_t score = std::min<std::uint32_t>(1000U, abundance);
  const auto redox_delta = absolute_i64(redox - preferred_redox);
  score += redox_delta > 2000 ? 0 : 250;
  if ((solvent_mask & solvent_bit_v1(solvent)) != 0U) score += 150;
  if (radiation < 500) score += 100;
  score += static_cast<std::int64_t>(salt % 101U);
  return static_cast<std::uint32_t>(std::min<std::int64_t>(1000, score));
}

[[nodiscard]] std::uint32_t bounded_yield(std::uint32_t score,
                                          std::uint64_t salt,
                                          std::uint32_t multiplier) noexcept {
  const auto base = static_cast<std::uint64_t>(score) * multiplier;
  const auto variant = salt % 101U;
  const auto value = std::min<std::uint64_t>(1000U, base / 4U + variant);
  return static_cast<std::uint32_t>(value);
}

[[nodiscard]] bool better_candidate(const CompositionCandidateV1 &left,
                                    const CompositionCandidateV1 &right) noexcept {
  if (left.rank_score_permille != right.rank_score_permille)
    return left.rank_score_permille > right.rank_score_permille;
  return left.identity < right.identity;
}

void insert_candidate(
    std::array<CompositionCandidateV1, kMaximumCandidatesV1> &candidates,
    std::uint8_t &count, const CompositionCandidateV1 &candidate,
    std::uint16_t maximum_candidates) noexcept {
  const auto limit = std::min<std::size_t>(maximum_candidates,
                                           kMaximumCandidatesV1);
  std::size_t position = 0;
  while (position < count && better_candidate(candidates[position], candidate))
    ++position;
  if (position >= limit) return;
  const auto old_count = static_cast<std::size_t>(count);
  const auto new_count = std::min<std::size_t>(limit, old_count + 1U);
  const auto last_to_move = std::min<std::size_t>(old_count, limit - 1U);
  for (std::size_t index = last_to_move; index > position; --index)
    candidates[index] = candidates[index - 1U];
  candidates[position] = candidate;
  count = static_cast<std::uint8_t>(new_count);
}

[[nodiscard]] GeochemistryStatusV1 build_element_candidate(
    const GeochemistryGenerationRequestV1 &request,
    const EffectiveEnvironment &environment, const ElementRecordV1 &element,
    std::uint64_t salt, CompositionCandidateV1 &output) noexcept {
  const auto *law = request.law;
  const auto law_phase_mask =
      law->phase_mask_by_dimension[request.key.dimension - kMinimumDimension];
  const auto phase = select_phase(element.allowed_phase_mask, law_phase_mask,
                                  environment.temperature_mk,
                                  environment.pressure_milli_atm, salt);
  if (!valid_phase(phase)) return GeochemistryStatusV1::InvalidPhase;
  CompositionCandidateV1 candidate{};
  candidate.identity = derive(salt, kCandidateDomain, element.identity);
  candidate.source_identity = element.identity;
  candidate.material_identity = element.identity;
  candidate.provenance_receipt = element.admission_receipt;
  candidate.source_kind = CandidateSourceKindV1::Element;
  candidate.phase = phase;
  candidate.term_count = 1U;
  candidate.terms[0].element_identity = element.identity;
  candidate.terms[0].atom_count = static_cast<std::uint16_t>(1U + salt % 4U);
  if (element.oxidation_state_count != 0U) {
    const auto oxidation_index = static_cast<std::size_t>(
        (salt >> 8U) % element.oxidation_state_count);
    candidate.terms[0].formal_charge_milli_electrons =
        element.oxidation_states_milli_electrons[oxidation_index];
  }
  candidate.stoichiometric_atom_count = candidate.terms[0].atom_count;
  if (!checked_mul_u64(element.mass_nano_u, candidate.terms[0].atom_count,
                       candidate.mass_nano_u))
    return GeochemistryStatusV1::ArithmeticOverflow;
  candidate.net_charge_milli_electrons =
      static_cast<std::int64_t>(candidate.terms[0].formal_charge_milli_electrons) *
      candidate.terms[0].atom_count;
  add_flags_to_candidate(element.flags, candidate.resource_mask,
                         candidate.hazard_mask, candidate.industry_mask);
  if (environment.temperature_mk > element.plasma_temperature_mk)
    candidate.hazard_mask |= HazardThermalV1;
  if (environment.pressure_milli_atm > element.critical_pressure_milli_atm)
    candidate.hazard_mask |= HazardPressureV1;
  if (absolute_i64(environment.redox_millivolts -
                   element.preferred_redox_millivolts) > 2000)
    candidate.hazard_mask |= HazardRedoxV1;
  if (phase == PhaseV1::Exotic || phase == PhaseV1::Plasma)
    candidate.hazard_mask |= HazardExoticPhaseV1;
  candidate.hazard_severity = hazard_severity(candidate.hazard_mask);
  const auto compatibility = score_for_environment(
      element.abundance_permille, environment.redox_millivolts,
      element.preferred_redox_millivolts, environment.radiation_milli,
      element.solvent_affinity_mask, request.environment->solvent_class, salt);
  candidate.resource_yield_permille =
      (candidate.resource_mask == ResourceNoneV1)
          ? 0U
          : bounded_yield(compatibility, salt >> 16U,
                          (candidate.resource_mask & ResourceRawMatterV1) != 0U
                              ? 4U
                              : 2U);
  const auto distance_penalty =
      std::min<std::uint32_t>(500U, request.environment->distance_milli_cells / 20U);
  candidate.accessibility_permille = clamp_permille(
      1000 - static_cast<std::int64_t>(candidate.hazard_severity) * 100 -
      distance_penalty - static_cast<std::int64_t>(environment.radiation_milli / 20));
  candidate.accessibility_cue_mask = cue_mask(candidate.resource_mask,
                                              candidate.hazard_mask);
  candidate.solvability_permille = clamp_permille(
      static_cast<std::int64_t>(compatibility) +
      static_cast<std::int64_t>(candidate.resource_yield_permille) / 2 -
      static_cast<std::int64_t>(candidate.hazard_severity) * 80);
  candidate.rank_score_permille = std::min<std::uint32_t>(
      1000U, candidate.solvability_permille + compatibility / 3U +
                 static_cast<std::uint32_t>(salt % 37U));
  output = candidate;
  return GeochemistryStatusV1::Ready;
}

[[nodiscard]] GeochemistryStatusV1 build_material_candidate(
    const GeochemistryGenerationRequestV1 &request,
    const EffectiveEnvironment &environment, const MaterialRecordV1 &material,
    CandidateSourceKindV1 source_kind, std::uint64_t source_identity,
    std::uint64_t provenance_receipt, std::uint64_t salt,
    std::uint16_t extra_hazard, std::uint16_t extra_industry,
    CompositionCandidateV1 &output) noexcept {
  const auto *registry = request.registry;
  const auto *law = request.law;
  const auto law_phase_mask =
      law->phase_mask_by_dimension[request.key.dimension - kMinimumDimension];
  const auto phase = select_phase(material.allowed_phase_mask, law_phase_mask,
                                  environment.temperature_mk,
                                  environment.pressure_milli_atm, salt);
  if (!valid_phase(phase)) return GeochemistryStatusV1::InvalidPhase;
  if (environment.temperature_mk < material.minimum_temperature_mk ||
      environment.temperature_mk > material.maximum_temperature_mk ||
      environment.pressure_milli_atm < material.minimum_pressure_milli_atm ||
      environment.pressure_milli_atm > material.maximum_pressure_milli_atm)
    return GeochemistryStatusV1::InvalidPhase;
  CompositionCandidateV1 candidate{};
  candidate.identity = derive(salt, kCandidateDomain, source_identity);
  candidate.source_identity = source_identity;
  candidate.material_identity = material.identity;
  candidate.provenance_receipt = provenance_receipt;
  candidate.source_kind = source_kind;
  candidate.phase = phase;
  candidate.term_count = material.term_count;
  candidate.resource_mask = material.resource_mask;
  candidate.hazard_mask = static_cast<std::uint16_t>(material.hazard_mask | extra_hazard);
  candidate.industry_mask = static_cast<std::uint16_t>(material.industry_mask | extra_industry);
  for (std::size_t index = 0; index < material.term_count; ++index) {
    candidate.terms[index] = material.terms[index];
    const auto *element = find_element(*registry, material.terms[index].element_identity);
    if (element == nullptr) return GeochemistryStatusV1::InvalidReference;
    std::uint64_t term_mass = 0;
    if (!checked_mul_u64(element->mass_nano_u,
                         material.terms[index].atom_count, term_mass) ||
        !checked_add_u64(candidate.mass_nano_u, term_mass,
                         candidate.mass_nano_u))
      return GeochemistryStatusV1::ArithmeticOverflow;
    const auto term_charge = static_cast<std::int64_t>(
        material.terms[index].formal_charge_milli_electrons) *
        material.terms[index].atom_count;
    if (!checked_add_i64(candidate.net_charge_milli_electrons, term_charge,
                         candidate.net_charge_milli_electrons))
      return GeochemistryStatusV1::ArithmeticOverflow;
    if (candidate.stoichiometric_atom_count >
        std::numeric_limits<std::uint32_t>::max() -
            material.terms[index].atom_count)
      return GeochemistryStatusV1::ArithmeticOverflow;
    candidate.stoichiometric_atom_count += material.terms[index].atom_count;
  }
  add_material_flags_to_candidate(material.flags, candidate.resource_mask,
                                  candidate.hazard_mask, candidate.industry_mask);
  if (environment.temperature_mk > material.maximum_temperature_mk)
    candidate.hazard_mask |= HazardThermalV1;
  if (environment.pressure_milli_atm > material.maximum_pressure_milli_atm)
    candidate.hazard_mask |= HazardPressureV1;
  if ((material.solvent_affinity_mask &
       solvent_bit_v1(request.environment->solvent_class)) == 0U)
    candidate.hazard_mask |= HazardRedoxV1;
  if (phase == PhaseV1::Exotic || phase == PhaseV1::Plasma)
    candidate.hazard_mask |= HazardExoticPhaseV1;
  candidate.hazard_severity = hazard_severity(candidate.hazard_mask);
  const auto stability_temperature =
      environment.temperature_mk >= material.minimum_temperature_mk &&
      environment.temperature_mk <= material.maximum_temperature_mk;
  const auto stability_pressure =
      environment.pressure_milli_atm >= material.minimum_pressure_milli_atm &&
      environment.pressure_milli_atm <= material.maximum_pressure_milli_atm;
  const auto compatibility = static_cast<std::uint32_t>(
      (stability_temperature ? 400U : 0U) +
      (stability_pressure ? 300U : 0U) +
      (((material.solvent_affinity_mask &
         solvent_bit_v1(request.environment->solvent_class)) != 0U)
           ? 200U
           : 0U) +
      salt % 101U);
  candidate.resource_yield_permille =
      candidate.resource_mask == ResourceNoneV1
          ? 0U
          : bounded_yield(compatibility, salt >> 16U, 4U);
  candidate.accessibility_permille = clamp_permille(
      1000 - static_cast<std::int64_t>(candidate.hazard_severity) * 100 -
      static_cast<std::int64_t>(request.environment->distance_milli_cells / 20U) -
      static_cast<std::int64_t>(environment.radiation_milli / 20));
  candidate.accessibility_permille = std::max(
      candidate.accessibility_permille, material.minimum_accessibility_permille);
  candidate.accessibility_cue_mask = cue_mask(candidate.resource_mask,
                                              candidate.hazard_mask);
  candidate.solvability_permille = clamp_permille(
      static_cast<std::int64_t>(compatibility) +
      static_cast<std::int64_t>(candidate.resource_yield_permille) / 2 -
      static_cast<std::int64_t>(candidate.hazard_severity) * 80);
  candidate.rank_score_permille = std::min<std::uint32_t>(
      1000U, candidate.solvability_permille + compatibility / 3U +
                 static_cast<std::uint32_t>(salt % 37U));
  output = candidate;
  return GeochemistryStatusV1::Ready;
}

[[nodiscard]] GeochemistryStatusV1 validate_key(
    const GeochemistryGenerationRequestV1 &request) noexcept {
  if (request.registry == nullptr || request.history == nullptr ||
      request.environment == nullptr || request.law == nullptr)
    return GeochemistryStatusV1::InvalidRequest;
  const auto &key = request.key;
  if (key.version != kSchemaVersionV1 || key.world_seed == 0U ||
      key.domain_key == 0U || key.world_identity == 0U ||
      key.chunk_identity == 0U || key.dimension < kMinimumDimension ||
      key.dimension > kMaximumDimension ||
      key.active_axis_mask != active_axis_mask(key.dimension) ||
      key.registry_digest == 0U || key.history_digest == 0U ||
      key.law_identity == 0U || key.law_generation == 0U)
    return GeochemistryStatusV1::InvalidRequest;
  if (key.registry_digest != request.registry->registry_digest ||
      key.history_digest != request.history->history_digest ||
      key.law_identity != request.law->law_identity ||
      key.law_generation != request.law->generation_head)
    return GeochemistryStatusV1::StaleAuthority;
  return GeochemistryStatusV1::Ready;
}

} // namespace

std::uint64_t compute_registry_digest_v1(const RegistryV1 &registry) noexcept {
  Encoder encoder{};
  encoder.u32(registry.version);
  encoder.u64(registry.registry_identity);
  encoder.u64(registry.admission_generation);
  encoder.u64(registry.registry_admission_receipt);
  encoder.u16(registry.element_count);
  encoder.u16(registry.material_count);
  encoder.u16(registry.reaction_count);
  for (std::size_t index = 0; index < registry.element_count &&
                              index < kMaximumElementsV1;
       ++index)
    encode_element(encoder, registry.elements[index]);
  for (std::size_t index = 0; index < registry.material_count &&
                              index < kMaximumMaterialsV1;
       ++index)
    encode_material(encoder, registry.materials[index]);
  for (std::size_t index = 0; index < registry.reaction_count &&
                              index < kMaximumReactionsV1;
       ++index)
    encode_reaction(encoder, registry.reactions[index]);
  return encoder.digest;
}

std::uint64_t compute_history_digest_v1(
    const CelestialHistoryV1 &history) noexcept {
  Encoder encoder{};
  encoder.u32(history.version);
  encoder.u16(history.record_count);
  encoder.u64(history.history_head);
  for (std::size_t index = 0; index < history.record_count &&
                              index < kMaximumCelestialHistoryV1;
       ++index)
    encode_history_record(encoder, history.records[index]);
  return encoder.digest;
}

std::uint64_t compute_environment_digest_v1(
    const EnvironmentV1 &environment) noexcept {
  Encoder encoder{};
  encoder.u64(environment.environment_identity);
  encoder.u64(environment.solvent_identity);
  encoder.byte(static_cast<std::uint8_t>(environment.solvent_class));
  encoder.u64(environment.temperature_mk);
  encoder.u64(environment.pressure_milli_atm);
  encoder.i32(environment.redox_millivolts);
  encoder.u32(environment.radiation_milli);
  encoder.u32(environment.energy_milli);
  encoder.u32(environment.distance_milli_cells);
  encoder.u32(environment.gravity_milli_g);
  return encoder.digest;
}

std::uint64_t compute_generation_provenance_digest_v1(
    const GenerationProvenanceV1 &provenance) noexcept {
  Encoder encoder{};
  encoder.u64(provenance.generator_identity);
  encoder.u32(provenance.generator_version);
  encoder.u32(provenance.schema_version);
  encode_key(encoder, provenance.key);
  encoder.u64(provenance.environment_digest);
  encoder.u64(provenance.history_head);
  encoder.u64(provenance.registry_admission_receipt);
  encoder.u64(provenance.material_law_head);
  encoder.u64(provenance.seed_diversity_digest);
  return encoder.digest;
}

std::uint64_t compute_packet_digest_v1(
    const GeochemistryCandidatePacketV1 &packet) noexcept {
  Encoder encoder{};
  encoder.u32(packet.version);
  encoder.byte(packet.dimension);
  encoder.byte(packet.candidate_count);
  encoder.u16(packet.active_element_count);
  encoder.u16(packet.active_material_count);
  encoder.u16(packet.active_reaction_count);
  encoder.u16(packet.accessible_candidate_count);
  encoder.u16(packet.solvable_candidate_count);
  encoder.u16(packet.resource_candidate_count);
  encoder.u32(packet.sparse_element_visits);
  encoder.u32(packet.sparse_material_visits);
  encoder.u32(packet.sparse_reaction_visits);
  encoder.u32(packet.dense_reaction_pair_evaluations);
  encoder.u32(packet.work_units);
  encoder.u64(packet.mass_budget_used_nano_u);
  encoder.u64(packet.absolute_charge_budget_used_milli_electrons);
  encoder.u32(packet.stoichiometry_budget_used_atoms);
  encoder.u32(packet.resource_budget_used_permille);
  encoder.u16(packet.aggregate_accessibility_permille);
  encoder.u16(packet.aggregate_solvability_permille);
  encoder.u64(packet.provenance.generator_identity);
  encoder.u32(packet.provenance.generator_version);
  encoder.u32(packet.provenance.schema_version);
  encode_key(encoder, packet.provenance.key);
  encoder.u64(packet.provenance.environment_digest);
  encoder.u64(packet.provenance.history_head);
  encoder.u64(packet.provenance.registry_admission_receipt);
  encoder.u64(packet.provenance.material_law_head);
  encoder.u64(packet.provenance.seed_diversity_digest);
  encoder.u64(packet.provenance.provenance_digest);
  for (std::size_t index = 0; index < packet.candidate_count &&
                              index < kMaximumCandidatesV1;
       ++index)
    encode_candidate(encoder, packet.candidates[index]);
  return encoder.digest;
}

void seal_registry_v1(RegistryV1 &registry) noexcept {
  registry.registry_digest = compute_registry_digest_v1(registry);
}

void seal_history_v1(CelestialHistoryV1 &history) noexcept {
  history.history_digest = compute_history_digest_v1(history);
}

GeochemistryStatusV1 validate_registry_v1(const RegistryV1 &registry) noexcept {
  if (registry.version != kSchemaVersionV1 || registry.registry_identity == 0U ||
      registry.admission_generation == 0U ||
      registry.registry_admission_receipt == 0U || registry.reserved != 0U ||
      registry.element_count == 0U || registry.element_count > kMaximumElementsV1 ||
      registry.material_count > kMaximumMaterialsV1 ||
      registry.reaction_count > kMaximumReactionsV1)
    return GeochemistryStatusV1::InvalidRegistry;
  for (std::size_t index = 0; index < registry.element_count; ++index) {
    const auto &element = registry.elements[index];
    if (element.identity == 0U || element.admission_receipt == 0U ||
        element.admitted != 1U || element.atomic_number == 0U ||
        element.oxidation_state_count == 0U ||
        element.oxidation_state_count > element.oxidation_states_milli_electrons.size() ||
        element.mass_nano_u == 0U || element.abundance_permille > 1000U ||
        element.solidus_temperature_mk > element.liquidus_temperature_mk ||
        element.liquidus_temperature_mk > element.vaporization_temperature_mk ||
        element.vaporization_temperature_mk > element.plasma_temperature_mk ||
        element.critical_pressure_milli_atm == 0U ||
        (element.allowed_phase_mask & ~kKnownPhaseMask) != 0U ||
        element.allowed_phase_mask == 0U || element.solvent_affinity_mask == 0U ||
        element.charge_capacity_milli_electrons == 0U ||
        (element.flags & ~kKnownElementFlags) != 0U)
      return GeochemistryStatusV1::InvalidRegistry;
    if (index != 0U && registry.elements[index - 1U].identity >= element.identity)
      return GeochemistryStatusV1::DuplicateOrUnsorted;
    for (std::size_t oxidation = 0; oxidation < element.oxidation_state_count;
         ++oxidation) {
      const auto value = element.oxidation_states_milli_electrons[oxidation];
      if (absolute_i64(value) > element.charge_capacity_milli_electrons ||
          (oxidation != 0U &&
           element.oxidation_states_milli_electrons[oxidation - 1U] >= value))
        return GeochemistryStatusV1::InvalidRegistry;
    }
  }
  if (!inactive_zero(registry.elements, registry.element_count))
    return GeochemistryStatusV1::InvalidRegistry;
  for (std::size_t index = 0; index < registry.material_count; ++index) {
    const auto &material = registry.materials[index];
    if (material.identity == 0U || material.admission_receipt == 0U ||
        material.admitted != 1U || material.term_count == 0U ||
        material.term_count > kMaximumCompositionTermsV1 ||
        material.allowed_phase_mask == 0U ||
        (material.allowed_phase_mask & ~kKnownPhaseMask) != 0U ||
        material.solvent_affinity_mask == 0U || material.reserved != 0U ||
        material.minimum_temperature_mk > material.maximum_temperature_mk ||
        material.minimum_pressure_milli_atm > material.maximum_pressure_milli_atm ||
        (material.flags & ~kKnownMaterialFlags) != 0U ||
        (material.resource_mask & ~kKnownResourceMask) != 0U ||
        (material.industry_mask & ~kKnownIndustryMask) != 0U ||
        (material.hazard_mask & ~kKnownHazardMask) != 0U ||
        material.minimum_accessibility_permille > 1000U)
      return GeochemistryStatusV1::InvalidRegistry;
    if (index != 0U && registry.materials[index - 1U].identity >= material.identity)
      return GeochemistryStatusV1::DuplicateOrUnsorted;
    for (std::size_t term = 0; term < material.term_count; ++term) {
      const auto &composition = material.terms[term];
      if (composition.element_identity == 0U || composition.atom_count == 0U ||
          composition.atom_count > 64U ||
          find_element(registry, composition.element_identity) == nullptr ||
          (term != 0U && material.terms[term - 1U].element_identity >=
                              composition.element_identity))
        return GeochemistryStatusV1::InvalidRegistry;
    }
    if (!inactive_zero(material.terms, material.term_count))
      return GeochemistryStatusV1::InvalidRegistry;
  }
  if (!inactive_zero(registry.materials, registry.material_count))
    return GeochemistryStatusV1::InvalidRegistry;
  for (std::size_t index = 0; index < registry.reaction_count; ++index) {
    const auto &reaction = registry.reactions[index];
    if (reaction.identity == 0U || reaction.admission_receipt == 0U ||
        reaction.admitted != 1U || reaction.minimum_dimension < kMinimumDimension ||
        reaction.minimum_dimension > kMaximumDimension || reaction.solvent_mask == 0U ||
        reaction.reactant_material_identity == 0U ||
        reaction.product_material_identity == 0U ||
        reaction.reactant_material_identity == reaction.product_material_identity ||
        find_material(registry, reaction.reactant_material_identity) == nullptr ||
        find_material(registry, reaction.product_material_identity) == nullptr ||
        (reaction.catalyst_element_identity != 0U &&
         find_element(registry, reaction.catalyst_element_identity) == nullptr) ||
        reaction.minimum_temperature_mk > reaction.maximum_temperature_mk ||
        reaction.minimum_redox_millivolts > reaction.maximum_redox_millivolts ||
        (reaction.output_hazard_mask & ~kKnownHazardMask) != 0U ||
        (reaction.output_industry_mask & ~kKnownIndustryMask) != 0U ||
        reaction.activation_bias_permille > 1000U)
      return GeochemistryStatusV1::InvalidRegistry;
    if (index != 0U && registry.reactions[index - 1U].identity >= reaction.identity)
      return GeochemistryStatusV1::DuplicateOrUnsorted;
  }
  if (!inactive_zero(registry.reactions, registry.reaction_count))
    return GeochemistryStatusV1::InvalidRegistry;
  if (registry.registry_digest != compute_registry_digest_v1(registry))
    return GeochemistryStatusV1::NonCanonicalDigest;
  return GeochemistryStatusV1::Ready;
}

GeochemistryStatusV1 validate_history_v1(
    const CelestialHistoryV1 &history) noexcept {
  if (history.version != kSchemaVersionV1 || history.record_count > kMaximumCelestialHistoryV1 ||
      history.history_head == 0U || history.reserved != 0U)
    return GeochemistryStatusV1::InvalidHistory;
  for (std::size_t index = 0; index < history.record_count; ++index) {
    const auto &record = history.records[index];
    if (record.identity == 0U || record.provenance_receipt == 0U ||
        record.source_body_identity == 0U || !valid_history_kind(record.kind) ||
        absolute_i64(record.temperature_delta_mk) > kMaximumHistoryDelta ||
        absolute_i64(record.pressure_delta_milli_atm) > kMaximumHistoryDelta ||
        absolute_i64(record.redox_delta_millivolts) > kMaximumHistoryDelta ||
        absolute_i64(record.radiation_delta_milli) > kMaximumHistoryDelta ||
        absolute_i64(record.solvent_delta_permille) > kMaximumHistoryDelta ||
        absolute_i64(record.energy_delta_milli) > kMaximumHistoryDelta ||
        (index != 0U &&
         (history.records[index - 1U].sequence >= record.sequence ||
          history.records[index - 1U].identity >= record.identity)))
      return GeochemistryStatusV1::InvalidHistory;
  }
  if (!inactive_zero(history.records, history.record_count))
    return GeochemistryStatusV1::InvalidHistory;
  if (history.history_digest != compute_history_digest_v1(history))
    return GeochemistryStatusV1::NonCanonicalDigest;
  return GeochemistryStatusV1::Ready;
}

GeochemistryStatusV1 validate_law_v1(const GeochemistryLawV1 &law,
                                     std::uint8_t dimension) noexcept {
  if (law.version != kSchemaVersionV1 || law.law_identity == 0U ||
      law.generation_head == 0U || law.material_law_head == 0U ||
      law.minimum_dimension != kMinimumDimension ||
      law.maximum_dimension != kMaximumDimension ||
      dimension < law.minimum_dimension || dimension > law.maximum_dimension ||
      (law.allowed_phase_mask & ~kKnownPhaseMask) != 0U ||
      law.allowed_phase_mask == 0U || law.maximum_mass_nano_u == 0U ||
      law.maximum_absolute_charge_milli_electrons == 0U ||
      law.maximum_stoichiometric_atoms == 0U || law.maximum_candidates == 0U ||
      law.maximum_candidates > kMaximumCandidatesV1 ||
      law.minimum_accessibility_permille > 1000U || law.maximum_work_units == 0U ||
      law.maximum_total_resource_yield_permille == 0U ||
      law.require_resource_path > 1U || law.require_accessibility_cues > 1U ||
      law.reserved != 0U)
    return GeochemistryStatusV1::InvalidLaw;
  for (std::uint8_t value = kMinimumDimension; value <= kMaximumDimension;
       ++value) {
    const auto mask = law.phase_mask_by_dimension[value - kMinimumDimension];
    if ((mask & ~kKnownPhaseMask) != 0U || mask == 0U ||
        (mask & ~law.allowed_phase_mask) != 0U)
      return GeochemistryStatusV1::InvalidLaw;
  }
  return GeochemistryStatusV1::Ready;
}

GeochemistryStatusV1 validate_environment_v1(
    const EnvironmentV1 &environment) noexcept {
  if (environment.environment_identity == 0U || environment.solvent_identity == 0U ||
      !valid_solvent(environment.solvent_class) || environment.reserved0 != 0U ||
      environment.reserved1 != 0U ||
      environment.temperature_mk > kMaximumEnvironmentComponent ||
      environment.pressure_milli_atm > kMaximumEnvironmentComponent ||
      environment.radiation_milli > kMaximumEnvironmentComponent ||
      environment.energy_milli > kMaximumEnvironmentComponent)
    return GeochemistryStatusV1::InvalidEnvironment;
  return GeochemistryStatusV1::Ready;
}

GeochemistryStatusV1 validate_packet_v1(
    const GeochemistryCandidatePacketV1 &packet,
    const GeochemistryLawV1 &law) noexcept {
  if (packet.version != kSchemaVersionV1 ||
      packet.dimension < kMinimumDimension || packet.dimension > kMaximumDimension ||
      packet.candidate_count == 0U || packet.candidate_count > law.maximum_candidates ||
      packet.candidate_count > kMaximumCandidatesV1 || packet.reserved != 0U ||
      packet.dense_reaction_pair_evaluations != 0U || packet.work_units > law.maximum_work_units ||
      packet.provenance.generator_identity != kGeneratorIdentityV1 ||
      packet.provenance.generator_version != kGeneratorVersionV1 ||
      packet.provenance.schema_version != kSchemaVersionV1 ||
      packet.provenance.key.dimension != packet.dimension ||
      packet.provenance.environment_digest == 0U ||
      packet.provenance.registry_admission_receipt == 0U ||
      packet.provenance.material_law_head == 0U ||
      packet.provenance.seed_diversity_digest == 0U ||
      packet.provenance.key.version != kSchemaVersionV1 ||
      packet.provenance.key.world_seed == 0U ||
      packet.provenance.key.domain_key == 0U ||
      packet.provenance.key.world_identity == 0U ||
      packet.provenance.key.chunk_identity == 0U ||
      packet.provenance.key.active_axis_mask !=
          active_axis_mask(packet.dimension) ||
      packet.provenance.key.registry_digest == 0U ||
      packet.provenance.key.history_digest == 0U ||
      packet.provenance.key.law_identity == 0U ||
      packet.provenance.key.law_generation == 0U ||
      packet.provenance.provenance_digest !=
          compute_generation_provenance_digest_v1(packet.provenance))
    return GeochemistryStatusV1::CandidateInvariantViolation;
  std::uint16_t accessible = 0U;
  std::uint16_t solvable = 0U;
  std::uint16_t resources = 0U;
  std::uint64_t mass = 0U;
  std::uint64_t charge = 0U;
  std::uint32_t atoms = 0U;
  std::uint32_t resource_budget = 0U;
  std::uint64_t previous_identity = 0U;
  for (std::size_t index = 0; index < packet.candidate_count; ++index) {
    const auto &candidate = packet.candidates[index];
    if (candidate.identity == 0U || candidate.source_identity == 0U ||
        candidate.material_identity == 0U || candidate.provenance_receipt == 0U ||
        !valid_source_kind(candidate.source_kind) || !valid_phase(candidate.phase) ||
        candidate.term_count == 0U || candidate.term_count > kMaximumCompositionTermsV1 ||
        candidate.hazard_severity > 3U ||
        (candidate.resource_mask & ~kKnownResourceMask) != 0U ||
        (candidate.hazard_mask & ~kKnownHazardMask) != 0U ||
        (candidate.industry_mask & ~kKnownIndustryMask) != 0U ||
        (candidate.accessibility_cue_mask & ~kKnownAccessibilityCues) != 0U ||
        candidate.mass_nano_u == 0U || candidate.stoichiometric_atom_count == 0U ||
        candidate.resource_yield_permille > 1000U ||
        candidate.accessibility_permille > 1000U ||
        candidate.solvability_permille > 1000U || candidate.rank_score_permille > 1000U ||
        (candidate.resource_mask == ResourceNoneV1 &&
         candidate.resource_yield_permille != 0U) ||
        (candidate.hazard_severity != hazard_severity(candidate.hazard_mask)) ||
        (law.require_accessibility_cues != 0U &&
         candidate.accessibility_cue_mask == 0U) ||
        candidate.reserved != 0U ||
        (index != 0U && !better_candidate(packet.candidates[index - 1U], candidate)))
      return GeochemistryStatusV1::CandidateInvariantViolation;
    const auto expected_phase_mask =
        law.phase_mask_by_dimension[packet.dimension - kMinimumDimension];
    if ((expected_phase_mask & phase_bit_v1(candidate.phase)) == 0U)
      return GeochemistryStatusV1::InvalidPhase;
    if (!inactive_zero(candidate.terms, candidate.term_count))
      return GeochemistryStatusV1::CandidateInvariantViolation;
    for (std::size_t term = 0; term < candidate.term_count; ++term) {
      if (candidate.terms[term].element_identity == 0U ||
          candidate.terms[term].atom_count == 0U ||
          (term != 0U && candidate.terms[term - 1U].element_identity >=
                              candidate.terms[term].element_identity))
        return GeochemistryStatusV1::CandidateInvariantViolation;
    }
    if (candidate.identity == previous_identity)
      return GeochemistryStatusV1::CandidateInvariantViolation;
    for (std::size_t prior = 0; prior < index; ++prior)
      if (packet.candidates[prior].identity == candidate.identity)
        return GeochemistryStatusV1::CandidateInvariantViolation;
    previous_identity = candidate.identity;
    if (!checked_add_u64(mass, candidate.mass_nano_u, mass) ||
        !checked_add_u64(charge,
                         static_cast<std::uint64_t>(absolute_i64(
                             candidate.net_charge_milli_electrons)),
                         charge) ||
        atoms > std::numeric_limits<std::uint32_t>::max() -
                    candidate.stoichiometric_atom_count ||
        resource_budget > std::numeric_limits<std::uint32_t>::max() -
                              candidate.resource_yield_permille)
      return GeochemistryStatusV1::ArithmeticOverflow;
    atoms += candidate.stoichiometric_atom_count;
    resource_budget += candidate.resource_yield_permille;
    if (candidate.accessibility_permille >= law.minimum_accessibility_permille)
      ++accessible;
    if (candidate.solvability_permille >= law.minimum_accessibility_permille)
      ++solvable;
    if (candidate.resource_mask != ResourceNoneV1) ++resources;
  }
  if (!inactive_zero(packet.candidates, packet.candidate_count) ||
      mass > law.maximum_mass_nano_u ||
      charge > law.maximum_absolute_charge_milli_electrons ||
      atoms > law.maximum_stoichiometric_atoms ||
      resource_budget > law.maximum_total_resource_yield_permille ||
      packet.accessible_candidate_count != accessible ||
      packet.solvable_candidate_count != solvable ||
      packet.resource_candidate_count != resources ||
      packet.mass_budget_used_nano_u != mass ||
      packet.absolute_charge_budget_used_milli_electrons != charge ||
      packet.stoichiometry_budget_used_atoms != atoms ||
      packet.resource_budget_used_permille != resource_budget ||
      packet.aggregate_accessibility_permille > 1000U ||
      packet.aggregate_solvability_permille > 1000U ||
      packet.packet_digest != compute_packet_digest_v1(packet))
    return GeochemistryStatusV1::NonCanonicalDigest;
  return GeochemistryStatusV1::Ready;
}

GeochemistryStatusV1 generate_candidates_v1(
    const GeochemistryGenerationRequestV1 &request,
    GeochemistryCandidatePacketV1 &output) noexcept {
  const auto key_status = validate_key(request);
  if (key_status != GeochemistryStatusV1::Ready) return key_status;
  const auto registry_status = validate_registry_v1(*request.registry);
  if (registry_status != GeochemistryStatusV1::Ready) return registry_status;
  const auto history_status = validate_history_v1(*request.history);
  if (history_status != GeochemistryStatusV1::Ready) return history_status;
  const auto environment_status = validate_environment_v1(*request.environment);
  if (environment_status != GeochemistryStatusV1::Ready) return environment_status;
  const auto law_status = validate_law_v1(*request.law, request.key.dimension);
  if (law_status != GeochemistryStatusV1::Ready) return law_status;
  if (cancelled(request.control)) return GeochemistryStatusV1::Cancelled;

  EffectiveEnvironment environment{};
  const auto effective_status =
      effective_environment(*request.environment, *request.history, environment);
  if (effective_status != GeochemistryStatusV1::Ready) return effective_status;

  GeochemistryCandidatePacketV1 packet{};
  packet.dimension = request.key.dimension;
  packet.active_element_count = request.registry->element_count;
  packet.active_material_count = request.registry->material_count;
  packet.active_reaction_count = request.registry->reaction_count;
  packet.sparse_element_visits = request.registry->element_count;
  packet.sparse_material_visits = request.registry->material_count;
  packet.sparse_reaction_visits = request.registry->reaction_count;
  packet.dense_reaction_pair_evaluations = 0U;
  packet.provenance.generator_identity = kGeneratorIdentityV1;
  packet.provenance.generator_version = kGeneratorVersionV1;
  packet.provenance.schema_version = kSchemaVersionV1;
  packet.provenance.key = request.key;
  packet.provenance.environment_digest =
      compute_environment_digest_v1(*request.environment);
  packet.provenance.history_head = request.history->history_head;
  packet.provenance.registry_admission_receipt =
      request.registry->registry_admission_receipt;
  packet.provenance.material_law_head = request.law->material_law_head;

  // Every source registry is visited once. Candidate selection is a bounded
  // score insertion; it never enumerates element pairs or material products.
  for (std::size_t index = 0; index < request.registry->element_count; ++index) {
    const auto work_status =
        advance_work(request.control, *request.law, 1U, packet.work_units);
    if (work_status != GeochemistryStatusV1::Ready) return work_status;
    const auto &element = request.registry->elements[index];
    const auto salt = derive(request.key.world_seed,
                             request.key.domain_key ^ kSeedDomain,
                             element.identity ^ packet.provenance.environment_digest);
    CompositionCandidateV1 candidate{};
    const auto candidate_status = build_element_candidate(
        request, environment, element, salt, candidate);
    if (candidate_status == GeochemistryStatusV1::InvalidPhase) continue;
    if (candidate_status != GeochemistryStatusV1::Ready) return candidate_status;
    insert_candidate(packet.candidates, packet.candidate_count, candidate,
                     request.law->maximum_candidates);
  }
  for (std::size_t index = 0; index < request.registry->material_count; ++index) {
    const auto work_status =
        advance_work(request.control, *request.law, 1U, packet.work_units);
    if (work_status != GeochemistryStatusV1::Ready) return work_status;
    const auto &material = request.registry->materials[index];
    const auto salt = derive(request.key.world_seed,
                             request.key.domain_key ^ kSeedDomain,
                             material.identity ^ packet.provenance.environment_digest);
    CompositionCandidateV1 candidate{};
    const auto candidate_status = build_material_candidate(
        request, environment, material, CandidateSourceKindV1::Material,
        material.identity, material.admission_receipt, salt, HazardNoneV1,
        IndustryNoneV1, candidate);
    if (candidate_status == GeochemistryStatusV1::InvalidPhase) continue;
    if (candidate_status != GeochemistryStatusV1::Ready) return candidate_status;
    insert_candidate(packet.candidates, packet.candidate_count, candidate,
                     request.law->maximum_candidates);
  }
  for (std::size_t index = 0; index < request.registry->reaction_count; ++index) {
    const auto work_status =
        advance_work(request.control, *request.law, 1U, packet.work_units);
    if (work_status != GeochemistryStatusV1::Ready) return work_status;
    const auto &reaction = request.registry->reactions[index];
    const auto &product = *find_material(*request.registry,
                                         reaction.product_material_identity);
    const auto reactant = find_material(*request.registry,
                                        reaction.reactant_material_identity);
    const auto catalyst = reaction.catalyst_element_identity == 0U
                              ? nullptr
                              : find_element(*request.registry,
                                             reaction.catalyst_element_identity);
    const auto temp = environment.temperature_mk;
    const auto redox = environment.redox_millivolts;
    const auto active =
        request.key.dimension >= reaction.minimum_dimension &&
        (reaction.solvent_mask &
         solvent_bit_v1(request.environment->solvent_class)) != 0U &&
        temp >= reaction.minimum_temperature_mk &&
        temp <= reaction.maximum_temperature_mk &&
        redox >= reaction.minimum_redox_millivolts &&
        redox <= reaction.maximum_redox_millivolts &&
        environment.energy_milli >= reaction.minimum_energy_milli &&
        environment.radiation_milli <= reaction.maximum_radiation_milli &&
        reactant != nullptr &&
        (catalyst == nullptr ||
         (catalyst->flags & ElementCatalyticV1) != 0U);
    if (!active) continue;
    const auto salt = derive(request.key.world_seed,
                             request.key.domain_key ^ kSeedDomain,
                             reaction.identity ^ packet.provenance.environment_digest);
    CompositionCandidateV1 candidate{};
    const auto candidate_status = build_material_candidate(
        request, environment, product, CandidateSourceKindV1::ReactionProduct,
        reaction.identity, reaction.admission_receipt, salt,
        reaction.output_hazard_mask, reaction.output_industry_mask, candidate);
    if (candidate_status == GeochemistryStatusV1::InvalidPhase) continue;
    if (candidate_status != GeochemistryStatusV1::Ready) return candidate_status;
    candidate.rank_score_permille = std::min<std::uint32_t>(
        1000U, candidate.rank_score_permille + reaction.activation_bias_permille);
    insert_candidate(packet.candidates, packet.candidate_count, candidate,
                     request.law->maximum_candidates);
  }
  if (cancelled(request.control)) return GeochemistryStatusV1::Cancelled;
  if (packet.candidate_count == 0U) return GeochemistryStatusV1::NoSolvableCandidate;

  // Apply aggregate budgets in ranked order. This is an admission-shaped
  // resource proof, not a truncating gameplay cap: skipped proposals can be
  // regenerated later with a larger law budget or a different resident set.
  GeochemistryCandidatePacketV1 selected = packet;
  selected.candidate_count = 0U;
  selected.candidates = {};
  for (std::size_t index = 0; index < packet.candidate_count; ++index) {
    const auto &candidate = packet.candidates[index];
    std::uint64_t next_mass = 0U;
    std::uint64_t next_charge = 0U;
    std::uint32_t next_atoms = 0U;
    std::uint32_t next_resource = 0U;
    if (!checked_add_u64(selected.mass_budget_used_nano_u,
                         candidate.mass_nano_u, next_mass) ||
        !checked_add_u64(selected.absolute_charge_budget_used_milli_electrons,
                         static_cast<std::uint64_t>(absolute_i64(
                             candidate.net_charge_milli_electrons)),
                         next_charge) ||
        selected.stoichiometry_budget_used_atoms >
            std::numeric_limits<std::uint32_t>::max() -
                candidate.stoichiometric_atom_count ||
        selected.resource_budget_used_permille >
            std::numeric_limits<std::uint32_t>::max() - candidate.resource_yield_permille)
      return GeochemistryStatusV1::ArithmeticOverflow;
    next_atoms = selected.stoichiometry_budget_used_atoms +
                 candidate.stoichiometric_atom_count;
    next_resource = selected.resource_budget_used_permille +
                    candidate.resource_yield_permille;
    if (next_mass > request.law->maximum_mass_nano_u ||
        next_charge > request.law->maximum_absolute_charge_milli_electrons ||
        next_atoms > request.law->maximum_stoichiometric_atoms ||
        next_resource > request.law->maximum_total_resource_yield_permille)
      continue;
    selected.candidates[selected.candidate_count] = candidate;
    ++selected.candidate_count;
    selected.mass_budget_used_nano_u = next_mass;
    selected.absolute_charge_budget_used_milli_electrons = next_charge;
    selected.stoichiometry_budget_used_atoms = next_atoms;
    selected.resource_budget_used_permille = next_resource;
  }
  if (selected.candidate_count == 0U)
    return GeochemistryStatusV1::NoSolvableCandidate;
  for (std::size_t index = 0; index < selected.candidate_count; ++index) {
    const auto &candidate = selected.candidates[index];
    if (candidate.accessibility_permille >= request.law->minimum_accessibility_permille)
      ++selected.accessible_candidate_count;
    if (candidate.solvability_permille >= request.law->minimum_accessibility_permille)
      ++selected.solvable_candidate_count;
    if (candidate.resource_mask != ResourceNoneV1) ++selected.resource_candidate_count;
    selected.aggregate_accessibility_permille = static_cast<std::uint16_t>(
        selected.aggregate_accessibility_permille + candidate.accessibility_permille /
                                                     selected.candidate_count);
    selected.aggregate_solvability_permille = static_cast<std::uint16_t>(
        selected.aggregate_solvability_permille + candidate.solvability_permille /
                                                     selected.candidate_count);
  }
  if ((request.law->require_resource_path != 0U &&
       selected.resource_candidate_count == 0U) ||
      (request.law->require_accessibility_cues != 0U &&
       selected.accessible_candidate_count == 0U) ||
      selected.solvable_candidate_count == 0U)
    return GeochemistryStatusV1::NoSolvableCandidate;
  selected.provenance.seed_diversity_digest = derive(
      request.key.world_seed, request.key.domain_key ^ kSeedDomain,
      selected.candidate_count ^ selected.mass_budget_used_nano_u ^
          selected.resource_budget_used_permille);
  if (selected.provenance.seed_diversity_digest == 0U)
    return GeochemistryStatusV1::ArithmeticOverflow;
  selected.provenance.provenance_digest =
      compute_generation_provenance_digest_v1(selected.provenance);
  selected.packet_digest = compute_packet_digest_v1(selected);
  const auto packet_status = validate_packet_v1(selected, *request.law);
  if (packet_status != GeochemistryStatusV1::Ready) return packet_status;
  if (cancelled(request.control)) return GeochemistryStatusV1::Cancelled;
  output = selected;
  return GeochemistryStatusV1::Ready;
}

} // namespace latticewake::universe::worldgen::geochemistry::v1
