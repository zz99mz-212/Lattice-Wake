#pragma once

// Proposal-only binding between the matter registry v1 and isotope decay v1.
//
// This is an in-process C++ contract, not a C ABI or a data-pack loader.  Its
// inputs and outputs are versioned, fixed-capacity, trivially-copyable plain
// data.  A verifier-owned pack-admission component must be introduced before
// production can call this lane: v1 deliberately has no caller-mintable trust
// field or successful production status.

#include "physics/matter/decay/v1/isotope_decay_contract_v1.hpp"
#include "physics/matter/registry/v1/matter_registry_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::physics::matter::decay::runtime::v1 {

namespace decay = latticewake::physics::matter::decay::v1;
namespace registry = latticewake::physics::matter::registry::v1;

inline constexpr std::uint32_t kMaterialDecayRuntimeContractVersionV1 = 1U;
inline constexpr std::size_t kMaximumRuntimeIsotopeBindingsV1 =
    decay::kMaximumActiveIsotopesV1;

enum class RuntimeModeV1 : std::uint8_t {
  ProposalOnly = 1U,
  Production = 2U,
};

enum class RuntimeStatusV1 : std::uint8_t {
  Ready = 0U,
  Cancelled,
  UnsupportedContractVersion,
  InvalidMode,
  TrustedDataPackAdmissionRequired,
  RegistryNotProposalValid,
  CatalogInvalid,
  StateInvalid,
  IdentityPinMismatch,
  MaterialNotIsotopic,
  PropertyWitnessInvalid,
  IsotopeBindingInvalid,
  CompositionMismatch,
  ScratchInvalid,
  DecayFailed,
  ReceiptMismatch,
  ArithmeticOverflow,
};

struct MaterialIdentityPinV1 final {
  std::uint64_t registry_id = 0U;
  std::uint64_t registry_generation = 0U;
  std::uint64_t registry_digest = 0U;
  std::uint64_t material_id = 0U;
  std::uint64_t material_review_receipt_id = 0U;
  registry::DigestV1 material_source_digest{};
  // The immutable registry isotope that defines this v1 Isotopic material.
  // Daughter products remain in the composition ledger and need not be the
  // original material component.
  std::uint64_t source_registry_isotope_id = 0U;
  // A witness names an admitted material property and its model identity, but
  // never fabricates a post-decay property value.
  std::uint64_t property_id = 0U;
  std::uint32_t property_version = 0U;
  std::uint32_t property_value_unit_id = 0U;
  std::uint64_t property_model_id = 0U;
  std::uint64_t property_review_receipt_id = 0U;
  registry::DigestV1 property_source_digest{};
  std::array<std::uint64_t, 2> reserved{};
};

struct IsotopeBindingV1 final {
  std::uint32_t decay_isotope_id = 0U;
  std::uint32_t reserved0 = 0U;
  std::uint64_t registry_isotope_id = 0U;
};

struct CompositionLedgerV1 final {
  std::uint64_t material_id = 0U;
  std::uint64_t isotope_population_digest = 0U;
  std::uint16_t isotope_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::array<std::uint64_t, 2> reserved{};
};

struct EnergyLedgerV1 final {
  std::uint64_t declared_energy_budget_nev = 0U;
  std::uint64_t emitted_energy_nev = 0U;
  std::int64_t emitted_charge_units = 0;
  std::uint64_t emitted_nucleon_units = 0U;
  std::array<std::uint64_t, 2> reserved{};
};

struct ProductLedgerV1 final {
  std::uint64_t isotope_population_digest = 0U;
  std::uint64_t last_decayed_population_units = 0U;
  std::uint16_t product_isotope_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::array<std::uint64_t, 2> reserved{};
};

struct MaterialPropertyConsequenceWitnessV1 final {
  std::uint64_t material_id = 0U;
  std::uint64_t property_id = 0U;
  std::uint64_t property_model_id = 0U;
  std::uint64_t composition_before_digest = 0U;
  std::uint64_t composition_after_digest = 0U;
  // Set only when a composition change is committed.  It means an admitted
  // property consumer must recompute; it is not a scientific prediction.
  std::uint8_t recomputation_required = 0U;
  std::array<std::uint8_t, 7> reserved{};
};

struct RuntimeReceiptV1 final {
  std::uint32_t contract_version = kMaterialDecayRuntimeContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  std::uint64_t registry_id = 0U;
  std::uint64_t registry_generation = 0U;
  std::uint64_t registry_digest = 0U;
  std::uint64_t material_id = 0U;
  std::uint64_t catalog_digest = 0U;
  std::uint64_t universe_id = 0U;
  std::uint64_t world_id = 0U;
  std::uint64_t law_id = 0U;
  std::uint64_t law_generation = 0U;
  std::uint64_t tick_start = 0U;
  std::uint64_t tick_end = 0U;
  std::uint64_t time_receipt_id = 0U;
  std::uint64_t time_receipt_digest = 0U;
  decay::DurationV1 proper_time_delta{};
  std::uint64_t composition_before_digest = 0U;
  std::uint64_t composition_after_digest = 0U;
  std::uint64_t decayed_population_units = 0U;
  // Cumulative endpoints make every per-step delta independently derivable
  // from the persisted state.  They are not an authority beyond the pinned
  // decay population; validation requires an exact match to that population.
  std::uint64_t emitted_energy_before_nev = 0U;
  std::uint64_t emitted_energy_after_nev = 0U;
  std::uint64_t emitted_energy_delta_nev = 0U;
  std::int64_t emitted_charge_before_units = 0;
  std::int64_t emitted_charge_after_units = 0;
  std::int64_t emitted_charge_delta_units = 0;
  std::uint64_t emitted_nucleon_before_units = 0U;
  std::uint64_t emitted_nucleon_after_units = 0U;
  std::uint64_t emitted_nucleon_delta_units = 0U;
  decay::DecaySolverReceiptV1 decay_receipt{};
  std::array<std::uint64_t, 2> reserved{};

