#include "hpc/runtime/adaptive_resource_envelope_v1.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <type_traits>

namespace {

using namespace latticewake::hpc::runtime;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

Digest256V1 digest(std::uint8_t marker) {
  Digest256V1 value{};
  value[0] = marker;
  value[15] = static_cast<std::uint8_t>(marker ^ 0x5aU);
  value[31] = static_cast<std::uint8_t>(marker ^ 0xa5U);
  return value;
}

ScalarCpuFallbackReceiptV1 fallback() {
  return ScalarCpuFallbackReceiptV1{
      .executor_generation = 7U,
      .implementation_digest = digest(0x11U),
      .numerical_contract_digest = digest(0x12U),
      .packaged_and_available = true,
  };
}

HardwareCapabilityReceiptV1 consumer_capabilities() {
  HardwareCapabilityReceiptV1 value{};
  value.physical_cpu_cores = 6U;
  value.logical_cpu_threads = 12U;
  value.host_memory_bytes = 16ULL * kGiBV1;
  value.host_available_bytes = 512ULL * kMiBV1;
  value.host_probe_digest = digest(0x20U);
  return value;
}

HardwareCapabilityReceiptV1 prosumer_capabilities() {
  auto value = consumer_capabilities();
  value.physical_cpu_cores = 16U;
  value.logical_cpu_threads = 24U;
  value.host_memory_bytes = 64ULL * kGiBV1;
  value.host_available_bytes = 2ULL * kGiBV1;
  value.accelerator_present = true;
  value.receipt_authenticated = true;
  value.vendor_id = 0x10deU;
  value.device_id = 0x2704U;
  value.driver_version = 0x1020304U;
  value.api_version = 0x401000U;
  value.device_generation = 19U;
  value.device_memory_bytes = 12ULL * kGiBV1;
  value.compute_queue_count = 2U;
  value.device_identity_digest = digest(0x21U);
  value.driver_digest = digest(0x22U);
  value.interface_digest = digest(0x23U);
  value.capability_probe_digest = digest(0x24U);
  value.certification_digest = digest(0x25U);
  value.cpu_parity_digest = digest(0x26U);
  value.matched_total_path_measurement_digest = digest(0x27U);
  return value;
}

ResourceEnvelopeRequestV1 request(HardwareProfileV1 profile) {
  ResourceEnvelopeRequestV1 value{};
  value.request_id = 0x1001U;
  value.requested_profile = profile;
  value.semantic_contract_digest = digest(0x31U);
  value.campaign_rules_digest = digest(0x32U);
  value.scalar_fallback = fallback();
  value.permit_accelerator_candidate = true;
  value.desired_derived_workers = 64U;
  value.desired_async_concurrency = 64U;
  value.desired_presentation_hz = 240U;
  value.desired_refinement_period_ticks = 1U;
  value.desired_projection_samples = 1024U;
  value.desired_resident_derived_chunks = 1024U;
  value.desired_retained_bytes = 2ULL * kGiBV1;
  value.desired_scratch_bytes = 1ULL * kGiBV1;
  value.desired_staging_bytes = 1ULL * kGiBV1;
  value.desired_device_bytes = 8ULL * kGiBV1;
  return value;
}

void test_cpu_only_consumer_keeps_campaign_contract() {
  const auto hardware = consumer_capabilities();
  const auto requested = request(HardwareProfileV1::Consumer);
  const auto first =
      negotiate_adaptive_resource_envelope_v1(hardware, requested);
  const auto second =
      negotiate_adaptive_resource_envelope_v1(hardware, requested);

  expect(first.error == EnvelopeErrorV1::None, "CPU-only Consumer negotiates");
  expect(
      first.receipt.receipt_digest == second.receipt.receipt_digest,
      "same inputs negotiate byte-independent deterministic receipt identity");
  expect(first.receipt.placement == PlacementV1::ScalarCpu &&
             first.receipt.placement_reason == PlacementReasonV1::NoAccelerator,
         "missing optional GPU deterministically selects scalar CPU");
  expect(first.receipt.admitted_profile == HardwareProfileV1::Consumer &&
             first.receipt.fidelity_tier == FidelityTierV1::Consumer,
         "Consumer profile remains explicit");
  expect(first.receipt.semantic_contract_digest ==
                 requested.semantic_contract_digest &&
             first.receipt.campaign_rules_digest ==
                 requested.campaign_rules_digest &&
             first.receipt.full_campaign_mechanics &&
             first.receipt.canonical_cpu_authority_unchanged &&
             first.receipt.topology_and_laws_unchanged &&
             first.receipt.ai_legal_intent_boundary_unchanged,
         "CPU-only negotiation retains full campaign and semantic boundaries");
  expect(first.receipt.derived_worker_limit == 4U &&
             first.receipt.async_concurrency_limit == 2U &&
             first.receipt.presentation_hz_limit == 60U &&
             first.receipt.refinement_period_ticks == 4U &&
             first.receipt.projection_sample_limit == 64U &&
             first.receipt.resident_derived_chunk_limit == 32U,
         "Consumer fidelity and concurrency clamp to fixed caps");
  expect(first.receipt.retained_byte_limit == 256ULL * kMiBV1 &&
             first.receipt.scratch_byte_limit == 64ULL * kMiBV1 &&
             first.receipt.staging_byte_limit == 32ULL * kMiBV1 &&
             first.receipt.device_byte_limit == 0U,
         "Consumer host budgets stay below section 16 targets with no device "
         "allocation");
}

void test_prosumer_candidate_is_bounded_and_not_authoritative() {
  const auto hardware = prosumer_capabilities();
  const auto requested = request(HardwareProfileV1::Prosumer);
  const auto result =
      negotiate_adaptive_resource_envelope_v1(hardware, requested);

  expect(result.error == EnvelopeErrorV1::None,
         "exact Prosumer receipt negotiates");
  expect(result.receipt.admitted_profile == HardwareProfileV1::Prosumer &&
             result.receipt.placement ==
                 PlacementV1::CertifiedAcceleratorCandidate &&
             result.receipt.placement_reason ==
                 PlacementReasonV1::AcceleratorCandidateAdmitted,
         "complete exact evidence admits only an accelerator candidate");
  expect(result.receipt.derived_worker_limit == 12U &&
             result.receipt.async_concurrency_limit == 6U &&
             result.receipt.presentation_hz_limit == 144U &&
             result.receipt.projection_sample_limit == 256U &&
             result.receipt.resident_derived_chunk_limit == 128U,
         "Prosumer derived knobs clamp to explicit fixed caps");
  expect(result.receipt.retained_byte_limit == 768ULL * kMiBV1 &&
             result.receipt.scratch_byte_limit == 256ULL * kMiBV1 &&
             result.receipt.staging_byte_limit == 128ULL * kMiBV1 &&
             result.receipt.device_byte_limit == 4ULL * kGiBV1,
         "Prosumer memory remains inside the smaller task envelope");
  expect(
      result.receipt.scalar_executor_generation ==
              requested.scalar_fallback.executor_generation &&
          result.receipt.scalar_numerical_contract_digest ==
              requested.scalar_fallback.numerical_contract_digest &&
          result.receipt.admitted_capability_probe_digest ==
              hardware.capability_probe_digest &&
          result.receipt.admitted_certification_digest ==
              hardware.certification_digest &&
          result.receipt.admitted_cpu_parity_digest ==
              hardware.cpu_parity_digest &&
          result.receipt.admitted_total_path_measurement_digest ==
              hardware.matched_total_path_measurement_digest,
      "admission preserves exact fallback and accelerator evidence identities");
  expect(result.receipt.semantic_contract_digest ==
                 requested.semantic_contract_digest &&
             result.receipt.campaign_rules_digest ==
                 requested.campaign_rules_digest,
         "hardware selection cannot rewrite laws or campaign rules");
}

void test_profile_downgrade_and_host_backpressure_are_deterministic() {
  auto hardware = consumer_capabilities();
  hardware.host_available_bytes = 80ULL * kMiBV1;
  const auto requested = request(HardwareProfileV1::Prosumer);
  const auto result =
      negotiate_adaptive_resource_envelope_v1(hardware, requested);

  expect(result.error == EnvelopeErrorV1::None &&
             result.receipt.admitted_profile == HardwareProfileV1::Consumer,
         "unsupported Prosumer hypothesis downgrades to Consumer");
  expect(result.receipt.retained_byte_limit == 80ULL * kMiBV1 &&
             result.receipt.scratch_byte_limit == 0U &&
             result.receipt.staging_byte_limit == 0U,
         "host admission budget clamps in a stable order without overcommit");
}

void test_capability_and_fallback_negatives() {
  auto fake = prosumer_capabilities();
  fake.driver_digest = {};
  expect(negotiate_adaptive_resource_envelope_v1(
             fake, request(HardwareProfileV1::Prosumer))
                 .error == EnvelopeErrorV1::FakeAcceleratorCapability,
         "claimed accelerator with incomplete exact identity rejects");

  auto dishonest_absence = consumer_capabilities();
  dishonest_absence.device_id = 1U;
  expect(negotiate_adaptive_resource_envelope_v1(
             dishonest_absence, request(HardwareProfileV1::Consumer))
                 .error == EnvelopeErrorV1::InvalidCapabilityReceipt,
         "device fields hidden behind absent capability reject");

  auto missing_fallback = request(HardwareProfileV1::Consumer);
  missing_fallback.scalar_fallback.packaged_and_available = false;
  expect(negotiate_adaptive_resource_envelope_v1(consumer_capabilities(),
                                                 missing_fallback)
                 .error == EnvelopeErrorV1::MissingCpuFallback,
         "missing packaged scalar fallback rejects even with Consumer CPU");

  auto overflow = request(HardwareProfileV1::Consumer);
  overflow.desired_retained_bytes = std::numeric_limits<std::uint64_t>::max();
  overflow.desired_scratch_bytes = 1U;
  expect(
      negotiate_adaptive_resource_envelope_v1(consumer_capabilities(), overflow)
              .error == EnvelopeErrorV1::ArithmeticOverflow,
      "overflowing requested resource total rejects before clamping");

  auto incomplete_evidence = prosumer_capabilities();
  incomplete_evidence.cpu_parity_digest = {};
  const auto fallback_result = negotiate_adaptive_resource_envelope_v1(
      incomplete_evidence, request(HardwareProfileV1::Prosumer));
  expect(
      fallback_result.error == EnvelopeErrorV1::None &&
          fallback_result.receipt.placement == PlacementV1::ScalarCpu &&
          fallback_result.receipt.placement_reason ==
              PlacementReasonV1::AcceleratorEvidenceIncomplete,
      "real device without complete parity evidence safely falls back to CPU");
}

void test_output_atomicity_and_cancellation() {
  const auto cpu_receipt =
      negotiate_adaptive_resource_envelope_v1(
          consumer_capabilities(), request(HardwareProfileV1::Consumer))
          .receipt;
  DerivedOutputTransactionV1 cancelled{};
  expect(cancelled.begin(cpu_receipt, 3U) == EnvelopeErrorV1::None,
         "derived transaction begins from exact receipt");
  expect(cancelled.request_cancel(CancellationReasonV1::Deadline) ==
                 EnvelopeErrorV1::None &&
             cancelled.acknowledge_cancel() == EnvelopeErrorV1::None &&
             cancelled.settle_cancelled() == EnvelopeErrorV1::None,
         "cancellation follows request acknowledge settle lifecycle");
  expect(cancelled.commit() == EnvelopeErrorV1::InvalidState &&
             cancelled.published_output_digest() == 0U,
         "cancelled work cannot partially publish output");

  DerivedOutputTransactionV1 committed{};
  expect(committed.begin(cpu_receipt, 4U) == EnvelopeErrorV1::None &&
             committed.settle(OutputCompletionV1{
                 .candidate_output_digest = 0xabcU,
                 .output_validated = true,
                 .cpu_parity_verified = false}) == EnvelopeErrorV1::None &&
             committed.published_output_digest() == 0U &&
             committed.commit() == EnvelopeErrorV1::None &&
             committed.published_output_digest() == 0xabcU,
         "validated CPU output appears only at atomic commit");
}

void test_device_loss_downgrades_and_fences_output() {
  const auto accelerator_receipt =
      negotiate_adaptive_resource_envelope_v1(
          prosumer_capabilities(), request(HardwareProfileV1::Prosumer))
          .receipt;
  DerivedOutputTransactionV1 work{};
  expect(work.begin(accelerator_receipt, 9U) == EnvelopeErrorV1::None,
         "accelerator-derived transaction begins");

  DeviceLossEventV1 event{};
  event.request_id = accelerator_receipt.request_id;
  event.prior_receipt_digest = accelerator_receipt.receipt_digest;
  event.device_generation = accelerator_receipt.admitted_device_generation;
  event.event_digest = digest(0x70U);
  const auto downgraded =
      downgrade_after_device_loss_v1(accelerator_receipt, event);
  expect(downgraded.error == EnvelopeErrorV1::None &&
             downgraded.receipt.placement == PlacementV1::ScalarCpu &&
             downgraded.receipt.placement_reason ==
                 PlacementReasonV1::DeviceLostCpuFallback &&
             downgraded.receipt.device_byte_limit == 0U &&
             downgraded.receipt.semantic_contract_digest ==
                 accelerator_receipt.semantic_contract_digest &&
             downgraded.receipt.campaign_rules_digest ==
                 accelerator_receipt.campaign_rules_digest,
         "device loss reduces only derived fidelity and placement");
  expect(
      work.request_cancel(CancellationReasonV1::DeviceLoss) ==
              EnvelopeErrorV1::None &&
          work.settle(OutputCompletionV1{.candidate_output_digest = 0xdefU,
                                         .output_validated = true,
                                         .cpu_parity_verified = true}) ==
              EnvelopeErrorV1::InvalidState &&
          work.published_output_digest() == 0U,
      "late accelerator completion cannot win after device-loss cancellation");

  auto stale = event;
  ++stale.device_generation;
  expect(downgrade_after_device_loss_v1(accelerator_receipt, stale).error ==
             EnvelopeErrorV1::StaleDeviceLoss,
         "stale device-loss event cannot downgrade another generation");

  DerivedOutputTransactionV1 rejected{};
  expect(
      rejected.begin(accelerator_receipt, 10U) == EnvelopeErrorV1::None &&
          rejected.settle(OutputCompletionV1{.candidate_output_digest = 0x123U,
                                             .output_validated = true,
                                             .cpu_parity_verified = false}) ==
              EnvelopeErrorV1::OutputRejected &&
          rejected.commit() == EnvelopeErrorV1::InvalidState &&
          rejected.published_output_digest() == 0U,
      "accelerator output without CPU parity cannot publish");
}

} // namespace

