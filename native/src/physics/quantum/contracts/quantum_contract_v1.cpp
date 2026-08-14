#include "physics/quantum/contracts/quantum_contract_v1.hpp"

#include <limits>

namespace latticewake::physics::quantum {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  std::uint32_t size = 0;

  void byte(std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrime;
    ++size;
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
};

template <std::size_t N>
[[nodiscard]] bool all_zero(const std::array<std::uint8_t, N> &values) noexcept {
  for (const auto value : values)
    if (value != 0) return false;
  return true;
}

template <std::size_t N>
[[nodiscard]] bool all_zero(const std::array<std::uint64_t, N> &values) noexcept {
  for (const auto value : values)
    if (value != 0) return false;
  return true;
}

[[nodiscard]] bool valid_tier(QuantumTier tier) noexcept {
  return static_cast<std::uint8_t>(tier) <=
         static_cast<std::uint8_t>(QuantumTier::Q5ScopedQuantumField);
}

[[nodiscard]] bool valid_applicability(Applicability value) noexcept {
  return static_cast<std::uint8_t>(value) <=
         static_cast<std::uint8_t>(Applicability::Unsupported);
}

[[nodiscard]] bool valid_normalization_rule(NormalizationRule rule) noexcept {
  return rule == NormalizationRule::Exact ||
         rule == NormalizationRule::AbsoluteTolerance;
}

[[nodiscard]] bool empty_unit(const UnitDefinitionV1 &unit) noexcept {
  if (unit.unit_id != 0 || unit.version != 0 || unit.source_receipt_id != 0 ||
      unit.scale_numerator != 0 || unit.scale_denominator != 0 ||
      unit.reserved0 != 0)
    return false;
  for (const auto exponent : unit.si_exponents)
    if (exponent != 0) return false;
  return true;
}

[[nodiscard]] bool empty_budget(const ModelBudgetV1 &budget) noexcept {
  return budget.basis_dimension_cap == 0 && budget.sparse_entry_cap == 0 &&
         budget.retained_bytes_cap == 0 && budget.scratch_bytes_cap == 0 &&
         budget.work_units_cap == 0;
}

[[nodiscard]] bool empty_model(const QuantumModelDefinitionV1 &model) noexcept {
  if (model.model_id != 0 || model.model_version != 0 ||
      model.law_generation_head != 0 || model.source_receipt_id != 0 ||
      model.oracle_receipt_id != 0 || model.primary_unit_id != 0 ||
      model.fallback_model_id != 0 || model.normalization_tolerance_nano != 0 ||
      !empty_budget(model.budget) || !all_zero(model.reserved))
    return false;
  // Default enum values and applicability are zero-valued and canonical.
  if (model.tier != QuantumTier::Q0ClassicalFallback ||
      model.normalization_rule != NormalizationRule::Exact)
    return false;
  for (const auto value : model.applicability)
    if (value != Applicability::Active) return false;
  return true;
}

[[nodiscard]] bool
empty_observable(const ObservableDefinitionV1 &observable) noexcept {
  return observable.observable_id == 0 && observable.observable_version == 0 &&
         observable.model_id == 0 && observable.unit_id == 0 &&
         observable.law_generation_head == 0 && observable.hermitian == 0 &&
         all_zero(observable.reserved);
}

[[nodiscard]] bool empty_outcome(const ProjectiveOutcomeV1 &outcome) noexcept {
  return outcome.outcome_id == 0 && outcome.reserved0 == 0 &&
         outcome.basis_mask == 0;
}

[[nodiscard]] bool
empty_instrument(const ProjectiveInstrumentV1 &instrument) noexcept {
  if (instrument.instrument_id != 0 || instrument.instrument_version != 0 ||
      instrument.model_id != 0 || instrument.observable_id != 0 ||
      instrument.law_generation_head != 0 || instrument.basis_dimension != 0 ||
      instrument.outcome_count != 0 || instrument.reserved0 != 0)
    return false;
  for (const auto &outcome : instrument.outcomes)
    if (!empty_outcome(outcome)) return false;
  return true;
}

[[nodiscard]] const UnitDefinitionV1 *
find_unit(const QuantumLawManifestV1 &manifest, std::uint32_t id) noexcept {
  for (std::size_t i = 0; i < manifest.unit_count; ++i)
    if (manifest.units[i].unit_id == id) return &manifest.units[i];
  return nullptr;
}

[[nodiscard]] const QuantumModelDefinitionV1 *
find_model(const QuantumLawManifestV1 &manifest, std::uint32_t id) noexcept {
  for (std::size_t i = 0; i < manifest.model_count; ++i)
    if (manifest.models[i].model_id == id) return &manifest.models[i];
  return nullptr;
}

[[nodiscard]] const ObservableDefinitionV1 *
find_observable(const QuantumLawManifestV1 &manifest, std::uint32_t id) noexcept {
  for (std::size_t i = 0; i < manifest.observable_count; ++i)
    if (manifest.observables[i].observable_id == id)
      return &manifest.observables[i];
  return nullptr;
}

[[nodiscard]] const ProjectiveInstrumentV1 *
find_instrument(const QuantumLawManifestV1 &manifest, std::uint32_t id) noexcept {
  for (std::size_t i = 0; i < manifest.instrument_count; ++i)
    if (manifest.instruments[i].instrument_id == id)
      return &manifest.instruments[i];
  return nullptr;
}

void encode_unit(Encoder &encoder, const UnitDefinitionV1 &unit) noexcept {
  encoder.u32(unit.unit_id);
  encoder.u32(unit.version);
  encoder.u64(unit.source_receipt_id);
  encoder.u64(static_cast<std::uint64_t>(unit.scale_numerator));
  encoder.u64(unit.scale_denominator);
  for (const auto exponent : unit.si_exponents)
    encoder.byte(static_cast<std::uint8_t>(exponent));
}

void encode_budget(Encoder &encoder, const ModelBudgetV1 &budget) noexcept {
  encoder.u16(budget.basis_dimension_cap);
  encoder.u16(budget.sparse_entry_cap);
  encoder.u32(budget.retained_bytes_cap);
  encoder.u32(budget.scratch_bytes_cap);
  encoder.u64(budget.work_units_cap);
}

void encode_model(Encoder &encoder,
                  const QuantumModelDefinitionV1 &model) noexcept {
  encoder.u32(model.model_id);
  encoder.u32(model.model_version);
  encoder.u64(model.law_generation_head);
  encoder.u64(model.source_receipt_id);
  encoder.u64(model.oracle_receipt_id);
  encoder.u32(model.primary_unit_id);
  encoder.u32(model.fallback_model_id);
  encoder.byte(static_cast<std::uint8_t>(model.tier));
  encoder.byte(static_cast<std::uint8_t>(model.normalization_rule));
  for (const auto value : model.applicability)
    encoder.byte(static_cast<std::uint8_t>(value));
  encoder.u64(model.normalization_tolerance_nano);
  encode_budget(encoder, model.budget);
}

void encode_observable(Encoder &encoder,
                       const ObservableDefinitionV1 &observable) noexcept {
  encoder.u32(observable.observable_id);
  encoder.u32(observable.observable_version);
  encoder.u32(observable.model_id);
  encoder.u32(observable.unit_id);
  encoder.u64(observable.law_generation_head);
  encoder.byte(observable.hermitian);
}

void encode_instrument(Encoder &encoder,
                       const ProjectiveInstrumentV1 &instrument) noexcept {
  encoder.u32(instrument.instrument_id);
  encoder.u32(instrument.instrument_version);
  encoder.u32(instrument.model_id);
  encoder.u32(instrument.observable_id);
  encoder.u64(instrument.law_generation_head);
  encoder.u16(instrument.basis_dimension);
  encoder.u16(instrument.outcome_count);
  for (std::size_t i = 0; i < instrument.outcome_count; ++i) {
    encoder.u32(instrument.outcomes[i].outcome_id);
    encoder.u64(instrument.outcomes[i].basis_mask);
  }
}

Encoder encode_manifest(const QuantumLawManifestV1 &manifest) noexcept {
  Encoder encoder{};
  encoder.u32(manifest.contract_version);
  // Canonical size participates by its computed value, never the caller field.
  encoder.u32(0);
  encoder.u16(manifest.unit_count);
  encoder.u16(manifest.model_count);
  encoder.u16(manifest.observable_count);
  encoder.u16(manifest.instrument_count);
  encoder.u64(manifest.manifest_generation_head);
  for (std::size_t i = 0; i < manifest.unit_count && i < kMaximumUnits; ++i)
    encode_unit(encoder, manifest.units[i]);
  for (std::size_t i = 0; i < manifest.model_count && i < kMaximumModels; ++i)
    encode_model(encoder, manifest.models[i]);
  for (std::size_t i = 0;
       i < manifest.observable_count && i < kMaximumObservables; ++i)
    encode_observable(encoder, manifest.observables[i]);
  for (std::size_t i = 0;
       i < manifest.instrument_count && i < kMaximumInstruments; ++i)
    encode_instrument(encoder, manifest.instruments[i]);
  return encoder;
}

Encoder encode_state(const SparseProbabilityStateV1 &state) noexcept {
  Encoder encoder{};
  encoder.u32(state.contract_version);
  encoder.u32(0);
  encoder.u32(state.model_id);
  encoder.u32(state.model_version);
  encoder.u64(state.law_generation_head);
  encoder.u64(state.canonical_tick);
  encoder.u16(state.basis_dimension);
  encoder.u16(state.active_entry_count);
  encoder.u32(state.retained_bytes);
  encoder.u32(state.scratch_bytes);
  encoder.u32(state.fallback_model_id);
  encoder.u64(state.declared_work_units);
  encoder.u64(state.precision_scale);
  for (std::size_t i = 0;
       i < state.active_entry_count && i < kMaximumSparseEntries; ++i) {
    encoder.u16(state.entries[i].basis_index);
    encoder.u64(state.entries[i].probability_nano);
  }
  return encoder;
}

void encode_sample(Encoder &encoder,
                   const DeterministicSampleIdentityV1 &sample) noexcept {
  encoder.u64(sample.domain_id);
  encoder.u64(sample.stream_sequence);
  encoder.u64(sample.draw_index);
  encoder.u64(sample.draw_nano);
}

Encoder encode_receipt(const MeasurementReceiptV1 &receipt) noexcept {
  Encoder encoder{};
  encoder.u32(receipt.contract_version);
  encoder.u32(0);
  encoder.u32(receipt.model_id);
  encoder.u32(receipt.model_version);
  encoder.u32(receipt.instrument_id);
  encoder.u32(receipt.instrument_version);
  encoder.u32(receipt.outcome_id);
  encoder.u64(receipt.law_generation_head);
  encoder.u64(receipt.pre_state_hash);
  encoder.u64(receipt.post_state_hash);
  encoder.u64(receipt.outcome_probability_nano);
  encoder.u64(receipt.interaction_tick);
  encoder.u64(receipt.causal_delivery_tick);
  encoder.u64(receipt.measurement_event_id);
  encoder.u64(receipt.apparatus_record_id);
  encode_sample(encoder, receipt.sample);
  return encoder;
}

[[nodiscard]] std::uint64_t basis_mask(std::uint16_t dimension) noexcept {
  if (dimension == 64U) return std::numeric_limits<std::uint64_t>::max();
  return (std::uint64_t{1} << dimension) - 1U;
}

[[nodiscard]] bool empty_state_entry(const SparseProbabilityEntryV1 &entry) noexcept {
  return entry.basis_index == 0 && entry.reserved0 == 0 &&
         entry.reserved1 == 0 && entry.probability_nano == 0;
}

[[nodiscard]] bool empty_reduced_entry(const ReducedProbabilityEntryV1 &entry) noexcept {
  return entry.outcome_id == 0 && entry.reserved0 == 0 &&
         entry.probability_nano == 0;
}

} // namespace