  friend constexpr bool operator==(const RuntimeReceiptV1&,
                                   const RuntimeReceiptV1&) = default;
};

struct RuntimeStateV1 final {
  std::uint32_t contract_version = kMaterialDecayRuntimeContractVersionV1;
  std::uint32_t canonical_size = 0U;
  std::uint64_t canonical_digest = 0U;
  MaterialIdentityPinV1 identity{};
  std::uint64_t catalog_digest = 0U;
  std::uint16_t isotope_binding_count = 0U;
  std::uint16_t reserved0 = 0U;
  std::array<IsotopeBindingV1, kMaximumRuntimeIsotopeBindingsV1>
      isotope_bindings{};
  decay::PopulationStateV1 population{};
  CompositionLedgerV1 composition{};
  EnergyLedgerV1 energy{};
  ProductLedgerV1 products{};
  MaterialPropertyConsequenceWitnessV1 consequence{};
  std::uint8_t has_last_receipt = 0U;
  std::array<std::uint8_t, 7> reserved1{};
  RuntimeReceiptV1 last_receipt{};
  std::array<std::uint64_t, 2> reserved2{};

};

struct RuntimeAdvanceOptionsV1 final {
  RuntimeModeV1 mode = RuntimeModeV1::ProposalOnly;
  std::array<std::uint8_t, 7> reserved{};
  decay::DecayAdvanceOptionsV1 decay_options{};
  // Replay verification is exact structural equality, including the solver
  // receipt.  A nonzero flag requires the supplied canonical receipt to match.
  std::uint8_t require_exact_receipt = 0U;
  std::array<std::uint8_t, 7> receipt_reserved{};
  RuntimeReceiptV1 expected_receipt{};
};

// The caller owns the candidate slot.  It must not alias input or output.
// This keeps copy-commit and the runtime's stack use bounded and explicit.
struct RuntimeScratchV1 final {
  RuntimeStateV1 *candidate = nullptr;
  std::uint32_t candidate_bytes = 0U;
  std::uint32_t reserved0 = 0U;
};

struct RuntimeAdvanceResultV1 final {
  RuntimeStatusV1 status = RuntimeStatusV1::StateInvalid;
  decay::DecayStatusV1 decay_status = decay::DecayStatusV1::InvalidCatalog;
  std::uint64_t output_digest = 0U;
  RuntimeReceiptV1 receipt{};
};

[[nodiscard]] std::uint32_t canonical_receipt_size_v1(
    const RuntimeReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t canonical_receipt_digest_v1(
    const RuntimeReceiptV1 &receipt) noexcept;
void seal_receipt_v1(RuntimeReceiptV1 &receipt) noexcept;

[[nodiscard]] std::uint64_t composition_digest_v1(
    const decay::PopulationStateV1 &population) noexcept;
[[nodiscard]] std::uint32_t canonical_runtime_state_size_v1(
    const RuntimeStateV1 &state) noexcept;
[[nodiscard]] std::uint64_t canonical_runtime_state_digest_v1(
    const RuntimeStateV1 &state) noexcept;
void seal_runtime_state_v1(RuntimeStateV1 &state) noexcept;

[[nodiscard]] RuntimeStatusV1 validate_runtime_state_v1(
    const registry::MatterRegistryV1 &registry,
    const decay::IsotopeCatalogV1 &catalog,
    const RuntimeStateV1 &state) noexcept;

// Production always returns TrustedDataPackAdmissionRequired in v1.  Proposal
// evaluation checks the registry's structural ProposalOnly result, advances
// the deterministic decay candidate, creates ledgers/witnesses, compares an
// optional replay receipt exactly, then copies caller scratch to output.
[[nodiscard]] RuntimeAdvanceResultV1 advance_material_decay_v1(
    const registry::MatterRegistryV1 &registry,
    const decay::IsotopeCatalogV1 &catalog, const RuntimeStateV1 &input,
    const decay::CanonicalTimeIntervalV1 &interval,
    const RuntimeAdvanceOptionsV1 &options, RuntimeScratchV1 scratch,
    RuntimeStateV1 &output) noexcept;

static_assert(std::is_standard_layout_v<RuntimeStateV1>);
static_assert(std::is_trivially_copyable_v<RuntimeStateV1>);
static_assert(std::is_standard_layout_v<RuntimeReceiptV1>);
static_assert(std::is_trivially_copyable_v<RuntimeReceiptV1>);

}  // namespace latticewake::physics::matter::decay::runtime::v1
