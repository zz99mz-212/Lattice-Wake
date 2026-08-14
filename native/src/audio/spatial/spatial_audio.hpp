#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace latticewake::audio::spatial {

constexpr std::uint32_t kSpatialAudioContractVersion = 1;
constexpr std::size_t kMaximumSpatialAxes = 12;
constexpr std::size_t kMaximumSubmittedSources = 48;
constexpr std::size_t kMaximumRenderedVoices = 32;
constexpr std::size_t kMaximumFramesPerBlock = 256;
constexpr std::size_t kMaximumOutputChannels = 6;
constexpr std::uint32_t kMinimumSampleRate = 8'000;
constexpr std::uint32_t kMaximumSampleRate = 192'000;
// Metadata can describe a candidate, but this lane intentionally ships no
// SPIR-V audio implementation and therefore cannot select one.
constexpr bool kSpirvSpatialAudioImplemented = false;

enum class LayoutV1 : std::uint8_t {
  Mono = 1,
  Stereo,
  Binaural,
  FirstOrderAmbisonic,
  Surround51,
};

enum class CueKindV1 : std::uint8_t {
  World = 1,
  HiddenAxisThreat,
  PortalDestination,
  CausalArrival,
  TeammateStatus,
  Weather,
};

enum class RenderErrorV1 : std::uint8_t {
  None = 0,
  InvalidContract,
  InvalidListener,
  InvalidDevice,
  InvalidSource,
  MissingCriticalEquivalent,
  CriticalVoiceCapacity,
  Backpressure,
  DeviceLost,
  Cancelled,
};

enum class BackendV1 : std::uint8_t {
  ScalarCpu = 1,
  SpirvCompute,
};

struct AxisSignatureV1 final {
  std::uint64_t axis_id = 0;
  std::uint32_t tone_millihz = 0;
  std::uint16_t interval_millicents = 0;
  std::uint16_t haptic_period_ms = 0;
};

// This is a copied observation record. Coordinates use Q16.16 world units and
// known_axis_mask is the disclosure boundary supplied by observation code.
struct ListenerRecordV1 final {
  std::uint64_t observation_generation = 0;
  std::uint64_t listener_id = 0;
  std::uint64_t schema_id = 0;
  std::uint8_t dimension = 0;
  std::array<std::int32_t, kMaximumSpatialAxes> position_q16{};
  std::uint16_t known_axis_mask = 0;
  std::array<std::uint8_t, 3> visible_axis{};
  std::array<std::int8_t, 3> visible_sign{};
  std::array<AxisSignatureV1, kMaximumSpatialAxes> axis_signatures{};
};

// Source PCM is copied into this fixed record before entering the audio lane.
// No pointer to simulation state or asset storage crosses the render call.
struct SourceRecordV1 final {
  std::uint64_t observation_generation = 0;
  std::uint64_t source_id = 0;
  std::uint64_t event_sequence = 0;
  CueKindV1 kind = CueKindV1::World;
  std::uint8_t priority = 0;
  bool accessibility_critical = false;
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t haptic_pattern_id = 0;
  std::array<std::int32_t, kMaximumSpatialAxes> position_q16{};
  std::uint16_t known_axis_mask = 0;
  std::uint16_t hidden_axis_mask = 0;
  std::uint64_t portal_destination_signature = 0;
  std::uint32_t direct_gain_q15 = 0;
  std::uint16_t occlusion_basis_points = 0;
  std::uint16_t weather_absorption_basis_points = 0;
  std::uint16_t portal_wet_basis_points = 0;
  std::uint16_t causal_delay_frames = 0;
  std::uint16_t frame_count = 0;
  std::array<float, kMaximumFramesPerBlock> mono_samples{};
};

struct SourceBatchV1 final {
  std::size_t source_count = 0;
  std::array<SourceRecordV1, kMaximumSubmittedSources> sources{};
};