std::uint32_t
canonical_manifest_size(const QuantumLawManifestV1 &manifest) noexcept {
  return encode_manifest(manifest).size;
}

std::uint64_t
canonical_manifest_hash(const QuantumLawManifestV1 &manifest) noexcept {
  return encode_manifest(manifest).hash;
}

void seal_manifest(QuantumLawManifestV1 &manifest) noexcept {
  manifest.canonical_size = canonical_manifest_size(manifest);
  manifest.canonical_hash = canonical_manifest_hash(manifest);
}

std::uint32_t
canonical_state_size(const SparseProbabilityStateV1 &state) noexcept {
  return encode_state(state).size;
}

std::uint64_t
canonical_state_hash(const SparseProbabilityStateV1 &state) noexcept {
  return encode_state(state).hash;
}

void seal_state(SparseProbabilityStateV1 &state) noexcept {
  state.canonical_size = canonical_state_size(state);
  state.canonical_hash = canonical_state_hash(state);
}

std::uint32_t
canonical_receipt_size(const MeasurementReceiptV1 &receipt) noexcept {
  return encode_receipt(receipt).size;
}

std::uint64_t
canonical_receipt_hash(const MeasurementReceiptV1 &receipt) noexcept {
  return encode_receipt(receipt).hash;
}

void seal_receipt(MeasurementReceiptV1 &receipt) noexcept {
  receipt.canonical_size = canonical_receipt_size(receipt);
  receipt.canonical_hash = canonical_receipt_hash(receipt);
}

