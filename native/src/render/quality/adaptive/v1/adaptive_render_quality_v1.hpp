#pragma once

#include "platform/lpal/capability_v1.hpp"
#include "platform/lpal/device_v1.hpp"
#include "platform/lpal/memory_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::render::quality::adaptive::v1 {

inline constexpr std::uint32_t kAdaptiveRenderQualityContractV1 = 1U;
inline constexpr std::size_t kMaximumFrameTimingSamplesV1 = 16U;
inline constexpr std::uint32_t kQualityPermyriadV1 = 10'000U;
inline constexpr std::uint32_t kMinimumResolutionScalePermyriadV1 = 2'500U;

enum class QualityErrorV1 : std::uint8_t {
  None = 0,
  InvalidVersion,
  InvalidCapabilityReceipt,
  UnauthenticatedReceipt,
  InvalidDeviceState,
  InvalidMemoryReceipt,
  InvalidTarget,
  InvalidTimingWindow,
  InvalidUserMaxima,
  InvalidAccessibilityRequirements,
  InvalidEvent,
  ArithmeticOverflow,
  Cancelled,
};

enum class MemoryPressureV1 : std::uint8_t {
  Normal = 0,
  Warning,
  Critical,
};

enum class ThermalPressureV1 : std::uint8_t {
  Nominal = 0,
  Warm,
  Hot,
};

enum class PresentationPathV1 : std::uint8_t {
  ScalarCpu = 1,
  VulkanCandidate,
};

enum class PlanReasonV1 : std::uint8_t {
  MeasuredSteadyState = 1,
  UnknownTimingSafeStart,
  TimingPressure,
  MemoryPressure,
  ThermalPressure,
  DeviceLossCpuFallback,
  DeviceRecoveryWarmup,
};

// This value binds an already validated LPAL capability receipt to the exact
// LPAL memory and device-generation observations used by this policy. It is
// evidence input only and has no simulation authority.
struct AuthenticatedLpalReceiptV1 final {
  std::uint32_t contract_version{kAdaptiveRenderQualityContractV1};
  platform::lpal::CapabilityValidationV1 capability_validation{};
  platform::lpal::MemoryBudgetV1 memory_budget{};
  platform::lpal::MemoryReceiptV1 memory{};
  platform::lpal::DeviceStateV1 device_state{
      platform::lpal::DeviceStateV1::CpuSafe};
  std::uint64_t device_generation{1U};
  std::uint64_t memory_receipt_hash{};
  // Supplied by the LPAL producer. This E1 policy records but does not invent
  // the authentication authority.
  std::uint64_t authentication_digest{};
};

struct FrameTimingWindowV1 final {
  std::uint32_t contract_version{kAdaptiveRenderQualityContractV1};
  std::uint32_t sample_count{};
  std::uint32_t measured_resolution_scale_permyriad{kQualityPermyriadV1};
  std::array<std::uint64_t, kMaximumFrameTimingSamplesV1> cpu_frame_ns{};
  std::array<std::uint64_t, kMaximumFrameTimingSamplesV1> gpu_frame_ns{};
};

struct DisplayTargetV1 final {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t refresh_hz{60U};
};

