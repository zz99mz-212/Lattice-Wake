#include "physics/matter/decay/runtime/v1/material_decay_runtime_v1.hpp"

#include <limits>
#include <memory>

namespace latticewake::physics::matter::decay::runtime::v1 {
namespace {

constexpr std::uint64_t kFnvOffsetV1 = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrimeV1 = UINT64_C(1099511628211);

struct EncoderV1 final {
  std::uint64_t digest = kFnvOffsetV1;
  std::uint32_t size = 0U;

  void byte(const std::uint8_t value) noexcept {
    digest ^= value;
    digest *= kFnvPrimeV1;
    ++size;
  }
  void u16(const std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(const std::uint32_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(const std::uint64_t value) noexcept {
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U)
      byte(static_cast<std::uint8_t>(value >> shift));
  }
  void i64(const std::int64_t value) noexcept {
    u64(static_cast<std::uint64_t>(value));
  }
};

template <std::size_t Count>
[[nodiscard]] bool zero_u64(const std::array<std::uint64_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

template <std::size_t Count>
[[nodiscard]] bool zero_u8(const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0U) return false;
  return true;
}

[[nodiscard]] bool digest_equal(const registry::DigestV1& left,
                                const registry::DigestV1& right) noexcept {
  for (std::size_t index = 0U; index < left.bytes.size(); ++index)
    if (left.bytes[index] != right.bytes[index]) return false;
  return true;
}

void encode_digest(EncoderV1& encoder, const registry::DigestV1& value) noexcept {
  for (const auto byte : value.bytes) encoder.byte(byte);
}

void encode_duration(EncoderV1& encoder, const decay::DurationV1& value) noexcept {
  encoder.u64(value.whole_seconds);
  encoder.u64(value.attoseconds);
}

void encode_decay_receipt(EncoderV1& encoder,
                          const decay::DecaySolverReceiptV1& value) noexcept {
  encoder.u32(value.solver_version);
  encoder.byte(static_cast<std::uint8_t>(value.solver_kind));
  encoder.byte(value.repeated_root_handled);
  encoder.byte(value.reconciliation_required);
  encoder.u32(value.reachable_isotope_count);
  encoder.u64(value.work_units);
  encoder.u64(value.error_bound_units);
  encoder.u64(value.tolerance_units);
  encoder.u64(value.receipt_digest);
}

void encode_identity(EncoderV1& encoder, const MaterialIdentityPinV1& value) noexcept {
  encoder.u64(value.registry_id);
  encoder.u64(value.registry_generation);
  encoder.u64(value.registry_digest);
  encoder.u64(value.material_id);
  encoder.u64(value.material_review_receipt_id);
  encode_digest(encoder, value.material_source_digest);
  encoder.u64(value.source_registry_isotope_id);
  encoder.u64(value.property_id);
  encoder.u32(value.property_version);
  encoder.u32(value.property_value_unit_id);
  encoder.u64(value.property_model_id);
  encoder.u64(value.property_review_receipt_id);
  encode_digest(encoder, value.property_source_digest);
}

void encode_receipt_body(EncoderV1& encoder, const RuntimeReceiptV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u64(value.registry_id);
  encoder.u64(value.registry_generation);
  encoder.u64(value.registry_digest);
  encoder.u64(value.material_id);
  encoder.u64(value.catalog_digest);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.law_id);
  encoder.u64(value.law_generation);
  encoder.u64(value.tick_start);
  encoder.u64(value.tick_end);
  encoder.u64(value.time_receipt_id);
  encoder.u64(value.time_receipt_digest);
  encode_duration(encoder, value.proper_time_delta);
  encoder.u64(value.composition_before_digest);
  encoder.u64(value.composition_after_digest);
  encoder.u64(value.decayed_population_units);
  encoder.u64(value.emitted_energy_before_nev);
  encoder.u64(value.emitted_energy_after_nev);
  encoder.u64(value.emitted_energy_delta_nev);
  encoder.i64(value.emitted_charge_before_units);
  encoder.i64(value.emitted_charge_after_units);
  encoder.i64(value.emitted_charge_delta_units);
  encoder.u64(value.emitted_nucleon_before_units);
  encoder.u64(value.emitted_nucleon_after_units);
  encoder.u64(value.emitted_nucleon_delta_units);
  encode_decay_receipt(encoder, value.decay_receipt);
}

void encode_state_body(EncoderV1& encoder, const RuntimeStateV1& value) noexcept {
  encoder.u32(value.contract_version);
  encode_identity(encoder, value.identity);
  encoder.u64(value.catalog_digest);
  encoder.u16(value.isotope_binding_count);
  for (std::size_t index = 0U; index < value.isotope_binding_count; ++index) {
    encoder.u32(value.isotope_bindings[index].decay_isotope_id);
    encoder.u64(value.isotope_bindings[index].registry_isotope_id);
  }
  // Population has its own canonical digest and is independently validated
  // before this state is accepted.  Hashing its canonical identity avoids a
  // second giant layout-sensitive encoder in this binding.
  encoder.u32(value.population.canonical_size);
  encoder.u64(value.population.canonical_digest);
  encoder.u64(value.composition.material_id);
  encoder.u64(value.composition.isotope_population_digest);
  encoder.u16(value.composition.isotope_count);
  encoder.u64(value.energy.declared_energy_budget_nev);
  encoder.u64(value.energy.emitted_energy_nev);
  encoder.i64(value.energy.emitted_charge_units);
  encoder.u64(value.energy.emitted_nucleon_units);
  encoder.u64(value.products.isotope_population_digest);
  encoder.u64(value.products.last_decayed_population_units);
  encoder.u16(value.products.product_isotope_count);
  encoder.u64(value.consequence.material_id);
  encoder.u64(value.consequence.property_id);
  encoder.u64(value.consequence.property_model_id);
  encoder.u64(value.consequence.composition_before_digest);
  encoder.u64(value.consequence.composition_after_digest);
  encoder.byte(value.consequence.recomputation_required);
  encoder.byte(value.has_last_receipt);
  if (value.has_last_receipt != 0U) {
    encoder.u32(value.last_receipt.canonical_size);
    encoder.u64(value.last_receipt.canonical_digest);
  }
}

[[nodiscard]] const registry::MaterialRecordV1* find_material(
    const registry::MatterRegistryV1& value, const std::uint64_t material_id) noexcept {
  for (std::size_t index = 0U; index < value.material_count; ++index)
    if (value.materials[index].material_id == material_id) return &value.materials[index];
  return nullptr;
}

[[nodiscard]] const registry::IsotopeRecordV1* find_registry_isotope(
    const registry::MatterRegistryV1& value, const std::uint64_t isotope_id) noexcept {
  for (std::size_t index = 0U; index < value.isotope_count; ++index)
    if (value.isotopes[index].isotope_id == isotope_id) return &value.isotopes[index];
  return nullptr;
}

[[nodiscard]] const registry::PropertyReferenceV1* find_material_property(
    const registry::MaterialRecordV1& material, const std::uint64_t property_id) noexcept {
  for (std::size_t index = 0U; index < material.property_count; ++index)
    if (material.properties[index].property_id == property_id) return &material.properties[index];
  return nullptr;
}

[[nodiscard]] bool is_material_component(
    const registry::MaterialRecordV1& material,
    const registry::IsotopeRecordV1& isotope) noexcept {
  for (std::size_t index = 0U; index < material.composition_count; ++index) {
    const auto& component = material.composition[index];
    if (component.kind == registry::CompositionKindV1::Isotope &&
        component.species_id == isotope.isotope_id &&
        component.atomic_number == isotope.atomic_number &&
        component.isotope_mass_number == isotope.mass_number)
      return true;
  }
  return false;
}

[[nodiscard]] bool valid_receipt(const RuntimeReceiptV1& receipt) noexcept {
  return receipt.contract_version == kMaterialDecayRuntimeContractVersionV1 &&
         receipt.canonical_size == canonical_receipt_size_v1(receipt) &&
         receipt.canonical_digest == canonical_receipt_digest_v1(receipt) &&
         zero_u64(receipt.reserved);
}

[[nodiscard]] bool subtract_i64(const std::int64_t left, const std::int64_t right,
                                std::int64_t& output) noexcept {
  if ((right > 0 && left < std::numeric_limits<std::int64_t>::min() + right) ||
      (right < 0 && left > std::numeric_limits<std::int64_t>::max() + right))
    return false;
  output = left - right;
  return true;
}

[[nodiscard]] bool add_i64(const std::int64_t left, const std::int64_t right,
                           std::int64_t& output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
    return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool add_u64(const std::uint64_t left, const std::uint64_t right,
                           std::uint64_t& output) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] RuntimeStatusV1 validate_identity_and_bindings(
    const registry::MatterRegistryV1& registry_value,
    const decay::IsotopeCatalogV1& catalog, const RuntimeStateV1& state) noexcept {
  const auto& identity = state.identity;
  if (identity.registry_id != registry_value.registry_id ||
      identity.registry_generation != registry_value.generation ||
      identity.registry_digest != registry_value.canonical_digest ||
      identity.material_id == 0U || identity.material_review_receipt_id == 0U ||
      identity.source_registry_isotope_id == 0U ||
      identity.property_id == 0U || identity.property_version == 0U ||
      identity.property_value_unit_id == 0U || identity.property_model_id == 0U ||
      identity.property_review_receipt_id == 0U || !zero_u64(identity.reserved))
    return RuntimeStatusV1::IdentityPinMismatch;
  const auto* material = find_material(registry_value, identity.material_id);
  if (material == nullptr || material->review_receipt_id != identity.material_review_receipt_id ||
      !digest_equal(material->source_digest, identity.material_source_digest))
    return RuntimeStatusV1::IdentityPinMismatch;
  if (material->kind != registry::MaterialKindV1::Isotopic)
    return RuntimeStatusV1::MaterialNotIsotopic;
  const auto* property = find_material_property(*material, identity.property_id);
  if (property == nullptr || property->version != identity.property_version ||
      property->value_unit_id != identity.property_value_unit_id ||
      property->model_id != identity.property_model_id ||
      property->review_receipt_id != identity.property_review_receipt_id ||
      !digest_equal(property->source_digest, identity.property_source_digest))
    return RuntimeStatusV1::PropertyWitnessInvalid;
  if (state.catalog_digest != catalog.canonical_digest ||
      state.isotope_binding_count == 0U ||
      state.isotope_binding_count != catalog.record_count ||
      state.isotope_binding_count > kMaximumRuntimeIsotopeBindingsV1)
    return RuntimeStatusV1::IsotopeBindingInvalid;
  for (std::size_t index = 0U; index < state.isotope_binding_count; ++index) {
    const auto& binding = state.isotope_bindings[index];
    if (binding.decay_isotope_id != catalog.records[index].isotope_id ||
        binding.registry_isotope_id == 0U || binding.reserved0 != 0U ||
        (index != 0U && state.isotope_bindings[index - 1U].decay_isotope_id >=
                           binding.decay_isotope_id))
      return RuntimeStatusV1::IsotopeBindingInvalid;
    const auto* isotope = find_registry_isotope(registry_value, binding.registry_isotope_id);
    if (isotope == nullptr || isotope->atomic_number != catalog.records[index].atomic_number ||
        isotope->mass_number != catalog.records[index].nucleon_number)
      return RuntimeStatusV1::IsotopeBindingInvalid;
    if (catalog.records[index].stability == decay::IsotopeStabilityStatusV1::Stable &&
        isotope->stable == 0U)
      return RuntimeStatusV1::IsotopeBindingInvalid;
    // Registry v1 only has a stable flag.  An unresolved decay record may be
    // mapped only to a non-stable registry record; it is never silently
    // promoted to stable by this binding.
    if (catalog.records[index].stability == decay::IsotopeStabilityStatusV1::Unknown &&
        isotope->stable != 0U)
      return RuntimeStatusV1::IsotopeBindingInvalid;
  }
  for (std::size_t index = state.isotope_binding_count;
       index < state.isotope_bindings.size(); ++index)
    if (state.isotope_bindings[index].decay_isotope_id != 0U ||
        state.isotope_bindings[index].reserved0 != 0U ||
        state.isotope_bindings[index].registry_isotope_id != 0U)
      return RuntimeStatusV1::IsotopeBindingInvalid;
  const auto* source_isotope =
      find_registry_isotope(registry_value, identity.source_registry_isotope_id);
  if (source_isotope == nullptr || !is_material_component(*material, *source_isotope))
    return RuntimeStatusV1::CompositionMismatch;
  bool source_is_bound = false;
  for (std::size_t index = 0U; index < state.isotope_binding_count; ++index)
    if (state.isotope_bindings[index].registry_isotope_id ==
        identity.source_registry_isotope_id)
      source_is_bound = true;
  if (!source_is_bound) return RuntimeStatusV1::CompositionMismatch;
  return RuntimeStatusV1::Ready;
}

}  // namespace

std::uint32_t canonical_receipt_size_v1(const RuntimeReceiptV1& receipt) noexcept {
  EncoderV1 encoder{};
  encode_receipt_body(encoder, receipt);
  return encoder.size;
}

std::uint64_t canonical_receipt_digest_v1(const RuntimeReceiptV1& receipt) noexcept {
  EncoderV1 encoder{};
  encode_receipt_body(encoder, receipt);
  return encoder.digest;
}

void seal_receipt_v1(RuntimeReceiptV1& receipt) noexcept {
  receipt.canonical_size = canonical_receipt_size_v1(receipt);
  receipt.canonical_digest = canonical_receipt_digest_v1(receipt);
}

std::uint64_t composition_digest_v1(const decay::PopulationStateV1& population) noexcept {
  EncoderV1 encoder{};
  encoder.u16(population.entry_count);
  for (std::size_t index = 0U; index < population.entry_count; ++index) {
    encoder.u32(population.entries[index].isotope_id);
    encoder.u64(population.entries[index].population_units);
  }
  return encoder.digest;
}

std::uint32_t canonical_runtime_state_size_v1(const RuntimeStateV1& state) noexcept {
  EncoderV1 encoder{};
  encode_state_body(encoder, state);
  return encoder.size;
}

std::uint64_t canonical_runtime_state_digest_v1(const RuntimeStateV1& state) noexcept {
  EncoderV1 encoder{};
  encode_state_body(encoder, state);
  return encoder.digest;
}

void seal_runtime_state_v1(RuntimeStateV1& state) noexcept {
  state.canonical_size = canonical_runtime_state_size_v1(state);
  state.canonical_digest = canonical_runtime_state_digest_v1(state);
}

RuntimeStatusV1 validate_runtime_state_v1(const registry::MatterRegistryV1& registry_value,
                                          const decay::IsotopeCatalogV1& catalog,
                                          const RuntimeStateV1& state) noexcept {
  if (registry::validate_registry_structure_v1(registry_value) !=
      registry::MatterRegistryStatusV1::ProposalOnly)
    return RuntimeStatusV1::RegistryNotProposalValid;
  if (decay::validate_catalog(catalog) != decay::DecayStatusV1::Ready)
    return RuntimeStatusV1::CatalogInvalid;
  if (state.contract_version != kMaterialDecayRuntimeContractVersionV1 ||
      state.reserved0 != 0U || !zero_u8(state.reserved1) || !zero_u64(state.reserved2) ||
      state.canonical_size != canonical_runtime_state_size_v1(state) ||
      state.canonical_digest != canonical_runtime_state_digest_v1(state))
    return RuntimeStatusV1::StateInvalid;
  if (decay::validate_population(catalog, state.population) != decay::DecayStatusV1::Ready)
    return RuntimeStatusV1::StateInvalid;
  const auto identity_status = validate_identity_and_bindings(registry_value, catalog, state);
  if (identity_status != RuntimeStatusV1::Ready) return identity_status;
  const std::uint64_t composition_digest = composition_digest_v1(state.population);
  if (state.composition.material_id != state.identity.material_id ||
      state.composition.isotope_population_digest != composition_digest ||
      state.composition.isotope_count != state.population.entry_count ||
      state.composition.reserved0 != 0U || !zero_u64(state.composition.reserved) ||
      state.energy.declared_energy_budget_nev != state.population.declared_energy_budget_nev ||
      state.energy.emitted_energy_nev != state.population.emitted_energy_nev ||
      state.energy.emitted_charge_units != state.population.emitted_charge_units ||
      state.energy.emitted_nucleon_units != state.population.emitted_nucleon_units ||
      !zero_u64(state.energy.reserved) ||
      state.products.isotope_population_digest != composition_digest ||
      state.products.product_isotope_count != state.population.entry_count ||
      state.products.reserved0 != 0U || !zero_u64(state.products.reserved) ||
      state.consequence.material_id != state.identity.material_id ||
      state.consequence.property_id != state.identity.property_id ||
      state.consequence.property_model_id != state.identity.property_model_id ||
      state.consequence.composition_after_digest != composition_digest ||
      state.consequence.recomputation_required > 1U ||
      !zero_u8(state.consequence.reserved))
    return RuntimeStatusV1::StateInvalid;
  if (state.consequence.recomputation_required == 0U &&
      state.consequence.composition_before_digest != composition_digest)
    return RuntimeStatusV1::PropertyWitnessInvalid;
  if (state.has_last_receipt > 1U) return RuntimeStatusV1::StateInvalid;
  if (state.has_last_receipt != 0U) {
    std::uint64_t expected_energy_after = 0U;
    std::uint64_t expected_nucleon_after = 0U;
    std::int64_t expected_charge_after = 0;
    const bool ledger_deltas_valid =
        add_u64(state.last_receipt.emitted_energy_before_nev,
                state.last_receipt.emitted_energy_delta_nev,
                expected_energy_after) &&
        add_i64(state.last_receipt.emitted_charge_before_units,
                state.last_receipt.emitted_charge_delta_units,
                expected_charge_after) &&
        add_u64(state.last_receipt.emitted_nucleon_before_units,
                state.last_receipt.emitted_nucleon_delta_units,
                expected_nucleon_after);
    if (!valid_receipt(state.last_receipt) ||
        state.last_receipt.registry_id != state.identity.registry_id ||
        state.last_receipt.registry_generation != state.identity.registry_generation ||
        state.last_receipt.registry_digest != state.identity.registry_digest ||
        state.last_receipt.material_id != state.identity.material_id ||
        state.last_receipt.catalog_digest != state.catalog_digest ||
        state.last_receipt.universe_id != state.population.universe_id ||
        state.last_receipt.world_id != state.population.world_id ||
        state.last_receipt.law_id != state.population.law_id ||
        state.last_receipt.law_generation != state.population.law_generation ||
        state.last_receipt.tick_end != state.population.universe_tick ||
        state.last_receipt.composition_before_digest !=
            state.consequence.composition_before_digest ||
        state.last_receipt.composition_after_digest != composition_digest ||
        state.last_receipt.composition_after_digest !=
            state.consequence.composition_after_digest ||
        state.consequence.recomputation_required != static_cast<std::uint8_t>(
            state.last_receipt.composition_before_digest != composition_digest) ||
        state.last_receipt.decay_receipt != state.population.solver_receipt ||
        state.products.last_decayed_population_units !=
            state.last_receipt.decayed_population_units ||
        !ledger_deltas_valid ||
        state.last_receipt.emitted_energy_after_nev != expected_energy_after ||
        state.last_receipt.emitted_charge_after_units != expected_charge_after ||
        state.last_receipt.emitted_nucleon_after_units != expected_nucleon_after ||
        state.last_receipt.emitted_energy_after_nev != state.energy.emitted_energy_nev ||
        state.last_receipt.emitted_charge_after_units != state.energy.emitted_charge_units ||
        state.last_receipt.emitted_nucleon_after_units != state.energy.emitted_nucleon_units)
      return RuntimeStatusV1::StateInvalid;
  } else if (!(state.last_receipt == RuntimeReceiptV1{})) {
    return RuntimeStatusV1::StateInvalid;
  } else if (state.products.last_decayed_population_units != 0U ||
             state.consequence.recomputation_required != 0U) {
    return RuntimeStatusV1::StateInvalid;
  }
  return RuntimeStatusV1::Ready;
}

RuntimeAdvanceResultV1 advance_material_decay_v1(
    const registry::MatterRegistryV1& registry_value,
    const decay::IsotopeCatalogV1& catalog, const RuntimeStateV1& input,
    const decay::CanonicalTimeIntervalV1& interval,
    const RuntimeAdvanceOptionsV1& options, const RuntimeScratchV1 scratch,
    RuntimeStateV1& output) noexcept {
  RuntimeAdvanceResultV1 result{};
  if (options.mode != RuntimeModeV1::ProposalOnly && options.mode != RuntimeModeV1::Production) {
    result.status = RuntimeStatusV1::InvalidMode;
    return result;
  }
  if (!zero_u8(options.reserved) || !zero_u8(options.receipt_reserved) ||
      options.require_exact_receipt > 1U) {
    result.status = RuntimeStatusV1::StateInvalid;
    return result;
  }
  if (options.mode == RuntimeModeV1::Production) {
    result.status = RuntimeStatusV1::TrustedDataPackAdmissionRequired;
    return result;
  }
  if (scratch.candidate == nullptr || scratch.candidate_bytes != sizeof(RuntimeStateV1) ||
      scratch.reserved0 != 0U || scratch.candidate == std::addressof(input) ||
      scratch.candidate == std::addressof(output)) {
    result.status = RuntimeStatusV1::ScratchInvalid;
    return result;
  }
  const auto input_status = validate_runtime_state_v1(registry_value, catalog, input);
  if (input_status != RuntimeStatusV1::Ready) {
    result.status = input_status;
    return result;
  }
  if (options.require_exact_receipt != 0U && !valid_receipt(options.expected_receipt)) {
    result.status = RuntimeStatusV1::ReceiptMismatch;
    return result;
  }

  *scratch.candidate = input;
  const auto decay_result = decay::advance_decay(catalog, input.population, interval,
                                                   options.decay_options,
                                                   scratch.candidate->population);
  result.decay_status = decay_result.status;
  if (decay_result.status != decay::DecayStatusV1::Ready) {
    result.status = decay_result.status == decay::DecayStatusV1::Cancelled
                        ? RuntimeStatusV1::Cancelled
                        : RuntimeStatusV1::DecayFailed;
    return result;
  }

  const std::uint64_t before_digest = composition_digest_v1(input.population);
  const std::uint64_t after_digest = composition_digest_v1(scratch.candidate->population);
  if (scratch.candidate->population.emitted_energy_nev < input.population.emitted_energy_nev ||
      scratch.candidate->population.emitted_nucleon_units <
          input.population.emitted_nucleon_units) {
    result.status = RuntimeStatusV1::ArithmeticOverflow;
    return result;
  }
  std::int64_t charge_delta = 0;
  if (!subtract_i64(scratch.candidate->population.emitted_charge_units,
                    input.population.emitted_charge_units, charge_delta)) {
    result.status = RuntimeStatusV1::ArithmeticOverflow;
    return result;
  }
  scratch.candidate->composition = {.material_id = input.identity.material_id,
                                    .isotope_population_digest = after_digest,
                                    .isotope_count = scratch.candidate->population.entry_count};
  scratch.candidate->energy = {
      .declared_energy_budget_nev = scratch.candidate->population.declared_energy_budget_nev,
      .emitted_energy_nev = scratch.candidate->population.emitted_energy_nev,
      .emitted_charge_units = scratch.candidate->population.emitted_charge_units,
      .emitted_nucleon_units = scratch.candidate->population.emitted_nucleon_units};
  scratch.candidate->products = {.isotope_population_digest = after_digest,
                                  .last_decayed_population_units =
                                      decay_result.decayed_population_units,
                                  .product_isotope_count =
                                      scratch.candidate->population.entry_count};
  scratch.candidate->consequence = {
      .material_id = input.identity.material_id,
      .property_id = input.identity.property_id,
      .property_model_id = input.identity.property_model_id,
      .composition_before_digest = before_digest,
      .composition_after_digest = after_digest,
      .recomputation_required = static_cast<std::uint8_t>(before_digest != after_digest)};
  RuntimeReceiptV1 receipt{};
  receipt.registry_id = input.identity.registry_id;
  receipt.registry_generation = input.identity.registry_generation;
  receipt.registry_digest = input.identity.registry_digest;
  receipt.material_id = input.identity.material_id;
  receipt.catalog_digest = catalog.canonical_digest;
  receipt.universe_id = interval.universe_id;
  receipt.world_id = interval.world_id;
  receipt.law_id = interval.law_id;
  receipt.law_generation = interval.law_generation;
  receipt.tick_start = interval.universe_tick_start;
  receipt.tick_end = interval.universe_tick_end;
  receipt.time_receipt_id = interval.time_receipt_id;
  receipt.time_receipt_digest = interval.time_receipt_digest;
  receipt.proper_time_delta = interval.proper_time_delta;
  receipt.composition_before_digest = before_digest;
  receipt.composition_after_digest = after_digest;
  receipt.decayed_population_units = decay_result.decayed_population_units;
  receipt.emitted_energy_before_nev = input.population.emitted_energy_nev;
  receipt.emitted_energy_after_nev = scratch.candidate->population.emitted_energy_nev;
  receipt.emitted_energy_delta_nev = scratch.candidate->population.emitted_energy_nev -
                                     input.population.emitted_energy_nev;
  receipt.emitted_charge_before_units = input.population.emitted_charge_units;
  receipt.emitted_charge_after_units = scratch.candidate->population.emitted_charge_units;
  receipt.emitted_charge_delta_units = charge_delta;
  receipt.emitted_nucleon_before_units = input.population.emitted_nucleon_units;
  receipt.emitted_nucleon_after_units = scratch.candidate->population.emitted_nucleon_units;
  receipt.emitted_nucleon_delta_units = scratch.candidate->population.emitted_nucleon_units -
                                         input.population.emitted_nucleon_units;
  receipt.decay_receipt = decay_result.solver_receipt;
  seal_receipt_v1(receipt);
  if (options.require_exact_receipt != 0U && receipt != options.expected_receipt) {
    result.status = RuntimeStatusV1::ReceiptMismatch;
    return result;
  }
  scratch.candidate->last_receipt = receipt;
  scratch.candidate->has_last_receipt = 1U;
  seal_runtime_state_v1(*scratch.candidate);
  if (validate_runtime_state_v1(registry_value, catalog, *scratch.candidate) !=
      RuntimeStatusV1::Ready) {
    result.status = RuntimeStatusV1::StateInvalid;
    return result;
  }
  output = *scratch.candidate;
  result.status = RuntimeStatusV1::Ready;
  result.output_digest = output.canonical_digest;
  result.receipt = receipt;
  return result;
}

}  // namespace latticewake::physics::matter::decay::runtime::v1
