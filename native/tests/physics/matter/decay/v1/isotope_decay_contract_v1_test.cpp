#include "physics/matter/decay/v1/isotope_decay_contract_v1.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace decay = latticewake::physics::matter::decay::v1;

namespace {

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

decay::ProvenanceV1 provenance(std::uint64_t source) {
  decay::ProvenanceV1 result{.source_receipt_id = source,
                            .source_version = 1,
                            .source_digest = source + 1000,
                            .review_receipt_id = source + 2000,
                            .review_version = 1,
                            .subset_id = source + 3000,
                            .chunk_id = source + 4000,
                            .rights_decision = 1};
  for (std::size_t i = 0; i < decay::kSha256DigestBytesV1; ++i) {
    result.source_sha256.bytes[i] = static_cast<std::uint8_t>(source + i + 1);
    result.legal_sha256.bytes[i] = static_cast<std::uint8_t>(source + i + 2);
    result.parser_sha256.bytes[i] = static_cast<std::uint8_t>(source + i + 3);
    result.review_sha256.bytes[i] = static_cast<std::uint8_t>(source + i + 4);
  }
  return result;
}

decay::NuclearStateKeyV1 state_key(std::uint32_t id, std::uint16_t z,
                                   std::uint16_t a,
                                   decay::NuclearExcitationKindV1 excitation =
                                       decay::NuclearExcitationKindV1::Ground,
                                   decay::NuclearEvidenceStatusV1 evidence =
                                       decay::NuclearEvidenceStatusV1::Evaluated) {
  decay::NuclearStateKeyV1 key{};
  key.atomic_number = z;
  key.nucleon_number = a;
  key.excitation_kind = excitation;
  key.evidence = evidence;
  const std::string lexical = "Z" + std::to_string(z) + "-A" +
                              std::to_string(a) + "-state" + std::to_string(id);
  key.source_lexical_length = static_cast<std::uint8_t>(lexical.size());
  for (std::size_t i = 0; i < lexical.size(); ++i) key.source_lexical_value[i] = lexical[i];
  key.source_lexical_digest = id + 0x100000ULL;
  return key;
}

decay::EmissionProductV1 electron(std::uint64_t energy) {
  decay::EmissionProductV1 product{};
  product.kind = decay::EmissionKindV1::Electron;
  product.charge_units = -1;
  product.energy_nev = energy;
  product.spectrum = {.spectrum_id = 700 + energy,
                      .spectrum_version = 1,
                      .spectrum_digest = 900 + energy};
  return product;
}

decay::DecayModeV1 beta_minus(std::uint32_t daughter, std::uint64_t energy,
                              std::uint32_t mode_id = 1) {
  decay::DecayModeV1 mode{};
  mode.mode_id = mode_id;
  mode.kind = decay::DecayModeKindV1::BetaMinus;
  mode.daughter_count = 1;
  mode.emission_count = 1;
  mode.branch_nano = decay::kBranchScaleV1;
  mode.daughter_isotope_ids[0] = daughter;
  mode.emissions[0] = electron(energy);
  mode.q_value_nev = energy;
  return mode;
}

decay::IsotopeRecordV1 stable(std::uint32_t id, std::uint16_t z,
                              std::uint16_t a) {
  decay::IsotopeRecordV1 record{};
  record.isotope_id = id;
  record.atomic_number = z;
  record.nucleon_number = a;
  record.stability = decay::IsotopeStabilityStatusV1::Stable;
  record.state_key = state_key(id, z, a);
  record.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Exact;
  record.lifetime.source_kind = decay::LifetimeSourceKindV1::HalfLife;
  record.provenance = provenance(id);
  decay::seal_isotope(record);
  return record;
}

decay::IsotopeRecordV1 unknown(std::uint32_t id, std::uint16_t z,
                               std::uint16_t a) {
  decay::IsotopeRecordV1 record{};
  record.isotope_id = id;
  record.atomic_number = z;
  record.nucleon_number = a;
  record.stability = decay::IsotopeStabilityStatusV1::Unknown;
  record.state_key = state_key(id, z, a, decay::NuclearExcitationKindV1::Unknown,
                               decay::NuclearEvidenceStatusV1::Unknown);
  record.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Unknown;
  record.lifetime.source_kind = decay::LifetimeSourceKindV1::Unknown;
  record.provenance = provenance(id);
  decay::seal_isotope(record);
  return record;
}

decay::IsotopeRecordV1 unstable(std::uint32_t id, std::uint16_t z,
                               std::uint16_t a, std::uint32_t daughter,
                               decay::DurationV1 half_life,
                               std::uint64_t energy) {
  decay::IsotopeRecordV1 record{};
  record.isotope_id = id;
  record.atomic_number = z;
  record.nucleon_number = a;
  record.stability = decay::IsotopeStabilityStatusV1::Unstable;
  record.half_life = half_life;
  record.half_life_uncertainty = {.whole_seconds = 0, .attoseconds = 1};
  record.state_key = state_key(id, z, a);
  record.lifetime.nominal = half_life;
  record.lifetime.lower_uncertainty = record.half_life_uncertainty;
  record.lifetime.upper_uncertainty = record.half_life_uncertainty;
  record.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Interval;
  record.lifetime.source_kind = decay::LifetimeSourceKindV1::HalfLife;
  record.decay_mode_count = 1;
  record.modes[0] = beta_minus(daughter, energy);
  record.provenance = provenance(id);
  decay::seal_isotope(record);
  return record;
}

std::unique_ptr<decay::IsotopeCatalogV1> make_catalog() {
  auto catalog = std::make_unique<decay::IsotopeCatalogV1>();
  catalog->provenance = provenance(100);
  catalog->record_count = 4;
  catalog->records[0] = unstable(1, 6, 14, 2, {.whole_seconds = 10}, 100);
  catalog->records[1] = stable(2, 7, 14);
  catalog->records[2] = unknown(3, 8, 16);
  catalog->records[3] = stable(4, 9, 16);
  decay::seal_catalog(*catalog);
  return catalog;
}

decay::PopulationStateV1 make_population(const decay::IsotopeCatalogV1& catalog,
                                         std::uint32_t isotope,
                                         std::uint64_t atoms,
                                         std::uint64_t budget = 1'000'000'000ULL) {
  decay::PopulationStateV1 state{};
  state.catalog_digest = catalog.canonical_digest;
  state.universe_id = 10;
  state.world_id = 20;
  state.law_id = 30;
  state.law_generation = 1;
  state.entry_count = 1;
  state.declared_energy_budget_nev = budget;
  state.entries[0] = {.isotope_id = isotope,
                       .population_units = atoms * decay::kPopulationScaleV1};
  decay::seal_population(state);
  return state;
}

decay::CanonicalTimeIntervalV1 interval(decay::DurationV1 proper, std::uint64_t end = 1) {
  return {.universe_id = 10,
          .world_id = 20,
          .law_id = 30,
          .law_generation = 1,
          .universe_tick_start = 0,
          .universe_tick_end = end,
          .proper_time_delta = proper,
          .time_receipt_id = 40,
          .time_receipt_digest = 50};
}

void test_reviewed_catalog_and_negative_controls() {
  auto catalog = make_catalog();
  expect(decay::validate_catalog(*catalog) == decay::DecayStatusV1::Ready,
         "reviewed records with provenance and canonical digest admit");

  auto bad = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad->records[0].modes[0].emissions[0].charge_units = 0;
  decay::seal_isotope(bad->records[0]);
  decay::seal_catalog(*bad);
  expect(decay::validate_catalog(*bad) == decay::DecayStatusV1::ConservationViolation,
         "charge conservation is checked against explicit daughter and emission products");

  bad = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad->records[0].modes[0].q_value_nev = 99;
  decay::seal_isotope(bad->records[0]);
  decay::seal_catalog(*bad);
  expect(decay::validate_catalog(*bad) == decay::DecayStatusV1::ConservationViolation,
         "declared Q-value cannot diverge from emission plus residual energy");

  bad = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad->records[0].record_digest++;
  decay::seal_catalog(*bad);
  expect(decay::validate_catalog(*bad) == decay::DecayStatusV1::InvalidProvenance,
         "a forged source record digest is rejected");

  bad = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad->records[2].stability = decay::IsotopeStabilityStatusV1::Stable;
  bad->records[2].state_key = state_key(3, 8, 16);
  bad->records[2].lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Exact;
  bad->records[2].lifetime.source_kind = decay::LifetimeSourceKindV1::HalfLife;
  decay::seal_isotope(bad->records[2]);
  decay::seal_catalog(*bad);
  expect(decay::validate_catalog(*bad) == decay::DecayStatusV1::Ready,
         "unknown and stable are distinct admitted source statuses");
  auto state = make_population(*bad, 3, 2);
  decay::PopulationStateV1 output = state;
  auto result = decay::advance_decay(*bad, state, interval({.whole_seconds = 10}), {},
                                     output);
  expect(result.status == decay::DecayStatusV1::Ready &&
             output.entries[0].isotope_id == 3,
         "the contract does not silently rewrite an explicitly unknown record");
}

void test_bateman_expectation_and_replay() {
  const auto catalog = make_catalog();
  const auto state = make_population(*catalog, 1, 1000);
  decay::PopulationStateV1 first{};
  const auto result = decay::advance_decay(
      *catalog, state, interval({.whole_seconds = 10}), {}, first);
  expect(result.status == decay::DecayStatusV1::Ready &&
             decay::validate_population(*catalog, first) == decay::DecayStatusV1::Ready &&
             result.solver_receipt.repeated_root_handled == 0,
         "expectation mode produces a canonical population state");
  const std::uint64_t expected_half = 500 * decay::kPopulationScaleV1;
  expect(first.entry_count == 2 && first.entries[0].isotope_id == 1 &&
             first.entries[1].isotope_id == 2 &&
             std::llabs(static_cast<long long>(first.entries[0].population_units - expected_half)) <
                 static_cast<long long>(decay::kPopulationScaleV1 / 1000),
         "half-life reference gives the expected surviving parent population");
  expect(first.emitted_energy_nev == 50'000 && first.emitted_charge_units == -500,
         "emission energy and charge totals follow expected decays");

  decay::PopulationStateV1 replay{};
  const auto replay_result = decay::advance_decay(
      *catalog, state, interval({.whole_seconds = 10}), {}, replay);
  expect(replay_result.status == decay::DecayStatusV1::Ready && replay == first,
         "expectation mode is deterministic and replayable");

  auto over_budget = make_population(*catalog, 1, 1000, 1);
  const auto sentinel = over_budget;
  decay::PopulationStateV1 untouched = sentinel;
  const auto rejected = decay::advance_decay(
      *catalog, over_budget, interval({.whole_seconds = 10}), {}, untouched);
  expect(rejected.status == decay::DecayStatusV1::EnergyBudgetExceeded &&
             untouched == sentinel,
         "energy budget rejection uses copy-commit and publishes no partial state");
}

void test_chain_reference_and_unknown_terminal() {
  auto catalog = std::make_unique<decay::IsotopeCatalogV1>();
  catalog->provenance = provenance(200);
  catalog->record_count = 3;
  catalog->records[0] = unstable(10, 6, 14, 11, {.whole_seconds = 1}, 10);
  catalog->records[1] = unstable(11, 7, 14, 12, {.whole_seconds = 2}, 10);
  catalog->records[2] = stable(12, 8, 14);
  decay::seal_catalog(*catalog);
  expect(decay::validate_catalog(*catalog) == decay::DecayStatusV1::Ready,
         "a reviewed linear decay chain admits");
  const auto state = make_population(*catalog, 10, 1000000, 100'000'000);
  decay::PopulationStateV1 output{};
  const auto result = decay::advance_decay(
      *catalog, state, interval({.whole_seconds = 1}), {}, output);
  // Analytic reference: A(1 s) = 0.5 and B(1 s) = sqrt(2) - 1.
  const auto a_units = 500'000ULL * decay::kPopulationScaleV1;
  const auto b_units = 414'213ULL * decay::kPopulationScaleV1;
  expect(result.status == decay::DecayStatusV1::Ready && output.entry_count == 3 &&
             std::llabs(static_cast<long long>(output.entries[0].population_units -
                                               a_units)) <
                 static_cast<long long>(1'000'000ULL * decay::kPopulationScaleV1 / 1000) &&
             std::llabs(static_cast<long long>(output.entries[1].population_units - b_units)) <
                 static_cast<long long>(1'000'000ULL * decay::kPopulationScaleV1 / 1000),
         "analytic chain reference evolves through the sparse portable solver");

  auto unknown_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  unknown_catalog->records[2] = unknown(12, 8, 14);
  decay::seal_catalog(*unknown_catalog);
  const auto unknown_state = make_population(*unknown_catalog, 10, 10);
  decay::PopulationStateV1 unknown_output{};
  expect(decay::advance_decay(*unknown_catalog, unknown_state,
                              interval({.whole_seconds = 1}), {}, unknown_output).status ==
             decay::DecayStatusV1::Ready &&
             unknown_output.entries[2].isotope_id == 12,
         "unknown terminal data remains unresolved instead of becoming stable");
}

void test_sampled_mode_cancellation_and_stiff_time() {
  const auto catalog = make_catalog();
  const auto state = make_population(*catalog, 1, 256);
  std::vector<decay::DecayEventV1> events(512);
  decay::DecayAdvanceOptionsV1 options{};
  options.mode = decay::DecayEvaluationModeV1::DeterministicSampled;
  options.random_domain_id = 77;
  options.random_sequence = 3;
  options.budget.maximum_sample_atoms = 512;
  options.event_storage.events = events;
  decay::PopulationStateV1 first{};
  const auto one = decay::advance_decay(*catalog, state,
                                        interval({.whole_seconds = 10}), options, first);
  decay::PopulationStateV1 second{};
  const auto two = decay::advance_decay(*catalog, state,
                                        interval({.whole_seconds = 10}), options, second);
  expect(one.status == decay::DecayStatusV1::Ready && two.status == decay::DecayStatusV1::Ready &&
             first == second,
         "sampled mode uses stable random identities and is replayable");
  options.random_domain_id = 0;
  decay::PopulationStateV1 invalid{};
  expect(decay::advance_decay(*catalog, state, interval({.whole_seconds = 10}), options,
                              invalid).status == decay::DecayStatusV1::InvalidRandomIdentity,
         "sampled mode rejects an unowned random stream");

  decay::PopulationStateV1 sentinel = state;
  std::atomic_bool cancelled{true};
  options.random_domain_id = 77;
  options.cancellation = &cancelled;
  const auto cancelled_result = decay::advance_decay(
      *catalog, state, interval({.whole_seconds = 10}), options, sentinel);
  expect(cancelled_result.status == decay::DecayStatusV1::Cancelled && sentinel == state,
         "cancellation publishes no partial candidate");

  auto stiff_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  stiff_catalog->records[0].half_life = {.whole_seconds = 0, .attoseconds = 1};
  stiff_catalog->records[0].half_life_uncertainty = {.whole_seconds = 0, .attoseconds = 1};
  stiff_catalog->records[0].lifetime.nominal = stiff_catalog->records[0].half_life;
  stiff_catalog->records[0].lifetime.lower_uncertainty = stiff_catalog->records[0].half_life_uncertainty;
  stiff_catalog->records[0].lifetime.upper_uncertainty = stiff_catalog->records[0].half_life_uncertainty;
  decay::seal_isotope(stiff_catalog->records[0]);
  decay::seal_catalog(*stiff_catalog);
  const auto stiff_state = make_population(*stiff_catalog, 1, 10);
  decay::PopulationStateV1 stiff_output{};
  const auto stiff_result = decay::advance_decay(
      *stiff_catalog, stiff_state,
      interval({.whole_seconds = 1'000'000}), {}, stiff_output);
  expect(stiff_result.status == decay::DecayStatusV1::Ready &&
             stiff_output.entry_count == 1 && stiff_output.entries[0].isotope_id == 2 &&
             stiff_output.entries[0].population_units == 10 * decay::kPopulationScaleV1,
         "very short half-life and long proper-time intervals remain bounded and do not wrap");

  auto wide_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  constexpr decay::DurationV1 kWideDuration{
      .whole_seconds = std::numeric_limits<std::uint64_t>::max() - 1U,
      .attoseconds = decay::kAttosecondsPerSecondV1 - 1U};
  wide_catalog->records[0].half_life = kWideDuration;
  wide_catalog->records[0].lifetime.nominal = kWideDuration;
  decay::seal_isotope(wide_catalog->records[0]);
  decay::seal_catalog(*wide_catalog);
  const auto wide_state = make_population(*wide_catalog, 1, 10);
  decay::PopulationStateV1 wide_output{};
  const auto wide_result = decay::advance_decay(
      *wide_catalog, wide_state, interval(kWideDuration), {}, wide_output);
  expect(wide_result.status == decay::DecayStatusV1::Ready &&
             wide_output.entry_count == 2 &&
             wide_output.entries[0].population_units >
                 4 * decay::kPopulationScaleV1 &&
             wide_output.entries[0].population_units <
                 6 * decay::kPopulationScaleV1,
         "two-limb duration arithmetic preserves a half-life ratio near the uint64 limit");
}

decay::FissionYieldReferenceV1 fission_reference() {
  decay::FissionYieldReferenceV1 reference{};
  reference.distribution_id = 800;
  reference.distribution_version = 1;
  reference.maximum_fragments = 2;
  reference.expected_fragment_charge_units = 92;
  reference.expected_fragment_nucleon_units = 236;
  reference.conservation_receipt_id = 801;
  reference.completeness = 0;
  for (std::size_t i = 0; i < decay::kSha256DigestBytesV1; ++i)
    reference.distribution_sha256.bytes[i] = static_cast<std::uint8_t>(i + 1);
  return reference;
}

void test_audit_hostile_matrix() {
  const auto catalog = make_catalog();

  auto bad_sha = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad_sha->provenance.legal_sha256 = {};
  decay::seal_catalog(*bad_sha);
  expect(decay::validate_catalog(*bad_sha) == decay::DecayStatusV1::InvalidProvenance,
         "every reviewed source/legal/parser/review digest is mandatory");
  auto incomplete = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  incomplete->provenance.completeness = 1;
  decay::seal_catalog(*incomplete);
  expect(decay::validate_catalog(*incomplete) ==
             decay::DecayStatusV1::InvalidSourceCompleteness,
         "a reviewed subset cannot claim complete source coverage");

  auto bad_lexical = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad_lexical->records[0].state_key.source_lexical_value[0] = '\n';
  decay::seal_isotope(bad_lexical->records[0]);
  decay::seal_catalog(*bad_lexical);
  expect(decay::validate_catalog(*bad_lexical) == decay::DecayStatusV1::InvalidNuclearState,
         "nuclear identity rejects non-lexical source material");
  auto bad_spin = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad_spin->records[0].state_key.spin_twice = -1;
  decay::seal_isotope(bad_spin->records[0]);
  decay::seal_catalog(*bad_spin);
  expect(decay::validate_catalog(*bad_spin) == decay::DecayStatusV1::InvalidNuclearState,
         "nuclear identity rejects impossible negative twice-spin values");

  auto width_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  auto& width_record = width_catalog->records[0];
  width_record.half_life = {.whole_seconds = 0, .attoseconds = 3};
  width_record.half_life_uncertainty = {.whole_seconds = 100, .attoseconds = 0};
  width_record.lifetime.nominal = width_record.half_life;
  width_record.lifetime.lower_uncertainty = width_record.half_life_uncertainty;
  width_record.lifetime.upper_uncertainty = width_record.half_life_uncertainty;
  width_record.lifetime.uncertainty_operator = decay::LifetimeOperatorV1::Interval;
  width_record.lifetime.source_kind = decay::LifetimeSourceKindV1::WidthDerived;
  width_record.lifetime.width_receipt = {
      .width_nev = 2,
      .planck_hbar_nev_attoseconds = 10,
      .ln2_q63 = decay::kLnTwoQ63V1,
      .derived_half_life = {.whole_seconds = 0, .attoseconds = 3},
      .unit_receipt_id = 810,
      .derivation_receipt_id = 811,
      .derivation_digest = 812,
      .rounding_mode = decay::WidthRoundingModeV1::Floor};
  decay::seal_isotope(width_record);
  decay::seal_catalog(*width_catalog);
  expect(decay::validate_catalog(*width_catalog) == decay::DecayStatusV1::Ready,
         "width-derived half-life uses H=hbar*ln(2)/Gamma with a pinned ln(2)");
  auto old_mean_lifetime =
      std::make_unique<decay::IsotopeCatalogV1>(*width_catalog);
  old_mean_lifetime->records[0].half_life = {
      .whole_seconds = 0, .attoseconds = 5};
  old_mean_lifetime->records[0].lifetime.nominal =
      old_mean_lifetime->records[0].half_life;
  old_mean_lifetime->records[0].lifetime.width_receipt.derived_half_life =
      old_mean_lifetime->records[0].half_life;
  decay::seal_isotope(old_mean_lifetime->records[0]);
  decay::seal_catalog(*old_mean_lifetime);
  expect(decay::validate_catalog(*old_mean_lifetime) ==
             decay::DecayStatusV1::InvalidLifetimeReceipt,
         "old hbar/Gamma mean-lifetime-as-half-life fixtures are rejected");
  auto rounded_width = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  auto& rounded_record = rounded_width->records[0];
  rounded_record.half_life = {.whole_seconds = 0, .attoseconds = 2};
  rounded_record.half_life_uncertainty = {.whole_seconds = 10};
  rounded_record.lifetime.nominal = rounded_record.half_life;
  rounded_record.lifetime.lower_uncertainty = rounded_record.half_life_uncertainty;
  rounded_record.lifetime.upper_uncertainty = {.whole_seconds = 11};
  rounded_record.lifetime.uncertainty_operator =
      decay::LifetimeOperatorV1::Approximate;
  rounded_record.lifetime.source_kind = decay::LifetimeSourceKindV1::WidthDerived;
  rounded_record.lifetime.width_receipt = {
      .width_nev = 3,
      .planck_hbar_nev_attoseconds = 10,
      .ln2_q63 = decay::kLnTwoQ63V1,
      .derived_half_life = {.whole_seconds = 0, .attoseconds = 2},
      .unit_receipt_id = 813,
      .derivation_receipt_id = 814,
      .derivation_digest = 815,
      .rounding_mode = decay::WidthRoundingModeV1::Floor};
  decay::seal_isotope(rounded_record);
  decay::seal_catalog(*rounded_width);
  expect(decay::validate_catalog(*rounded_width) == decay::DecayStatusV1::Ready,
         "fractional width conversion requires an explicit deterministic rounding mode");
  width_record.lifetime.width_receipt.derived_half_life.attoseconds = 4;
  decay::seal_isotope(width_record);
  decay::seal_catalog(*width_catalog);
  expect(decay::validate_catalog(*width_catalog) ==
             decay::DecayStatusV1::InvalidLifetimeReceipt,
         "a forged width-to-half-life conversion is rejected");
  auto bad_exact = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  bad_exact->records[0].lifetime.uncertainty_operator =
      decay::LifetimeOperatorV1::Exact;
  bad_exact->records[0].lifetime.lower_uncertainty = {.whole_seconds = 0,
                                                       .attoseconds = 1};
  decay::seal_isotope(bad_exact->records[0]);
  decay::seal_catalog(*bad_exact);
  expect(decay::validate_catalog(*bad_exact) ==
             decay::DecayStatusV1::InvalidLifetimeReceipt,
         "exact lifetime operators cannot carry hidden uncertainty");

  auto relative_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  auto& relative_mode = relative_catalog->records[0].modes[0];
  relative_mode.branch_measure = decay::BranchMeasureV1::RelativeEmissionIntensity;
  relative_mode.relative_intensity_nano = 7;
  relative_mode.branch_normalization_receipt_id = 820;
  decay::seal_isotope(relative_catalog->records[0]);
  decay::seal_catalog(*relative_catalog);
  expect(decay::validate_catalog(*relative_catalog) == decay::DecayStatusV1::Ready,
         "relative emission intensity is admitted only beside a normalization receipt");
  relative_mode.relative_intensity_nano = 0;
  decay::seal_isotope(relative_catalog->records[0]);
  decay::seal_catalog(*relative_catalog);
  expect(decay::validate_catalog(*relative_catalog) == decay::DecayStatusV1::InvalidBranching,
         "relative intensity cannot silently become a branch probability");

  auto competing = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  competing->record_count = 5;
  competing->records[4] = stable(5, 7, 14);
  auto& competing_parent = competing->records[0];
  competing_parent.half_life = {.whole_seconds = 0, .attoseconds = 1};
  competing_parent.half_life_uncertainty = {
      .whole_seconds = 0, .attoseconds = 1};
  competing_parent.lifetime.nominal = competing_parent.half_life;
  competing_parent.lifetime.lower_uncertainty =
      competing_parent.half_life_uncertainty;
  competing_parent.lifetime.upper_uncertainty =
      competing_parent.half_life_uncertainty;
  competing_parent.decay_mode_count = 2;
  competing_parent.modes[0] = beta_minus(2, 100, 1);
  competing_parent.modes[0].branch_nano = 1;
  competing_parent.modes[0].branch_measure =
      decay::BranchMeasureV1::RelativeEmissionIntensity;
  competing_parent.modes[0].relative_intensity_nano =
      static_cast<std::uint32_t>(decay::kBranchScaleV1);
  competing_parent.modes[0].branch_normalization_receipt_id = 821;
  competing_parent.modes[1] = beta_minus(5, 100, 2);
  competing_parent.modes[1].branch_nano =
      static_cast<std::uint32_t>(decay::kBranchScaleV1 - 1U);
  competing_parent.modes[1].branch_measure =
      decay::BranchMeasureV1::RelativeEmissionIntensity;
  competing_parent.modes[1].relative_intensity_nano = 1;
  competing_parent.modes[1].branch_normalization_receipt_id = 821;
  decay::seal_isotope(competing_parent);
  decay::seal_catalog(*competing);
  expect(decay::validate_catalog(*competing) == decay::DecayStatusV1::Ready,
         "competing modes keep reviewed branches separate from raw intensities");
  const auto competing_state = make_population(*competing, 1, 128);
  decay::DecayAdvanceOptionsV1 competing_options{};
  competing_options.mode = decay::DecayEvaluationModeV1::DeterministicSampled;
  competing_options.random_domain_id = 822;
  competing_options.random_sequence = 1;
  competing_options.budget.maximum_sample_atoms = 128;
  std::vector<decay::DecayEventV1> competing_events(128);
  competing_options.event_storage.events = competing_events;
  decay::PopulationStateV1 competing_output{};
  const auto competing_result = decay::advance_decay(
      *competing, competing_state, interval({.whole_seconds = 1}),
      competing_options, competing_output);
  expect(competing_result.status == decay::DecayStatusV1::Ready &&
             competing_output.entry_count == 1 &&
             competing_output.entries[0].isotope_id == 5 &&
             competing_output.entries[0].population_units ==
                 128ULL * decay::kPopulationScaleV1,
         "sampled mode selects normalized branches, never competing raw intensity");

  auto fission_catalog = std::make_unique<decay::IsotopeCatalogV1>();
  fission_catalog->provenance = provenance(830);
  fission_catalog->record_count = 1;
  auto& fission_record = fission_catalog->records[0];
  fission_record.isotope_id = 90;
  fission_record.atomic_number = 92;
  fission_record.nucleon_number = 236;
  fission_record.stability = decay::IsotopeStabilityStatusV1::Unstable;
  fission_record.state_key = state_key(90, 92, 236);
  fission_record.provenance = provenance(90);
  fission_record.half_life = {.whole_seconds = 1};
  fission_record.lifetime = {
      .nominal = {.whole_seconds = 1},
      .uncertainty_operator = decay::LifetimeOperatorV1::Exact,
      .source_kind = decay::LifetimeSourceKindV1::HalfLife};
  fission_record.decay_mode_count = 1;
  fission_record.modes[0].mode_id = 1;
  fission_record.modes[0].kind = decay::DecayModeKindV1::SpontaneousFission;
  fission_record.modes[0].branch_nano = decay::kBranchScaleV1;
  fission_record.modes[0].fission_yield = fission_reference();
  decay::seal_isotope(fission_record);
  decay::seal_catalog(*fission_catalog);
  expect(decay::validate_catalog(*fission_catalog) == decay::DecayStatusV1::Ready,
         "fission is a separate reviewed yield distribution, not a fake daughter");
  const auto fission_state = make_population(*fission_catalog, 90, 1, 1);
  auto fission_output = fission_state;
  const auto fission_result = decay::advance_decay(
      *fission_catalog, fission_state, interval({.whole_seconds = 1}), {}, fission_output);
  expect(fission_result.status == decay::DecayStatusV1::UnsupportedFissionDistribution &&
             fission_output == fission_state,
         "without a fragment materializer, reviewed fission fails closed atomically");

  auto stiff_catalog = std::make_unique<decay::IsotopeCatalogV1>(*catalog);
  stiff_catalog->records[0].half_life = {.whole_seconds = 0, .attoseconds = 1};
  stiff_catalog->records[0].half_life_uncertainty = {.whole_seconds = 0, .attoseconds = 1};
  stiff_catalog->records[0].lifetime.nominal = stiff_catalog->records[0].half_life;
  stiff_catalog->records[0].lifetime.lower_uncertainty =
      stiff_catalog->records[0].half_life_uncertainty;
  stiff_catalog->records[0].lifetime.upper_uncertainty =
      stiff_catalog->records[0].half_life_uncertainty;
  decay::seal_isotope(stiff_catalog->records[0]);
  decay::seal_catalog(*stiff_catalog);
  const auto one_atom = make_population(*stiff_catalog, 1, 1);
  decay::DecayAdvanceOptionsV1 sampled{};
  sampled.mode = decay::DecayEvaluationModeV1::DeterministicSampled;
  sampled.random_domain_id = 91;
  sampled.random_sequence = 1;
  sampled.budget.maximum_sample_atoms = 1;
  std::vector<decay::DecayEventV1> one_event(1);
  sampled.event_storage.events = one_event;
  decay::PopulationStateV1 one_atom_output{};
  const auto exact_event = decay::advance_decay(
      *stiff_catalog, one_atom, interval({.whole_seconds = 1}), sampled, one_atom_output);
  expect(exact_event.status == decay::DecayStatusV1::Ready &&
             exact_event.solver_receipt.solver_kind ==
                 decay::DecaySolverKindV1::PortableContinuousEvent &&
             exact_event.solver_receipt.repeated_root_handled == 0 &&
             one_atom_output.entry_count == 1 &&
             one_atom_output.entries[0].isotope_id == 2 &&
             one_atom_output.entries[0].population_units == decay::kPopulationScaleV1,
         "continuous-time scheduling exhausts one caller-owned event exactly");

  const auto two_atoms = make_population(*stiff_catalog, 1, 2);
  auto queue_sentinel = two_atoms;
  std::vector<decay::DecayEventV1> undersized_queue(1);
  sampled.budget.maximum_sample_atoms = 2;
  sampled.event_storage.events = undersized_queue;
  const auto queue_result = decay::advance_decay(
      *stiff_catalog, two_atoms, interval({.whole_seconds = 1}), sampled, queue_sentinel);
  expect(queue_result.status == decay::DecayStatusV1::EventQueueOverflow &&
             queue_sentinel == two_atoms,
         "event queue exhaustion is typed and cannot publish a partial sample");

  auto fractional = make_population(*catalog, 1, 1);
  ++fractional.entries[0].population_units;
  decay::seal_population(fractional);
  sampled.budget.maximum_sample_atoms = 2;
  std::vector<decay::DecayEventV1> fractional_events(2);
  sampled.event_storage.events = fractional_events;
  decay::PopulationStateV1 fractional_output{};
  expect(decay::advance_decay(*catalog, fractional, interval({.whole_seconds = 1}),
                              sampled, fractional_output).status ==
             decay::DecayStatusV1::SamplePopulationUnsupported,
         "sampled mode rejects fractional atoms instead of rounding them");

  decay::DecayAdvanceOptionsV1 coarse{};
  coarse.mode = decay::DecayEvaluationModeV1::CoarseExpectation;
  coarse.requested_error_tolerance_units =
      1'000ULL * decay::kPopulationScaleV1;
  const auto coarse_state = make_population(*catalog, 1, 1000);
  auto coarse_sentinel = coarse_state;
  const auto coarse_first = decay::advance_decay(
      *catalog, coarse_state, interval({.whole_seconds = 10}), coarse, coarse_sentinel);
  expect(coarse_first.status == decay::DecayStatusV1::CoarseReconciliationRequired &&
             coarse_first.solver_receipt.receipt_digest != 0 &&
             coarse_first.output_digest == 0 &&
             coarse_sentinel == coarse_state,
         "coarse mode exposes a solver/error receipt before reconciliation");
  coarse.expected_solver_receipt_digest = coarse_first.solver_receipt.receipt_digest;
  decay::PopulationStateV1 coarse_output{};
  const auto coarse_second = decay::advance_decay(
      *catalog, coarse_state, interval({.whole_seconds = 10}), coarse, coarse_output);
  expect(coarse_second.status == decay::DecayStatusV1::Ready &&
             coarse_second.solver_receipt == coarse_first.solver_receipt,
         "matching the declared coarse receipt permits deterministic commit");
  auto forged_receipt = coarse_output;
  ++forged_receipt.solver_receipt.work_units;
  decay::seal_population(forged_receipt);
  expect(decay::validate_population(*catalog, forged_receipt) ==
             decay::DecayStatusV1::InvalidPopulation,
         "a solver receipt cannot be altered even when the population is resealed");
  coarse.expected_solver_receipt_digest = 0;
  coarse.requested_error_tolerance_units = 1;
  decay::PopulationStateV1 tolerance_output{};
  const auto tolerance_result = decay::advance_decay(
      *catalog, coarse_state, interval({.whole_seconds = 10}), coarse,
      tolerance_output);
  expect(tolerance_result.status == decay::DecayStatusV1::SolverToleranceExceeded &&
             tolerance_result.solver_receipt.receipt_digest != 0 &&
             tolerance_output.entry_count == 0,
         "coarse mode fails closed when its declared tolerance is too small");

  auto time_overflow = make_population(*catalog, 1, 1);
  time_overflow.proper_time_elapsed = {
      .whole_seconds = std::numeric_limits<std::uint64_t>::max()};
  decay::seal_population(time_overflow);
  auto time_output = time_overflow;
  const auto time_result = decay::advance_decay(
      *catalog, time_overflow, interval({.whole_seconds = 1}), {}, time_output);
  expect(time_result.status == decay::DecayStatusV1::TimeOverflow &&
             time_output == time_overflow,
         "proper-time overflow is typed and copy-commit leaves state unchanged");

  auto repeated_root_catalog = std::make_unique<decay::IsotopeCatalogV1>();
  repeated_root_catalog->provenance = provenance(840);
  repeated_root_catalog->record_count = 3;
  repeated_root_catalog->records[0] =
      unstable(10, 6, 14, 11, {.whole_seconds = 1}, 10);
  repeated_root_catalog->records[1] =
      unstable(11, 7, 14, 12, {.whole_seconds = 1}, 10);
  repeated_root_catalog->records[2] = stable(12, 8, 14);
  decay::seal_catalog(*repeated_root_catalog);
  expect(decay::validate_catalog(*repeated_root_catalog) == decay::DecayStatusV1::Ready,
         "a repeated-root chain admits without a singular dense solve");
  const auto repeated_state = make_population(*repeated_root_catalog, 10, 100);
  decay::PopulationStateV1 repeated_output{};
  const auto repeated_result = decay::advance_decay(
      *repeated_root_catalog, repeated_state, interval({.whole_seconds = 1}), {},
      repeated_output);
  expect(repeated_result.status == decay::DecayStatusV1::Ready &&
             repeated_result.solver_receipt.repeated_root_handled != 0 &&
             repeated_result.solver_receipt.reachable_isotope_count == 3,
         "equal decay roots use the portable repeated-root path with a receipt");

  auto deep_catalog = std::make_unique<decay::IsotopeCatalogV1>();
  deep_catalog->provenance = provenance(850);
  deep_catalog->record_count = 4;
  deep_catalog->records[0] =
      unstable(20, 6, 14, 21, {.whole_seconds = 1}, 1);
  deep_catalog->records[1] =
      unstable(21, 7, 14, 22, {.whole_seconds = 1}, 1);
  deep_catalog->records[2] =
      unstable(22, 8, 14, 23, {.whole_seconds = 1}, 1);
  deep_catalog->records[3] = stable(23, 9, 14);
  decay::seal_catalog(*deep_catalog);
  expect(decay::validate_catalog(*deep_catalog) == decay::DecayStatusV1::Ready,
         "a bounded deep chain admits before caller depth policy is applied");
  auto depth_options = decay::DecayAdvanceOptionsV1{};
  depth_options.budget.maximum_chain_depth = 1;
  const auto deep_state = make_population(*deep_catalog, 20, 1);
  decay::PopulationStateV1 depth_output = deep_state;
  expect(decay::advance_decay(*deep_catalog, deep_state,
                              interval({.whole_seconds = 1}), depth_options,
                              depth_output).status ==
             decay::DecayStatusV1::ChainDepthExceeded &&
             depth_output == deep_state,
         "caller chain-depth budgets are enforced before a long chain can run");
}

}  // namespace

int main() {
  test_reviewed_catalog_and_negative_controls();
  test_bateman_expectation_and_replay();
  test_chain_reference_and_unknown_terminal();
  test_sampled_mode_cancellation_and_stiff_time();
  test_audit_hostile_matrix();
  if (failures != 0) {
    std::cerr << failures << " decay contract checks failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "isotope decay contract v1 passed\n";
  return EXIT_SUCCESS;
}
