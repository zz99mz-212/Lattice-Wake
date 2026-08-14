#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::hpc::runtime {

constexpr std::uint32_t kAdaptiveResourceEnvelopeVersionV1 = 1U;
constexpr std::uint64_t kMiBV1 = 1024ULL * 1024ULL;
constexpr std::uint64_t kGiBV1 = 1024ULL * kMiBV1;

using Digest256V1 = std::array<std::uint8_t, 32>;

enum class HardwareProfileV1 : std::uint8_t {
  Consumer = 1,
  Prosumer,
};

enum class PlacementV1 : std::uint8_t {
  ScalarCpu = 1,
  CertifiedAcceleratorCandidate,
};

enum class FidelityTierV1 : std::uint8_t {
  Safe = 1,
  Consumer,
  Prosumer,
};

enum class PlacementReasonV1 : std::uint8_t {
  CpuOnlyRequested = 1,
  NoAccelerator,
  AcceleratorEvidenceIncomplete,
  AcceleratorCandidateAdmitted,
  DeviceLostCpuFallback,
};

enum class EnvelopeErrorV1 : std::uint8_t {
  None = 0,
  InvalidVersion,
  InvalidRequest,
  InvalidCapabilityReceipt,
  FakeAcceleratorCapability,
  MissingCpuFallback,
  ArithmeticOverflow,
  StaleDeviceLoss,
  InvalidState,
  OutputRejected,
};

struct ProfileLimitsV1 final {
  std::uint32_t maximum_derived_workers = 1U;
  std::uint32_t maximum_async_concurrency = 1U;
  std::uint32_t maximum_presentation_hz = 60U;
  std::uint32_t minimum_refinement_period_ticks = 1U;
  std::uint32_t maximum_projection_samples = 1U;
  std::uint32_t maximum_resident_derived_chunks = 1U;
  std::uint64_t maximum_retained_bytes = 0U;
  std::uint64_t maximum_scratch_bytes = 0U;
  std::uint64_t maximum_staging_bytes = 0U;
  std::uint64_t maximum_device_bytes = 0U;
};

[[nodiscard]] constexpr ProfileLimitsV1
profile_limits_v1(HardwareProfileV1 profile) noexcept {
  if (profile == HardwareProfileV1::Prosumer) {
    return ProfileLimitsV1{
        .maximum_derived_workers = 12U,
        .maximum_async_concurrency = 6U,
        .maximum_presentation_hz = 144U,
        .minimum_refinement_period_ticks = 1U,
        .maximum_projection_samples = 256U,
        .maximum_resident_derived_chunks = 128U,
        .maximum_retained_bytes = 768ULL * kMiBV1,
        .maximum_scratch_bytes = 256ULL * kMiBV1,
        .maximum_staging_bytes = 128ULL * kMiBV1,
        .maximum_device_bytes = 4ULL * kGiBV1,
    };
  }
  return ProfileLimitsV1{
      .maximum_derived_workers = 4U,
      .maximum_async_concurrency = 2U,
      .maximum_presentation_hz = 60U,
      .minimum_refinement_period_ticks = 4U,
      .maximum_projection_samples = 64U,
      .maximum_resident_derived_chunks = 32U,
      .maximum_retained_bytes = 256ULL * kMiBV1,
      .maximum_scratch_bytes = 64ULL * kMiBV1,
      .maximum_staging_bytes = 32ULL * kMiBV1,
      .maximum_device_bytes = 512ULL * kMiBV1,
  };
}

struct ScalarCpuFallbackReceiptV1 final {
  std::uint32_t contract_version = kAdaptiveResourceEnvelopeVersionV1;
  std::uint32_t executor_generation = 0U;
  Digest256V1 implementation_digest{};
  Digest256V1 numerical_contract_digest{};
  bool packaged_and_available = false;
};

// Capability data is non-authoritative probe input. Exact identities are kept
// in the receipt so a caller can bind later E4 measurements to one device.
struct HardwareCapabilityReceiptV1 final {
  std::uint32_t contract_version = kAdaptiveResourceEnvelopeVersionV1;
  std::uint32_t physical_cpu_cores = 0U;
  std::uint32_t logical_cpu_threads = 0U;
  std::uint64_t host_memory_bytes = 0U;
  std::uint64_t host_available_bytes = 0U;
  Digest256V1 host_probe_digest{};

