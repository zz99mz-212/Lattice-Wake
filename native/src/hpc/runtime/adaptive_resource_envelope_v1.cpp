#include "hpc/runtime/adaptive_resource_envelope_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::hpc::runtime {
namespace {

[[nodiscard]] constexpr bool valid_profile(HardwareProfileV1 profile) noexcept {
  return profile == HardwareProfileV1::Consumer ||
         profile == HardwareProfileV1::Prosumer;
}

[[nodiscard]] constexpr bool
digest_present(const Digest256V1 &digest) noexcept {
  for (const auto byte : digest) {
    if (byte != 0U) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] constexpr bool checked_add(std::uint64_t left,
                                         std::uint64_t right,
                                         std::uint64_t &output) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  output = left + right;
  return true;
}

[[nodiscard]] bool
request_sum_valid(const ResourceEnvelopeRequestV1 &request) noexcept {
  std::uint64_t host_total = 0U;
  if (!checked_add(request.desired_retained_bytes,
                   request.desired_scratch_bytes, host_total) ||
      !checked_add(host_total, request.desired_staging_bytes, host_total)) {
    return false;
  }
  std::uint64_t all_total = 0U;
  return checked_add(host_total, request.desired_device_bytes, all_total);
}

[[nodiscard]] constexpr std::uint64_t mix(std::uint64_t hash,
                                          std::uint64_t value) noexcept {
  hash ^= value;
  hash *= 1099511628211ULL;
  return hash;
}

[[nodiscard]] std::uint64_t mix_digest(std::uint64_t hash,
                                       const Digest256V1 &digest) noexcept {
  for (const auto byte : digest) {
    hash = mix(hash, byte);
  }
  return hash;
}

[[nodiscard]] std::uint64_t
receipt_digest(const AdaptiveResourceReceiptV1 &receipt) noexcept {
  auto hash = 14695981039346656037ULL;
  hash = mix(hash, receipt.contract_version);
  hash = mix(hash, receipt.request_id);
  hash = mix(hash, static_cast<std::uint8_t>(receipt.requested_profile));
  hash = mix(hash, static_cast<std::uint8_t>(receipt.admitted_profile));
  hash = mix(hash, static_cast<std::uint8_t>(receipt.placement));
  hash = mix(hash, static_cast<std::uint8_t>(receipt.fidelity_tier));
  hash = mix(hash, static_cast<std::uint8_t>(receipt.placement_reason));
  hash = mix_digest(hash, receipt.semantic_contract_digest);
  hash = mix_digest(hash, receipt.campaign_rules_digest);
  hash = mix_digest(hash, receipt.admitted_host_probe_digest);
  hash = mix(hash, receipt.scalar_executor_generation);
  hash = mix_digest(hash, receipt.scalar_implementation_digest);
  hash = mix_digest(hash, receipt.scalar_numerical_contract_digest);
  hash = mix(hash, receipt.admitted_device_generation);
  hash = mix_digest(hash, receipt.admitted_device_identity_digest);
  hash = mix_digest(hash, receipt.admitted_capability_probe_digest);
  hash = mix_digest(hash, receipt.admitted_certification_digest);
  hash = mix_digest(hash, receipt.admitted_cpu_parity_digest);
  hash = mix_digest(hash, receipt.admitted_total_path_measurement_digest);
  hash = mix_digest(hash, receipt.device_loss_event_digest);
  hash = mix(hash, receipt.derived_worker_limit);
  hash = mix(hash, receipt.async_concurrency_limit);
  hash = mix(hash, receipt.presentation_hz_limit);
  hash = mix(hash, receipt.refinement_period_ticks);
  hash = mix(hash, receipt.projection_sample_limit);
  hash = mix(hash, receipt.resident_derived_chunk_limit);
  hash = mix(hash, receipt.retained_byte_limit);
  hash = mix(hash, receipt.scratch_byte_limit);
  hash = mix(hash, receipt.staging_byte_limit);
  hash = mix(hash, receipt.device_byte_limit);
  hash = mix(hash, receipt.full_campaign_mechanics ? 1U : 0U);
  hash = mix(hash, receipt.canonical_cpu_authority_unchanged ? 1U : 0U);
  hash = mix(hash, receipt.topology_and_laws_unchanged ? 1U : 0U);
  hash = mix(hash, receipt.ai_legal_intent_boundary_unchanged ? 1U : 0U);
  return hash;
}

[[nodiscard]] bool
valid_scalar_fallback(const ScalarCpuFallbackReceiptV1 &fallback) noexcept {
  return fallback.contract_version == kAdaptiveResourceEnvelopeVersionV1 &&
         fallback.executor_generation != 0U &&
         fallback.packaged_and_available &&
         digest_present(fallback.implementation_digest) &&
         digest_present(fallback.numerical_contract_digest);
}

[[nodiscard]] bool accelerator_fields_empty(
    const HardwareCapabilityReceiptV1 &capabilities) noexcept {
  return !capabilities.receipt_authenticated && capabilities.vendor_id == 0U &&
         capabilities.device_id == 0U && capabilities.driver_version == 0U &&
         capabilities.api_version == 0U &&
         capabilities.device_generation == 0U &&
         capabilities.device_memory_bytes == 0U &&
         capabilities.compute_queue_count == 0U &&
         !digest_present(capabilities.device_identity_digest) &&
         !digest_present(capabilities.driver_digest) &&
         !digest_present(capabilities.interface_digest) &&
         !digest_present(capabilities.capability_probe_digest) &&
         !digest_present(capabilities.certification_digest) &&
         !digest_present(capabilities.cpu_parity_digest) &&
         !digest_present(capabilities.matched_total_path_measurement_digest);
}

[[nodiscard]] bool exact_accelerator_identity_present(
    const HardwareCapabilityReceiptV1 &capabilities) noexcept {
  return capabilities.receipt_authenticated && capabilities.vendor_id != 0U &&
         capabilities.device_id != 0U && capabilities.driver_version != 0U &&
         capabilities.api_version != 0U &&
         capabilities.device_generation != 0U &&
         capabilities.device_memory_bytes != 0U &&
         capabilities.compute_queue_count != 0U &&
         digest_present(capabilities.device_identity_digest) &&
         digest_present(capabilities.driver_digest) &&
         digest_present(capabilities.interface_digest) &&
         digest_present(capabilities.capability_probe_digest);
}

[[nodiscard]] bool accelerator_evidence_complete(
    const HardwareCapabilityReceiptV1 &capabilities) noexcept {
  return digest_present(capabilities.certification_digest) &&
         digest_present(capabilities.cpu_parity_digest) &&
         digest_present(capabilities.matched_total_path_measurement_digest);
}

[[nodiscard]] constexpr HardwareProfileV1
admitted_profile(const HardwareCapabilityReceiptV1 &capabilities,
                 HardwareProfileV1 requested) noexcept {
  constexpr std::uint64_t kProsumerMinimumHostBytes = 32ULL * kGiBV1;
  if (requested == HardwareProfileV1::Prosumer &&
      capabilities.physical_cpu_cores >= 8U &&
      capabilities.host_memory_bytes >= kProsumerMinimumHostBytes) {
    return HardwareProfileV1::Prosumer;
  }
  return HardwareProfileV1::Consumer;
}

[[nodiscard]] constexpr std::uint32_t
host_worker_limit(const HardwareCapabilityReceiptV1 &capabilities) noexcept {
  if (capabilities.physical_cpu_cores <= 2U) {
    return 1U;
  }
  // Keep two physical cores outside derived work for input, canonical
  // simulation, audio, platform recovery, and the operating system.
  return capabilities.physical_cpu_cores - 2U;
}

[[nodiscard]] constexpr std::uint32_t
doubled_period(std::uint32_t period) noexcept {
  if (period > std::numeric_limits<std::uint32_t>::max() / 2U) {
    return std::numeric_limits<std::uint32_t>::max();
  }
  return period * 2U;
}

} // namespace