QuantumContractStatus
validate_manifest(const QuantumLawManifestV1 &manifest) noexcept {
  if (manifest.contract_version != kQuantumContractVersion)
    return QuantumContractStatus::UnsupportedContractVersion;
  if (manifest.unit_count > kMaximumUnits ||
      manifest.model_count > kMaximumModels ||
      manifest.observable_count > kMaximumObservables ||
      manifest.instrument_count > kMaximumInstruments)
    return QuantumContractStatus::CapacityExceeded;
  if (manifest.manifest_generation_head == 0)
    return QuantumContractStatus::InvalidIdentifier;
  if (!all_zero(manifest.reserved))
    return QuantumContractStatus::ReservedNonZero;
  if (manifest.canonical_size != canonical_manifest_size(manifest) ||
      manifest.canonical_size > kMaximumCanonicalManifestBytes)
    return QuantumContractStatus::NonCanonicalSize;
  if (manifest.canonical_hash != canonical_manifest_hash(manifest))
    return QuantumContractStatus::NonCanonicalHash;

  std::uint32_t previous_id = 0;
  for (std::size_t i = 0; i < manifest.unit_count; ++i) {
    const auto &unit = manifest.units[i];
    if (unit.unit_id == 0 || unit.version == 0 || unit.source_receipt_id == 0)
      return QuantumContractStatus::InvalidIdentifier;
    if (unit.unit_id <= previous_id)
      return QuantumContractStatus::DuplicateOrUnsorted;
    if (unit.scale_numerator == 0 || unit.scale_denominator == 0)
      return QuantumContractStatus::InvalidUnit;
    if (unit.reserved0 != 0) return QuantumContractStatus::ReservedNonZero;
    previous_id = unit.unit_id;
  }
  for (std::size_t i = manifest.unit_count; i < kMaximumUnits; ++i)
    if (!empty_unit(manifest.units[i]))
      return QuantumContractStatus::ReservedNonZero;

  previous_id = 0;
  bool has_q0 = false;
  for (std::size_t i = 0; i < manifest.model_count; ++i) {
    const auto &model = manifest.models[i];
    if (model.model_id == 0 || model.model_version == 0 ||
        model.law_generation_head == 0 || model.source_receipt_id == 0 ||
        model.oracle_receipt_id == 0)
      return QuantumContractStatus::InvalidIdentifier;
    if (model.model_id <= previous_id)
      return QuantumContractStatus::DuplicateOrUnsorted;
    if (!valid_tier(model.tier) ||
        !valid_normalization_rule(model.normalization_rule))
      return QuantumContractStatus::InvalidEnum;
    for (const auto value : model.applicability)
      if (!valid_applicability(value)) return QuantumContractStatus::InvalidEnum;
    if (!all_zero(model.reserved))
      return QuantumContractStatus::ReservedNonZero;
    if (find_unit(manifest, model.primary_unit_id) == nullptr)
      return QuantumContractStatus::InvalidUnit;
    if (model.budget.basis_dimension_cap == 0 ||
        model.budget.basis_dimension_cap > kMaximumSparseEntries ||
        model.budget.sparse_entry_cap == 0 ||
        model.budget.sparse_entry_cap > kMaximumSparseEntries ||
        model.budget.sparse_entry_cap > model.budget.basis_dimension_cap ||
        model.budget.retained_bytes_cap == 0 ||
        model.budget.work_units_cap == 0)
      return QuantumContractStatus::InvalidBudget;
    if (model.normalization_rule == NormalizationRule::Exact) {
      if (model.normalization_tolerance_nano != 0)
        return QuantumContractStatus::NormalizationFailed;
    } else if (model.normalization_tolerance_nano == 0 ||
               model.normalization_tolerance_nano >
                   kMaximumNormalizationToleranceNano) {
      return QuantumContractStatus::NormalizationFailed;
    }
    if (model.tier == QuantumTier::Q0ClassicalFallback) {
      if (model.fallback_model_id != 0)
        return QuantumContractStatus::InvalidFallback;
      has_q0 = true;
    } else if (model.fallback_model_id == 0) {
      return QuantumContractStatus::InvalidFallback;
    }
    previous_id = model.model_id;
  }
  for (std::size_t i = manifest.model_count; i < kMaximumModels; ++i)
    if (!empty_model(manifest.models[i]))
      return QuantumContractStatus::ReservedNonZero;
  if (!has_q0) return QuantumContractStatus::InvalidFallback;

  // Every non-Q0 chain strictly descends and reaches a Q0 terminal.
  for (std::size_t i = 0; i < manifest.model_count; ++i) {
    const auto *current = &manifest.models[i];
    for (std::size_t depth = 0; depth <= manifest.model_count; ++depth) {
      if (current->tier == QuantumTier::Q0ClassicalFallback) break;
      const auto *fallback = find_model(manifest, current->fallback_model_id);
      if (fallback == nullptr ||
          static_cast<std::uint8_t>(fallback->tier) >=
              static_cast<std::uint8_t>(current->tier))
        return QuantumContractStatus::InvalidFallback;
      current = fallback;
      if (depth == manifest.model_count)
        return QuantumContractStatus::InvalidFallback;
    }
  }

  previous_id = 0;
  for (std::size_t i = 0; i < manifest.observable_count; ++i) {
    const auto &observable = manifest.observables[i];
    if (observable.observable_id == 0 || observable.observable_version == 0 ||
        observable.model_id == 0 || observable.law_generation_head == 0)
      return QuantumContractStatus::InvalidObservable;
    if (observable.observable_id <= previous_id)
      return QuantumContractStatus::DuplicateOrUnsorted;
    const auto *model = find_model(manifest, observable.model_id);
    if (model == nullptr || find_unit(manifest, observable.unit_id) == nullptr)
      return QuantumContractStatus::UnknownReference;
    if (observable.law_generation_head != model->law_generation_head)
      return QuantumContractStatus::StaleLaw;
    if (observable.hermitian != 1)
      return QuantumContractStatus::InvalidObservable;
    if (!all_zero(observable.reserved))
      return QuantumContractStatus::ReservedNonZero;
    previous_id = observable.observable_id;
  }
  for (std::size_t i = manifest.observable_count; i < kMaximumObservables; ++i)
    if (!empty_observable(manifest.observables[i]))
      return QuantumContractStatus::ReservedNonZero;

  previous_id = 0;
  for (std::size_t i = 0; i < manifest.instrument_count; ++i) {
    const auto &instrument = manifest.instruments[i];
    if (instrument.instrument_id == 0 || instrument.instrument_version == 0 ||
        instrument.model_id == 0 || instrument.observable_id == 0 ||
        instrument.law_generation_head == 0)
      return QuantumContractStatus::InvalidInstrument;
    if (instrument.instrument_id <= previous_id)
      return QuantumContractStatus::DuplicateOrUnsorted;
    if (instrument.reserved0 != 0)
      return QuantumContractStatus::ReservedNonZero;
    const auto *model = find_model(manifest, instrument.model_id);
    const auto *observable = find_observable(manifest, instrument.observable_id);
    if (model == nullptr || observable == nullptr ||
        observable->model_id != instrument.model_id)
      return QuantumContractStatus::UnknownReference;
    if (instrument.law_generation_head != model->law_generation_head)
      return QuantumContractStatus::StaleLaw;
    if (instrument.basis_dimension == 0 ||
        instrument.basis_dimension > model->budget.basis_dimension_cap ||
        instrument.outcome_count == 0 ||
        instrument.outcome_count > kMaximumOutcomesPerInstrument)
      return QuantumContractStatus::InvalidInstrument;
    std::uint32_t previous_outcome = 0;
    std::uint64_t occupied = 0;
    for (std::size_t j = 0; j < instrument.outcome_count; ++j) {
      const auto &outcome = instrument.outcomes[j];
      if (outcome.reserved0 != 0)
        return QuantumContractStatus::ReservedNonZero;
      if (outcome.outcome_id == 0 || outcome.outcome_id <= previous_outcome ||
          outcome.basis_mask == 0)
        return QuantumContractStatus::DuplicateOrUnsorted;
      if ((outcome.basis_mask & ~basis_mask(instrument.basis_dimension)) != 0)
        return QuantumContractStatus::InvalidInstrument;
      if ((occupied & outcome.basis_mask) != 0)
        return QuantumContractStatus::OverlappingPartition;
      occupied |= outcome.basis_mask;
      previous_outcome = outcome.outcome_id;
    }
    if (occupied != basis_mask(instrument.basis_dimension))
      return QuantumContractStatus::IncompletePartition;
    for (std::size_t j = instrument.outcome_count;
         j < kMaximumOutcomesPerInstrument; ++j)
      if (!empty_outcome(instrument.outcomes[j]))
        return QuantumContractStatus::ReservedNonZero;
    previous_id = instrument.instrument_id;
  }
  for (std::size_t i = manifest.instrument_count; i < kMaximumInstruments; ++i)
    if (!empty_instrument(manifest.instruments[i]))
      return QuantumContractStatus::ReservedNonZero;
  return QuantumContractStatus::Ready;
}