  bool accelerator_present = false;
  bool receipt_authenticated = false;
  std::uint32_t vendor_id = 0U;
  std::uint32_t device_id = 0U;
  std::uint32_t driver_version = 0U;
  std::uint32_t api_version = 0U;
  std::uint64_t device_generation = 0U;
  std::uint64_t device_memory_bytes = 0U;
  std::uint32_t compute_queue_count = 0U;
  Digest256V1 device_identity_digest{};
  Digest256V1 driver_digest{};
  Digest256V1 interface_digest{};
  Digest256V1 capability_probe_digest{};

  // These digests describe prerequisite evidence only. This E1 policy does
  // not create performance, parity, or device support evidence itself.
  Digest256V1 certification_digest{};
  Digest256V1 cpu_parity_digest{};
  Digest256V1 matched_total_path_measurement_digest{};
};

struct ResourceEnvelopeRequestV1 final {
  std::uint32_t contract_version = kAdaptiveResourceEnvelopeVersionV1;
  std::uint64_t request_id = 0U;
  HardwareProfileV1 requested_profile = HardwareProfileV1::Consumer;
  Digest256V1 semantic_contract_digest{};
  Digest256V1 campaign_rules_digest{};
  ScalarCpuFallbackReceiptV1 scalar_fallback{};

  bool permit_accelerator_candidate = false;
  std::uint32_t desired_derived_workers = 1U;
  std::uint32_t desired_async_concurrency = 1U;
  std::uint32_t desired_presentation_hz = 60U;
  std::uint32_t desired_refinement_period_ticks = 4U;
  std::uint32_t desired_projection_samples = 1U;
  std::uint32_t desired_resident_derived_chunks = 1U;
  std::uint64_t desired_retained_bytes = 0U;
  std::uint64_t desired_scratch_bytes = 0U;
  std::uint64_t desired_staging_bytes = 0U;
  std::uint64_t desired_device_bytes = 0U;
};

// This receipt has no topology, laws, commands, actor state, RNG, or campaign
// outcome fields. It may govern only derived fidelity and resource placement.
struct AdaptiveResourceReceiptV1 final {
  std::uint32_t contract_version = kAdaptiveResourceEnvelopeVersionV1;
  std::uint64_t request_id = 0U;
  HardwareProfileV1 requested_profile = HardwareProfileV1::Consumer;
  HardwareProfileV1 admitted_profile = HardwareProfileV1::Consumer;
  PlacementV1 placement = PlacementV1::ScalarCpu;
  FidelityTierV1 fidelity_tier = FidelityTierV1::Safe;
  PlacementReasonV1 placement_reason = PlacementReasonV1::CpuOnlyRequested;

  Digest256V1 semantic_contract_digest{};
  Digest256V1 campaign_rules_digest{};
  Digest256V1 admitted_host_probe_digest{};
  std::uint32_t scalar_executor_generation = 0U;
  Digest256V1 scalar_implementation_digest{};
  Digest256V1 scalar_numerical_contract_digest{};
  std::uint64_t admitted_device_generation = 0U;
  Digest256V1 admitted_device_identity_digest{};
  Digest256V1 admitted_capability_probe_digest{};
  Digest256V1 admitted_certification_digest{};
  Digest256V1 admitted_cpu_parity_digest{};
  Digest256V1 admitted_total_path_measurement_digest{};
  Digest256V1 device_loss_event_digest{};

  std::uint32_t derived_worker_limit = 1U;
  std::uint32_t async_concurrency_limit = 1U;
  std::uint32_t presentation_hz_limit = 60U;
  std::uint32_t refinement_period_ticks = 4U;
  std::uint32_t projection_sample_limit = 1U;
  std::uint32_t resident_derived_chunk_limit = 1U;
  std::uint64_t retained_byte_limit = 0U;
  std::uint64_t scratch_byte_limit = 0U;
  std::uint64_t staging_byte_limit = 0U;
  std::uint64_t device_byte_limit = 0U;