int main() {
  static_assert(std::is_standard_layout_v<HardwareCapabilityReceiptV1>);
  static_assert(std::is_standard_layout_v<ResourceEnvelopeRequestV1>);
  static_assert(std::is_standard_layout_v<AdaptiveResourceReceiptV1>);
  static_assert(sizeof(HardwareCapabilityReceiptV1) <= 512U);
  static_assert(sizeof(ResourceEnvelopeRequestV1) <= 512U);
  static_assert(sizeof(AdaptiveResourceReceiptV1) <= 512U);
  static_assert(sizeof(DerivedOutputTransactionV1) <= 64U);

  test_cpu_only_consumer_keeps_campaign_contract();
  test_prosumer_candidate_is_bounded_and_not_authoritative();
  test_profile_downgrade_and_host_backpressure_are_deterministic();
  test_capability_and_fallback_negatives();
  test_output_atomicity_and_cancellation();
  test_device_loss_downgrades_and_fences_output();

  if (failures != 0) {
    std::cerr << failures << " adaptive resource envelope test(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "adaptive resource envelope v1 tests passed"
            << " capability_bytes=" << sizeof(HardwareCapabilityReceiptV1)
            << " request_bytes=" << sizeof(ResourceEnvelopeRequestV1)
            << " receipt_bytes=" << sizeof(AdaptiveResourceReceiptV1)
            << " transaction_bytes=" << sizeof(DerivedOutputTransactionV1)
            << '\n';
  return EXIT_SUCCESS;
}