NegotiationResultV1 negotiate_adaptive_resource_envelope_v1(
    const HardwareCapabilityReceiptV1 &capabilities,
    const ResourceEnvelopeRequestV1 &request) noexcept {
  NegotiationResultV1 result{};
  if (capabilities.contract_version != kAdaptiveResourceEnvelopeVersionV1 ||
      request.contract_version != kAdaptiveResourceEnvelopeVersionV1) {
    result.error = EnvelopeErrorV1::InvalidVersion;
    return result;
  }
  if (capabilities.physical_cpu_cores == 0U ||
      capabilities.logical_cpu_threads < capabilities.physical_cpu_cores ||
      capabilities.host_memory_bytes == 0U ||
      capabilities.host_available_bytes == 0U ||
      capabilities.host_available_bytes > capabilities.host_memory_bytes ||
      !digest_present(capabilities.host_probe_digest)) {
    result.error = EnvelopeErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  if (capabilities.accelerator_present) {
    if (!exact_accelerator_identity_present(capabilities)) {
      result.error = EnvelopeErrorV1::FakeAcceleratorCapability;
      return result;
    }
  } else if (!accelerator_fields_empty(capabilities)) {
    result.error = EnvelopeErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  if (!valid_profile(request.requested_profile) || request.request_id == 0U ||
      !digest_present(request.semantic_contract_digest) ||
      !digest_present(request.campaign_rules_digest) ||
      request.desired_derived_workers == 0U ||
      request.desired_async_concurrency == 0U ||
      request.desired_presentation_hz == 0U ||
      request.desired_refinement_period_ticks == 0U ||
      request.desired_projection_samples == 0U ||
      request.desired_resident_derived_chunks == 0U) {
    result.error = EnvelopeErrorV1::InvalidRequest;
    return result;
  }
  if (!request_sum_valid(request)) {
    result.error = EnvelopeErrorV1::ArithmeticOverflow;
    return result;
  }
  if (!valid_scalar_fallback(request.scalar_fallback)) {
    result.error = EnvelopeErrorV1::MissingCpuFallback;
    return result;
  }

  auto &receipt = result.receipt;
  receipt.request_id = request.request_id;
  receipt.requested_profile = request.requested_profile;
  receipt.admitted_profile =
      admitted_profile(capabilities, request.requested_profile);
  receipt.fidelity_tier =
      receipt.admitted_profile == HardwareProfileV1::Prosumer
          ? FidelityTierV1::Prosumer
          : FidelityTierV1::Consumer;
  receipt.semantic_contract_digest = request.semantic_contract_digest;
  receipt.campaign_rules_digest = request.campaign_rules_digest;
  receipt.admitted_host_probe_digest = capabilities.host_probe_digest;
  receipt.scalar_executor_generation =
      request.scalar_fallback.executor_generation;
  receipt.scalar_implementation_digest =
      request.scalar_fallback.implementation_digest;
  receipt.scalar_numerical_contract_digest =
      request.scalar_fallback.numerical_contract_digest;

  const auto limits = profile_limits_v1(receipt.admitted_profile);
  receipt.derived_worker_limit =
      std::min({request.desired_derived_workers, limits.maximum_derived_workers,
                host_worker_limit(capabilities)});
  receipt.async_concurrency_limit = std::min({request.desired_async_concurrency,
                                              limits.maximum_async_concurrency,
                                              receipt.derived_worker_limit});
  receipt.presentation_hz_limit =
      std::min(request.desired_presentation_hz, limits.maximum_presentation_hz);
  receipt.refinement_period_ticks =
      std::max(request.desired_refinement_period_ticks,
               limits.minimum_refinement_period_ticks);
  receipt.projection_sample_limit = std::min(request.desired_projection_samples,
                                             limits.maximum_projection_samples);
  receipt.resident_derived_chunk_limit =
      std::min(request.desired_resident_derived_chunks,
               limits.maximum_resident_derived_chunks);
  // host_available_bytes is the probe's already-reserved derived-work budget;
  // allocate it in a stable retained -> scratch -> staging order.
  auto host_remaining = capabilities.host_available_bytes;
  receipt.retained_byte_limit =
      std::min({request.desired_retained_bytes, limits.maximum_retained_bytes,
                host_remaining});
  host_remaining -= receipt.retained_byte_limit;
  receipt.scratch_byte_limit =
      std::min({request.desired_scratch_bytes, limits.maximum_scratch_bytes,
                host_remaining});
  host_remaining -= receipt.scratch_byte_limit;
  receipt.staging_byte_limit =
      std::min({request.desired_staging_bytes, limits.maximum_staging_bytes,
                host_remaining});

  const bool accelerator_requested = request.permit_accelerator_candidate &&
                                     request.desired_device_bytes != 0U;
  if (!accelerator_requested) {
    receipt.placement = PlacementV1::ScalarCpu;
    receipt.placement_reason = PlacementReasonV1::CpuOnlyRequested;
  } else if (!capabilities.accelerator_present) {
    receipt.placement = PlacementV1::ScalarCpu;
    receipt.placement_reason = PlacementReasonV1::NoAccelerator;
  } else if (!accelerator_evidence_complete(capabilities)) {
    receipt.placement = PlacementV1::ScalarCpu;
    receipt.placement_reason = PlacementReasonV1::AcceleratorEvidenceIncomplete;
  } else {
    receipt.placement = PlacementV1::CertifiedAcceleratorCandidate;
    receipt.placement_reason = PlacementReasonV1::AcceleratorCandidateAdmitted;
    receipt.admitted_device_generation = capabilities.device_generation;
    receipt.admitted_device_identity_digest =
        capabilities.device_identity_digest;
    receipt.admitted_capability_probe_digest =
        capabilities.capability_probe_digest;
    receipt.admitted_certification_digest = capabilities.certification_digest;
    receipt.admitted_cpu_parity_digest = capabilities.cpu_parity_digest;
    receipt.admitted_total_path_measurement_digest =
        capabilities.matched_total_path_measurement_digest;
    receipt.device_byte_limit =
        std::min({request.desired_device_bytes, limits.maximum_device_bytes,
                  capabilities.device_memory_bytes});
  }
  receipt.receipt_digest = receipt_digest(receipt);
  return result;
}

NegotiationResultV1
downgrade_after_device_loss_v1(const AdaptiveResourceReceiptV1 &prior,
                               const DeviceLossEventV1 &event) noexcept {
  NegotiationResultV1 result{};
  if (prior.contract_version != kAdaptiveResourceEnvelopeVersionV1 ||
      event.contract_version != kAdaptiveResourceEnvelopeVersionV1) {
    result.error = EnvelopeErrorV1::InvalidVersion;
    return result;
  }
  if (prior.receipt_digest == 0U ||
      prior.receipt_digest != receipt_digest(prior) ||
      prior.placement != PlacementV1::CertifiedAcceleratorCandidate) {
    result.error = EnvelopeErrorV1::InvalidState;
    return result;
  }
  if (event.request_id != prior.request_id ||
      event.prior_receipt_digest != prior.receipt_digest ||
      event.device_generation != prior.admitted_device_generation ||
      !digest_present(event.event_digest)) {
    result.error = EnvelopeErrorV1::StaleDeviceLoss;
    return result;
  }

  auto &receipt = result.receipt;
  receipt = prior;
  receipt.placement = PlacementV1::ScalarCpu;
  receipt.fidelity_tier = FidelityTierV1::Safe;
  receipt.placement_reason = PlacementReasonV1::DeviceLostCpuFallback;
  receipt.admitted_device_generation = 0U;
  receipt.admitted_device_identity_digest = {};
  receipt.admitted_capability_probe_digest = {};
  receipt.admitted_certification_digest = {};
  receipt.admitted_cpu_parity_digest = {};
  receipt.admitted_total_path_measurement_digest = {};
  receipt.device_loss_event_digest = event.event_digest;
  receipt.device_byte_limit = 0U;
  receipt.async_concurrency_limit = 1U;
  receipt.refinement_period_ticks =
      doubled_period(prior.refinement_period_ticks);
  receipt.projection_sample_limit =
      std::max(1U, prior.projection_sample_limit / 2U);
  receipt.resident_derived_chunk_limit =
      std::max(1U, prior.resident_derived_chunk_limit / 2U);
  receipt.staging_byte_limit = prior.staging_byte_limit / 2U;
  receipt.receipt_digest = receipt_digest(receipt);
  return result;
}

EnvelopeErrorV1
DerivedOutputTransactionV1::begin(const AdaptiveResourceReceiptV1 &receipt,
                                  std::uint64_t output_generation) noexcept {
  if (state_ != OutputTransactionStateV1::Empty || output_generation == 0U ||
      receipt.request_id == 0U || receipt.receipt_digest == 0U ||
      receipt.receipt_digest != receipt_digest(receipt) ||
      !receipt.full_campaign_mechanics ||
      !receipt.canonical_cpu_authority_unchanged ||
      !receipt.topology_and_laws_unchanged ||
      !receipt.ai_legal_intent_boundary_unchanged) {
    return EnvelopeErrorV1::InvalidState;
  }
  state_ = OutputTransactionStateV1::Running;
  placement_ = receipt.placement;
  request_id_ = receipt.request_id;
  receipt_digest_ = receipt.receipt_digest;
  output_generation_ = output_generation;
  candidate_output_digest_ = 0U;
  published_output_digest_ = 0U;
  return EnvelopeErrorV1::None;
}

EnvelopeErrorV1 DerivedOutputTransactionV1::request_cancel(
    CancellationReasonV1 reason) noexcept {
  if (state_ != OutputTransactionStateV1::Running ||
      (reason != CancellationReasonV1::Caller &&
       reason != CancellationReasonV1::Deadline &&
       reason != CancellationReasonV1::DeviceLoss)) {
    return EnvelopeErrorV1::InvalidState;
  }
  cancellation_reason_ = reason;
  candidate_output_digest_ = 0U;
  state_ = OutputTransactionStateV1::CancelRequested;
  return EnvelopeErrorV1::None;
}

EnvelopeErrorV1 DerivedOutputTransactionV1::acknowledge_cancel() noexcept {
  if (state_ != OutputTransactionStateV1::CancelRequested) {
    return EnvelopeErrorV1::InvalidState;
  }
  candidate_output_digest_ = 0U;
  state_ = OutputTransactionStateV1::CancelAcknowledged;
  return EnvelopeErrorV1::None;
}

EnvelopeErrorV1 DerivedOutputTransactionV1::settle_cancelled() noexcept {
  if (state_ != OutputTransactionStateV1::CancelAcknowledged) {
    return EnvelopeErrorV1::InvalidState;
  }
  candidate_output_digest_ = 0U;
  published_output_digest_ = 0U;
  state_ = OutputTransactionStateV1::SettledCancelled;
  return EnvelopeErrorV1::None;
}

EnvelopeErrorV1 DerivedOutputTransactionV1::settle(
    const OutputCompletionV1 &completion) noexcept {
  if (state_ != OutputTransactionStateV1::Running) {
    return EnvelopeErrorV1::InvalidState;
  }
  const bool parity_required =
      placement_ == PlacementV1::CertifiedAcceleratorCandidate;
  if (completion.candidate_output_digest == 0U ||
      !completion.output_validated ||
      (parity_required && !completion.cpu_parity_verified)) {
    candidate_output_digest_ = 0U;
    state_ = OutputTransactionStateV1::SettledRejected;
    return EnvelopeErrorV1::OutputRejected;
  }
  candidate_output_digest_ = completion.candidate_output_digest;
  state_ = OutputTransactionStateV1::SettledValid;
  return EnvelopeErrorV1::None;
}

EnvelopeErrorV1 DerivedOutputTransactionV1::commit() noexcept {
  if (state_ != OutputTransactionStateV1::SettledValid ||
      candidate_output_digest_ == 0U || published_output_digest_ != 0U) {
    return EnvelopeErrorV1::InvalidState;
  }
  published_output_digest_ = candidate_output_digest_;
  candidate_output_digest_ = 0U;
  state_ = OutputTransactionStateV1::Committed;
  return EnvelopeErrorV1::None;
}

} // namespace latticewake::hpc::runtime