QuantumContractStatus
validate_state(const QuantumLawManifestV1 &manifest,
               const SparseProbabilityStateV1 &state) noexcept {
  const auto manifest_status = validate_manifest(manifest);
  if (manifest_status != QuantumContractStatus::Ready) return manifest_status;
  if (state.contract_version != kQuantumContractVersion)
    return QuantumContractStatus::UnsupportedContractVersion;
  if (!all_zero(state.reserved)) return QuantumContractStatus::ReservedNonZero;
  if (state.active_entry_count > kMaximumSparseEntries)
    return QuantumContractStatus::CapacityExceeded;
  if (state.canonical_size != canonical_state_size(state))
    return QuantumContractStatus::NonCanonicalSize;
  if (state.canonical_hash != canonical_state_hash(state))
    return QuantumContractStatus::NonCanonicalHash;
  const auto *model = find_model(manifest, state.model_id);
  if (model == nullptr) return QuantumContractStatus::UnknownReference;
  if (state.model_version != model->model_version ||
      state.law_generation_head != model->law_generation_head)
    return QuantumContractStatus::StaleLaw;
  if (state.fallback_model_id != model->fallback_model_id)
    return QuantumContractStatus::InvalidFallback;
  if (state.basis_dimension == 0 ||
      state.basis_dimension > model->budget.basis_dimension_cap ||
      state.active_entry_count == 0 ||
      state.active_entry_count > model->budget.sparse_entry_cap)
    return QuantumContractStatus::InvalidStateDimension;
  if (state.precision_scale != kProbabilityScaleNano)
    return QuantumContractStatus::InvalidStateEntry;
  if (state.retained_bytes == 0 ||
      state.retained_bytes > model->budget.retained_bytes_cap ||
      state.scratch_bytes > model->budget.scratch_bytes_cap ||
      state.declared_work_units == 0 ||
      state.declared_work_units > model->budget.work_units_cap)
    return QuantumContractStatus::InvalidBudget;
  std::uint16_t previous_basis = 0;
  bool first = true;
  std::uint64_t sum = 0;
  for (std::size_t i = 0; i < state.active_entry_count; ++i) {
    const auto &entry = state.entries[i];
    if (entry.reserved0 != 0 || entry.reserved1 != 0)
      return QuantumContractStatus::ReservedNonZero;
    if (entry.basis_index >= state.basis_dimension ||
        (!first && entry.basis_index <= previous_basis))
      return QuantumContractStatus::DuplicateOrUnsorted;
    if (entry.probability_nano == 0 ||
        entry.probability_nano > kProbabilityScaleNano)
      return QuantumContractStatus::ProbabilityOutOfBounds;
    sum += entry.probability_nano;
    previous_basis = entry.basis_index;
    first = false;
  }
  for (std::size_t i = state.active_entry_count; i < kMaximumSparseEntries; ++i)
    if (!empty_state_entry(state.entries[i]))
      return QuantumContractStatus::ReservedNonZero;
  const std::uint64_t difference = sum > kProbabilityScaleNano
                                       ? sum - kProbabilityScaleNano
                                       : kProbabilityScaleNano - sum;
  if (model->normalization_rule == NormalizationRule::Exact) {
    if (difference != 0) return QuantumContractStatus::NormalizationFailed;
  } else if (difference > model->normalization_tolerance_nano) {
    return QuantumContractStatus::NormalizationFailed;
  }
  return QuantumContractStatus::Ready;
}

