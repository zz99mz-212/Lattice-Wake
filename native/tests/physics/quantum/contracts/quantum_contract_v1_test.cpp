#include "physics/quantum/contracts/quantum_contract_v1.hpp"

#include <cstdlib>
#include <iostream>

namespace q = latticewake::physics::quantum;

namespace {

[[noreturn]] void fail(const char *label, q::QuantumContractStatus actual,
                       q::QuantumContractStatus expected) {
  std::cerr << label << ": actual=" << static_cast<unsigned>(actual)
            << " expected=" << static_cast<unsigned>(expected) << '\n';
  std::exit(1);
}

void expect(const char *label, q::QuantumContractStatus actual,
            q::QuantumContractStatus expected = q::QuantumContractStatus::Ready) {
  if (actual != expected) fail(label, actual, expected);
}

q::QuantumLawManifestV1 make_manifest() {
  q::QuantumLawManifestV1 manifest{};
  manifest.manifest_generation_head = 77;
  manifest.unit_count = 1;
  manifest.units[0].unit_id = 1;
  manifest.units[0].version = 1;
  manifest.units[0].source_receipt_id = 101;
  manifest.units[0].scale_numerator = 1;
  manifest.units[0].scale_denominator = 1;

  manifest.model_count = 2;
  auto &q0 = manifest.models[0];
  q0.model_id = 10;
  q0.model_version = 1;
  q0.law_generation_head = 1000;
  q0.source_receipt_id = 201;
  q0.oracle_receipt_id = 301;
  q0.primary_unit_id = 1;
  q0.tier = q::QuantumTier::Q0ClassicalFallback;
  q0.budget = {2, 2, 1024, 512, 100};

  auto &q1 = manifest.models[1];
  q1.model_id = 20;
  q1.model_version = 3;
  q1.law_generation_head = 2000;
  q1.source_receipt_id = 202;
  q1.oracle_receipt_id = 302;
  q1.primary_unit_id = 1;
  q1.fallback_model_id = 10;
  q1.tier = q::QuantumTier::Q1FewStateEffective;
  q1.budget = {2, 2, 1024, 512, 100};
  q1.applicability[static_cast<std::size_t>(q::QuantumStratum::CelestialDynamics)] =
      q::Applicability::Negligible;

  manifest.observable_count = 1;
  auto &observable = manifest.observables[0];
  observable.observable_id = 30;
  observable.observable_version = 1;
  observable.model_id = 20;
  observable.unit_id = 1;
  observable.law_generation_head = 2000;
  observable.hermitian = 1;

  manifest.instrument_count = 1;
  auto &instrument = manifest.instruments[0];
  instrument.instrument_id = 40;
  instrument.instrument_version = 2;
  instrument.model_id = 20;
  instrument.observable_id = 30;
  instrument.law_generation_head = 2000;
  instrument.basis_dimension = 2;
  instrument.outcome_count = 2;
  instrument.outcomes[0].outcome_id = 1;
  instrument.outcomes[0].basis_mask = 1;
  instrument.outcomes[1].outcome_id = 2;
  instrument.outcomes[1].basis_mask = 2;
  q::seal_manifest(manifest);
  return manifest;
}

q::SparseProbabilityStateV1 make_state() {
  q::SparseProbabilityStateV1 state{};
  state.model_id = 20;
  state.model_version = 3;
  state.law_generation_head = 2000;
  state.canonical_tick = 9;
  state.basis_dimension = 2;
  state.active_entry_count = 2;
  state.retained_bytes = 32;
  state.scratch_bytes = 16;
  state.fallback_model_id = 10;
  state.declared_work_units = 4;
  state.entries[0].basis_index = 0;
  state.entries[0].probability_nano = 250'000'000;
  state.entries[1].basis_index = 1;
  state.entries[1].probability_nano = 750'000'000;
  q::seal_state(state);
  return state;
}

q::MeasurementRequestV1 make_request(const q::SparseProbabilityStateV1 &state) {
  q::MeasurementRequestV1 request{};
  request.model_id = 20;
  request.model_version = 3;
  request.instrument_id = 40;
  request.instrument_version = 2;
  request.law_generation_head = 2000;
  request.pre_state_hash = state.canonical_hash;
  request.interaction_tick = 9;
  request.causal_delivery_tick = 10;
  request.measurement_event_id = 500;
  request.apparatus_record_id = 600;
  request.sample.domain_id = 700;
  request.sample.stream_sequence = 8;
  request.sample.draw_index = 2;
  request.sample.draw_nano = 249'999'999;
  return request;
}

void manifest_negative_controls(const q::QuantumLawManifestV1 &valid) {
  auto bad = valid;
  bad.contract_version = 2;
  q::seal_manifest(bad);
  expect("manifest version", q::validate_manifest(bad),
         q::QuantumContractStatus::UnsupportedContractVersion);

  bad = valid;
  bad.models[1].reserved[0] = 1;
  q::seal_manifest(bad);
  expect("manifest reserved", q::validate_manifest(bad),
         q::QuantumContractStatus::ReservedNonZero);

  bad = valid;
  bad.model_count = static_cast<std::uint16_t>(q::kMaximumModels + 1U);
  expect("manifest capacity", q::validate_manifest(bad),
         q::QuantumContractStatus::CapacityExceeded);

  bad = valid;
  bad.models[1].model_id = bad.models[0].model_id;
  q::seal_manifest(bad);
  expect("duplicate model", q::validate_manifest(bad),
         q::QuantumContractStatus::DuplicateOrUnsorted);

  bad = valid;
  bad.models[1].fallback_model_id = 999;
  q::seal_manifest(bad);
  expect("fallback unknown", q::validate_manifest(bad),
         q::QuantumContractStatus::InvalidFallback);

  bad = valid;
  bad.observables[0].law_generation_head = 1999;
  q::seal_manifest(bad);
  expect("stale observable", q::validate_manifest(bad),
         q::QuantumContractStatus::StaleLaw);

  bad = valid;
  bad.instruments[0].outcomes[1].basis_mask = 1;
  q::seal_manifest(bad);
  expect("partition overlap", q::validate_manifest(bad),
         q::QuantumContractStatus::OverlappingPartition);

  bad = valid;
  bad.models[1].budget.basis_dimension_cap = 3;
  bad.models[1].budget.sparse_entry_cap = 3;
  bad.instruments[0].basis_dimension = 3;
  q::seal_manifest(bad);
  expect("partition incomplete", q::validate_manifest(bad),
         q::QuantumContractStatus::IncompletePartition);
}

void state_and_measurement_controls(const q::QuantumLawManifestV1 &manifest,
                                    const q::SparseProbabilityStateV1 &state) {
  expect("valid state", q::validate_state(manifest, state));
  auto bad_state = state;
  bad_state.entries[1].basis_index = 0;
  q::seal_state(bad_state);
  expect("duplicate state index", q::validate_state(manifest, bad_state),
         q::QuantumContractStatus::DuplicateOrUnsorted);

  bad_state = state;
  bad_state.entries[1].probability_nano = 700'000'000;
  q::seal_state(bad_state);
  expect("state norm", q::validate_state(manifest, bad_state),
         q::QuantumContractStatus::NormalizationFailed);

  bad_state = state;
  bad_state.entries[0].probability_nano = q::kProbabilityScaleNano + 1U;
  bad_state.entries[1].probability_nano = 1;
  q::seal_state(bad_state);
  expect("probability bound", q::validate_state(manifest, bad_state),
         q::QuantumContractStatus::ProbabilityOutOfBounds);

  auto request = make_request(state);
  q::MeasurementCommitV1 output{};
  expect("valid measurement",
         q::commit_measurement(manifest, state, request, output));
  if (output.receipt.outcome_id != 1 ||
      output.receipt.outcome_probability_nano != 250'000'000 ||
      output.post_state.active_entry_count != 1 ||
      output.post_state.entries[0].probability_nano != q::kProbabilityScaleNano)
    std::exit(2);
  expect("post-state validates", q::validate_state(manifest, output.post_state));
  expect("receipt validates", q::validate_measurement_receipt(
                                  manifest, state, output.post_state, request,
                                  output.receipt));

  const q::MeasurementCommitV1 sentinel = output;
  request.instrument_id = 999;
  expect("unknown instrument",
         q::commit_measurement(manifest, state, request, output),
         q::QuantumContractStatus::UnknownReference);
  if (output.receipt.canonical_hash != sentinel.receipt.canonical_hash ||
      output.post_state.canonical_hash != sentinel.post_state.canonical_hash)
    std::exit(3);

  request = make_request(state);
  request.model_version = 2;
  expect("stale request", q::commit_measurement(manifest, state, request, output),
         q::QuantumContractStatus::StaleLaw);
  request = make_request(state);
  request.interaction_tick = 8;
  expect("causal request", q::commit_measurement(manifest, state, request, output),
         q::QuantumContractStatus::CausalOrderViolation);
  request = make_request(state);
  request.sample.domain_id = 0;
  expect("random identity", q::commit_measurement(manifest, state, request, output),
         q::QuantumContractStatus::InvalidRandomIdentity);
  request = make_request(state);
  request.sample.draw_nano = q::kProbabilityScaleNano;
  expect("sample range", q::commit_measurement(manifest, state, request, output),
         q::QuantumContractStatus::InvalidSample);
}

void no_signalling_controls(const q::QuantumLawManifestV1 &manifest) {
  q::ReducedDistributionV1 before{};
  before.model_id = 20;
  before.model_version = 3;
  before.instrument_id = 40;
  before.law_generation_head = 2000;
  before.observed_subsystem_id = 900;
  before.canonical_tick = 11;
  before.outcome_count = 2;
  before.outcomes[0] = {1, 0, 500'000'000};
  before.outcomes[1] = {2, 0, 500'000'000};
  auto after = before;
  expect("no-signalling equality",
         q::validate_no_signalling(manifest, before, after));
  after.outcomes[0].probability_nano = 499'999'999;
  after.outcomes[1].probability_nano = 500'000'001;
  expect("no-signalling violation",
         q::validate_no_signalling(manifest, before, after),
         q::QuantumContractStatus::NoSignallingViolation);
}

} // namespace

int main() {
  const auto manifest = make_manifest();
  const auto state = make_state();
  expect("valid q0/q1 manifest", q::validate_manifest(manifest));
  manifest_negative_controls(manifest);
  state_and_measurement_controls(manifest, state);
  no_signalling_controls(manifest);
  std::cout << "quantum_contract_v1_test: PASS\n";
  return 0;
}