// These are player preferences and presentation maxima, never gameplay caps.
// Byte maxima are further narrowed by measured LPAL headroom.
struct UserPresentationMaximaV1 final {
  std::uint32_t maximum_resolution_scale_permyriad{kQualityPermyriadV1};
  std::uint32_t maximum_frame_rate_hz{60U};
  std::uint32_t maximum_geometry_detail_per_record{1'024U};
  std::uint64_t maximum_geometry_bytes{64U * 1024U * 1024U};
  std::uint64_t maximum_texture_bytes{256U * 1024U * 1024U};
  std::uint32_t maximum_lighting_samples_per_pixel{32U};
  std::uint32_t maximum_shadow_samples_per_pixel{16U};
  std::uint64_t maximum_shadow_bytes{128U * 1024U * 1024U};
  std::uint32_t maximum_volumetric_samples_per_pixel{16U};
  std::uint32_t maximum_temporal_history_frames{8U};
  std::uint64_t maximum_temporal_bytes{128U * 1024U * 1024U};
  std::uint32_t maximum_particles_per_emitter{4'096U};
  std::uint32_t maximum_streaming_resident_chunks{256U};
  std::uint64_t maximum_streaming_bytes{512U * 1024U * 1024U};
  std::uint64_t streaming_chunk_bytes{4U * 1024U * 1024U};
  std::uint32_t minimum_memory_headroom_permyriad{2'000U};
};

struct AccessibilityRequirementsV1 final {
  bool preserve_critical_cue_geometry{true};
  bool patterned_critical_signals{true};
  bool text_equivalents{true};
  bool reduced_motion{};
  bool photosensitive_mode{};
  std::uint32_t minimum_critical_cue_pixels{2U};
};

struct PresentationEventsV1 final {
  MemoryPressureV1 memory_pressure{MemoryPressureV1::Normal};
  ThermalPressureV1 thermal_pressure{ThermalPressureV1::Nominal};
  bool device_lost{};
  std::uint64_t event_sequence{};
  std::uint64_t affected_device_generation{};
  std::uint64_t event_digest{};
};

struct AdaptiveQualityInputV1 final {
  std::uint32_t contract_version{kAdaptiveRenderQualityContractV1};
  std::uint64_t request_id{};
  // Correlation only. It is copied verbatim and never interpreted.
  std::uint64_t canonical_gameplay_digest{};
  DisplayTargetV1 display{};
  FrameTimingWindowV1 timings{};
  UserPresentationMaximaV1 user_maxima{};
  AccessibilityRequirementsV1 accessibility{};
  PresentationEventsV1 events{};
};

struct PresentationPlanV1 final {
  std::uint32_t contract_version{kAdaptiveRenderQualityContractV1};
  std::uint64_t plan_generation{};
  PresentationPathV1 path{PresentationPathV1::ScalarCpu};
  PlanReasonV1 reason{PlanReasonV1::UnknownTimingSafeStart};

  std::uint32_t resolution_scale_permyriad{kMinimumResolutionScalePermyriadV1};
  std::uint32_t render_width{};
  std::uint32_t render_height{};
  std::uint32_t geometry_detail_per_record{1U};
  std::uint64_t geometry_byte_budget{};
  std::uint64_t texture_byte_budget{};
  std::uint32_t lighting_samples_per_pixel{1U};
  std::uint32_t shadow_samples_per_pixel{};
  std::uint64_t shadow_byte_budget{};
  std::uint32_t volumetric_samples_per_pixel{};
  std::uint32_t temporal_history_frames{};
  std::uint64_t temporal_byte_budget{};
  std::uint32_t particles_per_emitter{};

  std::uint32_t presentation_hz{30U};
  std::uint64_t frame_interval_ns{};
  std::uint64_t frame_deadline_ns{};
  std::uint32_t refinement_period_frames{8U};
  std::uint32_t streaming_resident_chunks{1U};
  std::uint64_t streaming_byte_budget{};
  std::uint64_t streaming_chunk_bytes{};
  std::uint64_t streaming_upload_bytes_per_frame{};
  std::uint64_t reserved_memory_headroom_bytes{};
  std::uint64_t presentation_memory_budget{};

  bool chunked_refinement{true};
  bool graceful_cpu_fallback{true};
  bool preserve_critical_cue_geometry{true};
  bool patterned_critical_signals{true};
  bool text_equivalents{true};
  bool reduced_motion{};
  bool photosensitive_mode{};
  std::uint32_t minimum_critical_cue_pixels{2U};

  // These invariants are receipt assertions, not configurable switches.
  bool full_identical_game{true};
  bool canonical_simulation_unchanged{true};
  bool topology_and_actor_count_unchanged{true};
  bool legal_intents_ai_physics_unchanged{true};
  bool save_replay_unchanged{true};
};

// Exact noncanonical evidence for one committed presentation plan.
struct AdaptiveQualityReceiptV1 final {
  std::uint32_t contract_version{kAdaptiveRenderQualityContractV1};
  std::uint64_t request_id{};
  std::uint64_t canonical_gameplay_digest{};
  std::uint64_t capability_receipt_hash{};
  std::uint64_t memory_receipt_hash{};
  std::uint64_t lpal_authentication_digest{};
  std::uint64_t device_generation{};
  std::uint64_t timing_window_hash{};
  std::uint64_t input_requirements_hash{};
  std::uint64_t event_digest{};
  std::uint64_t plan_digest{};
  std::uint64_t receipt_digest{};
  bool noncanonical_presentation_only{true};
};

using CancelQueryV1 = bool (*)(void *) noexcept;
struct CancellationViewV1 final {
  CancelQueryV1 query{};
  void *context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

struct AdaptiveQualityResultV1 final {
  QualityErrorV1 error{QualityErrorV1::None};
  PresentationPlanV1 plan{};
  AdaptiveQualityReceiptV1 receipt{};

  [[nodiscard]] bool ok() const noexcept {
    return error == QualityErrorV1::None;
  }
};

[[nodiscard]] std::uint64_t hash_memory_receipt_v1(
    const platform::lpal::MemoryBudgetV1 &budget,
    const platform::lpal::MemoryReceiptV1 &receipt) noexcept;

// Stateful hysteresis is presentation-local. update() constructs a candidate
// entirely in local storage and commits state only after its final cancellation
// fence, so cancellation cannot publish a partial plan.
class AdaptiveRenderQualityPolicyV1 final {
public:
  [[nodiscard]] AdaptiveQualityResultV1 update(
      const platform::lpal::CapabilityReceiptV1 &capability,
      const AuthenticatedLpalReceiptV1 &lpal,
      const AdaptiveQualityInputV1 &input,
      CancellationViewV1 cancellation = {}) noexcept;

  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  [[nodiscard]] std::uint64_t committed_plan_digest() const noexcept {
    return committed_plan_digest_;
  }
  [[nodiscard]] std::uint64_t committed_generation() const noexcept {
    return plan_generation_;
  }

private:
  bool initialized_{};
  std::uint8_t overload_streak_{};
  std::uint8_t recovery_streak_{};
  std::uint8_t device_recovery_streak_{};
  std::uint32_t committed_quality_permyriad_{
      kMinimumResolutionScalePermyriadV1};
  std::uint64_t plan_generation_{};
  std::uint64_t lost_device_generation_{};
  std::uint64_t last_event_sequence_{};
  std::uint64_t committed_plan_digest_{};
  PresentationPlanV1 committed_plan_{};
  AdaptiveQualityReceiptV1 committed_receipt_{};
};

static_assert(std::is_standard_layout_v<FrameTimingWindowV1>);
static_assert(std::is_standard_layout_v<PresentationPlanV1>);
static_assert(std::is_standard_layout_v<AdaptiveQualityReceiptV1>);

} // namespace latticewake::render::quality::adaptive::v1