QuantumContractStatus validate_measurement_request(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const MeasurementRequestV1 &request) noexcept {
  const auto state_status = validate_state(manifest, pre_state);
  if (state_status != QuantumContractStatus::Ready) return state_status;
  if (request.contract_version != kQuantumContractVersion)
    return QuantumContractStatus::UnsupportedContractVersion;
  if (request.reserved0 != 0 || !all_zero(request.reserved))
    return QuantumContractStatus::ReservedNonZero;
  if (request.model_id != pre_state.model_id)
    return QuantumContractStatus::UnknownReference;
  if (request.model_version != pre_state.model_version ||
      request.law_generation_head != pre_state.law_generation_head)
    return QuantumContractStatus::StaleLaw;
  if (request.pre_state_hash != pre_state.canonical_hash)
    return QuantumContractStatus::NonCanonicalHash;
  const auto *instrument = find_instrument(manifest, request.instrument_id);
  if (instrument == nullptr || instrument->model_id != request.model_id)
    return QuantumContractStatus::UnknownReference;
  if (instrument->instrument_version != request.instrument_version ||
      instrument->law_generation_head != request.law_generation_head)
    return QuantumContractStatus::StaleLaw;
  if (instrument->basis_dimension != pre_state.basis_dimension)
    return QuantumContractStatus::InvalidStateDimension;
  if (request.interaction_tick != pre_state.canonical_tick ||
      request.causal_delivery_tick < request.interaction_tick)
    return QuantumContractStatus::CausalOrderViolation;
  if (request.measurement_event_id == 0 || request.apparatus_record_id == 0)
    return QuantumContractStatus::InvalidIdentifier;
  if (request.sample.domain_id == 0)
    return QuantumContractStatus::InvalidRandomIdentity;
  if (request.sample.draw_nano >= kProbabilityScaleNano)
    return QuantumContractStatus::InvalidSample;
  return QuantumContractStatus::Ready;
}