  bool full_campaign_mechanics = true;
  bool canonical_cpu_authority_unchanged = true;
  bool topology_and_laws_unchanged = true;
  bool ai_legal_intent_boundary_unchanged = true;
  std::uint64_t receipt_digest = 0U;
};

struct NegotiationResultV1 final {
  EnvelopeErrorV1 error = EnvelopeErrorV1::None;
  AdaptiveResourceReceiptV1 receipt{};
};

struct DeviceLossEventV1 final {
  std::uint32_t contract_version = kAdaptiveResourceEnvelopeVersionV1;
  std::uint64_t request_id = 0U;
  std::uint64_t prior_receipt_digest = 0U;
  std::uint64_t device_generation = 0U;
  Digest256V1 event_digest{};
};

[[nodiscard]] NegotiationResultV1 negotiate_adaptive_resource_envelope_v1(
    const HardwareCapabilityReceiptV1 &capabilities,
    const ResourceEnvelopeRequestV1 &request) noexcept;

[[nodiscard]] NegotiationResultV1
downgrade_after_device_loss_v1(const AdaptiveResourceReceiptV1 &prior,
                               const DeviceLossEventV1 &event) noexcept;

enum class OutputTransactionStateV1 : std::uint8_t {
  Empty = 0,
  Running,
  CancelRequested,
  CancelAcknowledged,
  SettledValid,
  SettledRejected,
  SettledCancelled,
  Committed,
};

enum class CancellationReasonV1 : std::uint8_t {
  Caller = 1,
  Deadline,
  DeviceLoss,
};

struct OutputCompletionV1 final {
  std::uint64_t candidate_output_digest = 0U;
  bool output_validated = false;
  bool cpu_parity_verified = false;
};

// Publication is deliberately a two-phase, derived-output-only transaction.
// Cancellation and rejection clear the candidate, so no partial output can be
// observed through published_output_digest().
class DerivedOutputTransactionV1 final {
public:
  [[nodiscard]] EnvelopeErrorV1 begin(const AdaptiveResourceReceiptV1 &receipt,
                                      std::uint64_t output_generation) noexcept;
  [[nodiscard]] EnvelopeErrorV1
  request_cancel(CancellationReasonV1 reason) noexcept;
  [[nodiscard]] EnvelopeErrorV1 acknowledge_cancel() noexcept;
  [[nodiscard]] EnvelopeErrorV1 settle_cancelled() noexcept;
  [[nodiscard]] EnvelopeErrorV1
  settle(const OutputCompletionV1 &completion) noexcept;
  [[nodiscard]] EnvelopeErrorV1 commit() noexcept;

  [[nodiscard]] OutputTransactionStateV1 state() const noexcept {
    return state_;
  }
  [[nodiscard]] std::uint64_t request_id() const noexcept {
    return request_id_;
  }
  [[nodiscard]] std::uint64_t output_generation() const noexcept {
    return output_generation_;
  }
  [[nodiscard]] std::uint64_t published_output_digest() const noexcept {
    return published_output_digest_;
  }
  [[nodiscard]] CancellationReasonV1 cancellation_reason() const noexcept {
    return cancellation_reason_;
  }

private:
  OutputTransactionStateV1 state_ = OutputTransactionStateV1::Empty;
  CancellationReasonV1 cancellation_reason_ = CancellationReasonV1::Caller;
  PlacementV1 placement_ = PlacementV1::ScalarCpu;
  std::uint64_t request_id_ = 0U;
  std::uint64_t receipt_digest_ = 0U;
  std::uint64_t output_generation_ = 0U;
  std::uint64_t candidate_output_digest_ = 0U;
  std::uint64_t published_output_digest_ = 0U;
};

static_assert(std::is_trivially_copyable_v<HardwareCapabilityReceiptV1>);
static_assert(std::is_trivially_copyable_v<ResourceEnvelopeRequestV1>);
static_assert(std::is_trivially_copyable_v<AdaptiveResourceReceiptV1>);
static_assert(std::is_trivially_copyable_v<DerivedOutputTransactionV1>);

} // namespace latticewake::hpc::runtime