struct DeviceFormatV1 final {
  std::uint64_t device_generation = 0;
  std::uint32_t sample_rate = 48'000;
  std::uint16_t frames = 0;
  std::uint8_t voice_budget = 0;
  LayoutV1 layout = LayoutV1::Binaural;
};

struct AccelerationEvidenceV1 final {
  BackendV1 backend = BackendV1::SpirvCompute;
  std::uint32_t contract_version = kSpatialAudioContractVersion;
  std::uint64_t module_digest = 0;
  std::uint64_t measurement_digest = 0;
  std::uint64_t total_path_p95_ns = 0;
  bool capability_present = false;
  bool exact_cpu_parity = false;
  bool measured_benefit = false;
  bool quarantined = true;
};

struct RenderInputV1 final {
  std::uint32_t contract_version = kSpatialAudioContractVersion;
  std::uint64_t observation_generation = 0;
  ListenerRecordV1 listener{};
  SourceBatchV1 sources{};
  DeviceFormatV1 device{};
  AccelerationEvidenceV1 acceleration{};
};

struct SemanticCueV1 final {
  std::uint64_t source_id = 0;
  CueKindV1 kind = CueKindV1::World;
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t haptic_pattern_id = 0;
  std::uint64_t portal_destination_signature = 0;
  std::uint64_t hidden_axis_id = 0;
  std::uint32_t hidden_axis_tone_millihz = 0;
  std::uint16_t hidden_axis_haptic_period_ms = 0;
  std::int8_t visible_octant_x = 0;
  std::int8_t visible_octant_y = 0;
  std::int8_t visible_octant_z = 0;
  bool rendered = false;
  bool voice_stolen = false;
};

struct OperationCountsV1 final {
  std::uint64_t source_records_validated = 0;
  std::uint64_t voice_rank_comparisons = 0;
  std::uint64_t sample_voice_iterations = 0;
  std::uint64_t cancellation_polls = 0;
};

struct RenderOutputV1 final {
  RenderErrorV1 error = RenderErrorV1::None;
  BackendV1 selected_backend = BackendV1::ScalarCpu;
  std::uint64_t device_generation = 0;
  std::uint8_t channel_count = 0;
  std::uint16_t frame_count = 0;
  std::uint8_t rendered_voice_count = 0;
  std::uint8_t stolen_voice_count = 0;
  std::uint8_t semantic_cue_count = 0;
  std::uint32_t pre_limiter_clip_count = 0;
  float peak_absolute_sample = 0.0F;
  std::uint64_t presentation_hash = 0;
  OperationCountsV1 operations{};
  std::array<SemanticCueV1, kMaximumSubmittedSources> semantic_cues{};
  std::array<std::array<float, kMaximumFramesPerBlock>, kMaximumOutputChannels>
      planar_samples{};
};

struct RenderControlV1 final {
  // Optional, caller-owned, and polled at a bounded cadence. A cancellation
  // clears the whole block so partial asynchronous completion is never heard.
  const std::atomic_bool *cancellation_requested = nullptr;
};

class SpatialAudioEngineV1 final {
public:
  SpatialAudioEngineV1() noexcept = default;

  void lose_device(std::uint64_t generation) noexcept;
  [[nodiscard]] bool recover_device(std::uint64_t generation) noexcept;
  [[nodiscard]] std::uint64_t device_generation() const noexcept;
  [[nodiscard]] bool device_available() const noexcept;

  // Deterministic scalar CPU baseline. It performs no dynamic allocation and
  // has O(S * F) hot work under the fixed capacities above.
  [[nodiscard]] RenderErrorV1 render(const RenderInputV1 &input,
                                     const RenderControlV1 &control,
                                     RenderOutputV1 &output) const noexcept;

private:
  std::atomic<std::uint64_t> device_generation_{1};
  std::atomic_bool device_available_{true};
};

[[nodiscard]] std::uint8_t channel_count(LayoutV1 layout) noexcept;
[[nodiscard]] BackendV1
select_backend(const AccelerationEvidenceV1 &evidence) noexcept;

} // namespace latticewake::audio::spatial