QuantumContractStatus validate_measurement_receipt(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const SparseProbabilityStateV1 &post_state,
    const MeasurementRequestV1 &request,
    const MeasurementReceiptV1 &receipt) noexcept {
  const auto request_status =
      validate_measurement_request(manifest, pre_state, request);
  if (request_status != QuantumContractStatus::Ready) return request_status;
  const auto post_status = validate_state(manifest, post_state);
  if (post_status != QuantumContractStatus::Ready) return post_status;
  if (receipt.contract_version != kQuantumContractVersion)
    return QuantumContractStatus::UnsupportedContractVersion;
  if (receipt.reserved0 != 0 || !all_zero(receipt.reserved))
    return QuantumContractStatus::ReservedNonZero;
  if (receipt.canonical_size != canonical_receipt_size(receipt))
    return QuantumContractStatus::NonCanonicalSize;
  if (receipt.canonical_hash != canonical_receipt_hash(receipt))
    return QuantumContractStatus::NonCanonicalHash;
  const auto *instrument = find_instrument(manifest, receipt.instrument_id);
  if (instrument == nullptr || receipt.model_id != request.model_id ||
      receipt.instrument_id != request.instrument_id)
    return QuantumContractStatus::UnknownReference;
  if (receipt.model_version != request.model_version ||
      receipt.instrument_version != request.instrument_version ||
      receipt.law_generation_head != request.law_generation_head)
    return QuantumContractStatus::StaleLaw;
  if (receipt.pre_state_hash != pre_state.canonical_hash ||
      receipt.post_state_hash != post_state.canonical_hash)
    return QuantumContractStatus::NonCanonicalHash;
  if (receipt.interaction_tick != request.interaction_tick ||
      receipt.causal_delivery_tick != request.causal_delivery_tick ||
      receipt.measurement_event_id != request.measurement_event_id ||
      receipt.apparatus_record_id != request.apparatus_record_id)
    return QuantumContractStatus::CausalOrderViolation;
  if (receipt.sample.domain_id != request.sample.domain_id ||
      receipt.sample.stream_sequence != request.sample.stream_sequence ||
      receipt.sample.draw_index != request.sample.draw_index ||
      receipt.sample.draw_nano != request.sample.draw_nano)
    return QuantumContractStatus::InvalidRandomIdentity;
  if (receipt.outcome_probability_nano == 0 ||
      receipt.outcome_probability_nano > kProbabilityScaleNano)
    return QuantumContractStatus::ProbabilityOutOfBounds;
  bool known_outcome = false;
  for (std::size_t i = 0; i < instrument->outcome_count; ++i)
    if (instrument->outcomes[i].outcome_id == receipt.outcome_id)
      known_outcome = true;
  if (!known_outcome) return QuantumContractStatus::InvalidInstrument;
  MeasurementCommitV1 expected{};
  const auto replay_status =
      commit_measurement(manifest, pre_state, request, expected);
  if (replay_status != QuantumContractStatus::Ready) return replay_status;
  if (post_state.canonical_hash != expected.post_state.canonical_hash ||
      receipt.canonical_hash != expected.receipt.canonical_hash)
    return QuantumContractStatus::NonCanonicalHash;
  return QuantumContractStatus::Ready;
}

QuantumContractStatus commit_measurement(
    const QuantumLawManifestV1 &manifest,
    const SparseProbabilityStateV1 &pre_state,
    const MeasurementRequestV1 &request, MeasurementCommitV1 &output) noexcept {
  const auto request_status =
      validate_measurement_request(manifest, pre_state, request);
  if (request_status != QuantumContractStatus::Ready) return request_status;
  const auto *instrument = find_instrument(manifest, request.instrument_id);
  if (instrument == nullptr) return QuantumContractStatus::UnknownReference;

  std::array<std::uint64_t, kMaximumOutcomesPerInstrument> weights{};
  std::uint64_t total = 0;
  for (std::size_t i = 0; i < pre_state.active_entry_count; ++i) {
    const auto &entry = pre_state.entries[i];
    total += entry.probability_nano;
    const std::uint64_t bit = std::uint64_t{1} << entry.basis_index;
    for (std::size_t j = 0; j < instrument->outcome_count; ++j) {
      if ((instrument->outcomes[j].basis_mask & bit) != 0) {
        weights[j] += entry.probability_nano;
        break;
      }
    }
  }
  if (total == 0) return QuantumContractStatus::NormalizationFailed;
  const std::uint64_t threshold = (request.sample.draw_nano * total) /
                                  kProbabilityScaleNano;
  std::uint64_t cumulative = 0;
  std::size_t selected = instrument->outcome_count;
  for (std::size_t i = 0; i < instrument->outcome_count; ++i) {
    cumulative += weights[i];
    if (threshold < cumulative) {
      selected = i;
      break;
    }
  }
  if (selected == instrument->outcome_count || weights[selected] == 0)
    return QuantumContractStatus::InvalidSample;

  MeasurementCommitV1 candidate{};
  candidate.post_state = pre_state;
  candidate.post_state.canonical_size = 0;
  candidate.post_state.canonical_hash = 0;
  candidate.post_state.entries = {};
  candidate.post_state.active_entry_count = 0;
  candidate.post_state.scratch_bytes = 0;
  const std::uint64_t selected_mask = instrument->outcomes[selected].basis_mask;
  std::uint64_t normalized_sum = 0;
  for (std::size_t i = 0; i < pre_state.active_entry_count; ++i) {
    const auto &entry = pre_state.entries[i];
    if ((selected_mask & (std::uint64_t{1} << entry.basis_index)) == 0) continue;
    auto &post_entry = candidate.post_state.entries[
        candidate.post_state.active_entry_count];
    post_entry.basis_index = entry.basis_index;
    post_entry.probability_nano =
        (entry.probability_nano * kProbabilityScaleNano) / weights[selected];
    normalized_sum += post_entry.probability_nano;
    ++candidate.post_state.active_entry_count;
  }
  if (candidate.post_state.active_entry_count == 0)
    return QuantumContractStatus::InvalidSample;
  candidate.post_state.entries[0].probability_nano +=
      kProbabilityScaleNano - normalized_sum;
  candidate.post_state.retained_bytes = static_cast<std::uint32_t>(
      static_cast<std::uint32_t>(candidate.post_state.active_entry_count) *
      static_cast<std::uint32_t>(sizeof(SparseProbabilityEntryV1)));
  seal_state(candidate.post_state);
  const auto post_status = validate_state(manifest, candidate.post_state);
  if (post_status != QuantumContractStatus::Ready) return post_status;

  auto &receipt = candidate.receipt;
  receipt.model_id = request.model_id;
  receipt.model_version = request.model_version;
  receipt.instrument_id = request.instrument_id;
  receipt.instrument_version = request.instrument_version;
  receipt.outcome_id = instrument->outcomes[selected].outcome_id;
  receipt.law_generation_head = request.law_generation_head;
  receipt.pre_state_hash = pre_state.canonical_hash;
  receipt.post_state_hash = candidate.post_state.canonical_hash;
  receipt.outcome_probability_nano =
      (weights[selected] * kProbabilityScaleNano) / total;
  receipt.interaction_tick = request.interaction_tick;
  receipt.causal_delivery_tick = request.causal_delivery_tick;
  receipt.measurement_event_id = request.measurement_event_id;
  receipt.apparatus_record_id = request.apparatus_record_id;
  receipt.sample = request.sample;
  seal_receipt(receipt);
  output = candidate;
  return QuantumContractStatus::Ready;
}

QuantumContractStatus validate_reduced_distribution(
    const QuantumLawManifestV1 &manifest,
    const ReducedDistributionV1 &distribution) noexcept {
  const auto manifest_status = validate_manifest(manifest);
  if (manifest_status != QuantumContractStatus::Ready) return manifest_status;
  if (distribution.contract_version != kQuantumContractVersion)
    return QuantumContractStatus::UnsupportedContractVersion;
  if (!all_zero(distribution.reserved0) || !all_zero(distribution.reserved))
    return QuantumContractStatus::ReservedNonZero;
  if (distribution.observed_subsystem_id == 0)
    return QuantumContractStatus::InvalidIdentifier;
  const auto *model = find_model(manifest, distribution.model_id);
  const auto *instrument = find_instrument(manifest, distribution.instrument_id);
  if (model == nullptr || instrument == nullptr ||
      instrument->model_id != distribution.model_id)
    return QuantumContractStatus::UnknownReference;
  if (distribution.model_version != model->model_version ||
      distribution.law_generation_head != model->law_generation_head)
    return QuantumContractStatus::StaleLaw;
  if (distribution.outcome_count == 0 ||
      distribution.outcome_count > kMaximumReducedOutcomes ||
      distribution.outcome_count != instrument->outcome_count)
    return QuantumContractStatus::CapacityExceeded;
  std::uint32_t previous = 0;
  std::uint64_t sum = 0;
  for (std::size_t i = 0; i < distribution.outcome_count; ++i) {
    const auto &entry = distribution.outcomes[i];
    if (entry.reserved0 != 0) return QuantumContractStatus::ReservedNonZero;
    if (entry.outcome_id == 0 || entry.outcome_id <= previous ||
        entry.outcome_id != instrument->outcomes[i].outcome_id)
      return QuantumContractStatus::DuplicateOrUnsorted;
    if (entry.probability_nano > kProbabilityScaleNano)
      return QuantumContractStatus::ProbabilityOutOfBounds;
    sum += entry.probability_nano;
    previous = entry.outcome_id;
  }
  for (std::size_t i = distribution.outcome_count;
       i < kMaximumReducedOutcomes; ++i)
    if (!empty_reduced_entry(distribution.outcomes[i]))
      return QuantumContractStatus::ReservedNonZero;
  if (sum != kProbabilityScaleNano)
    return QuantumContractStatus::NormalizationFailed;
  return QuantumContractStatus::Ready;
}

QuantumContractStatus validate_no_signalling(
    const QuantumLawManifestV1 &manifest,
    const ReducedDistributionV1 &before_remote_operation,
    const ReducedDistributionV1 &after_remote_operation) noexcept {
  const auto before_status =
      validate_reduced_distribution(manifest, before_remote_operation);
  if (before_status != QuantumContractStatus::Ready) return before_status;
  const auto after_status =
      validate_reduced_distribution(manifest, after_remote_operation);
  if (after_status != QuantumContractStatus::Ready) return after_status;
  if (before_remote_operation.model_id != after_remote_operation.model_id ||
      before_remote_operation.model_version !=
          after_remote_operation.model_version ||
      before_remote_operation.instrument_id !=
          after_remote_operation.instrument_id ||
      before_remote_operation.law_generation_head !=
          after_remote_operation.law_generation_head ||
      before_remote_operation.observed_subsystem_id !=
          after_remote_operation.observed_subsystem_id ||
      before_remote_operation.canonical_tick !=
          after_remote_operation.canonical_tick ||
      before_remote_operation.outcome_count !=
          after_remote_operation.outcome_count)
    return QuantumContractStatus::NoSignallingViolation;
  for (std::size_t i = 0; i < before_remote_operation.outcome_count; ++i) {
    if (before_remote_operation.outcomes[i].outcome_id !=
            after_remote_operation.outcomes[i].outcome_id ||
        before_remote_operation.outcomes[i].probability_nano !=
            after_remote_operation.outcomes[i].probability_nano)
      return QuantumContractStatus::NoSignallingViolation;
  }
  return QuantumContractStatus::Ready;
}

} // namespace latticewake::physics::quantum
