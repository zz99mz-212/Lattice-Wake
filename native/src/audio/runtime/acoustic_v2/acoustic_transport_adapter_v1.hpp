#pragma once

// Proposal-only, source-local audio transport adapter.  It turns copied,
// already-admitted *phonon* observations into bounded presentation
// descriptors.  It neither makes PCM, owns a device, advances a universe, nor
// mints a simulation, law, material, or observation authority.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "physics/transport/acoustics/v2/acoustic_law_transport_v2.hpp"

namespace latticewake::audio::runtime::acoustic_v2 {

namespace acoustic = latticewake::physics::transport::acoustics::v2;

inline constexpr std::uint32_t kAcousticTransportAdapterVersionV1 = 1;
inline constexpr std::size_t kMaximumDescriptorsV1 = acoustic::kMaximumResultsV2;
inline constexpr std::uint64_t kMaximumWorkUnitsV1 =
    static_cast<std::uint64_t>(acoustic::kMaximumPathsV2) *
    static_cast<std::uint64_t>(acoustic::kMaximumStepsV2) *
    static_cast<std::uint64_t>(acoustic::kMaximumBandsV2);
// The owning-target O2 `-fstack-usage` gate is 2 KiB.  Bulk mutable state is
// instead caller-supplied through AcousticTransportAdapterScratchV1.
inline constexpr std::size_t kMaximumAdapterStackBytesV1 = 2U * 1024U;

// These remain distinct throughout the boundary.  This adapter accepts only
// ordinary acoustic phonons; photons belong to a separately admitted visual /
// electromagnetic consumer and are never silently sonified here.
enum class UniverseCarrierV1 : std::uint8_t { Phonon = 1, Photon = 2 };

enum class DescriptorPresentationV1 : std::uint8_t {
  Spatial = 1,
  AudioFirstScalarFallback = 2,
};

enum class AcousticTransportAdapterStatusV1 : std::uint8_t {
  Ready = 0,
  Cancelled,
  MissingTrustedAuthority,
  RejectedByTrustedAuthority,
  UnsupportedVersion,
  InvalidWitness,
  PhotonNotAccepted,
  InvalidAcousticAdmission,
  InvalidObservation,
  TransportRevalidationFailed,
  InvalidSparsePath,
  MissingMedium,
  EnergyNotConserved,
  WorkBudgetExceeded,
  MissingAccessibilityEquivalent,
  ArithmeticOverflow,
};

// A copied binding produced by an authority outside this directory.  The
// adapter only compares it with the supplied immutable v2 records and passes
// it to the injected verifier; it has no issuer/seal/mint operation.
struct AdmittedWaveObservationV1 final {
  std::uint32_t contract_version = kAcousticTransportAdapterVersionV1;
  std::uint32_t structure_size = 0;
  UniverseCarrierV1 carrier = static_cast<UniverseCarrierV1>(0);
  std::array<std::uint8_t, 7> reserved{};
  std::uint64_t observation_receipt_id = 0;
  std::uint64_t observation_authority_receipt_id = 0;
  std::uint64_t observation_authority_digest = 0;
  std::uint64_t source_snapshot_id = 0;
  std::uint64_t issued_tick = 0;
  std::uint64_t context_digest = 0;
  std::uint64_t acoustic_admission_digest = 0;
  std::uint64_t observation_digest = 0;
};

struct AccessibilityAudioFirstV1 final {
  // If spatialization is unavailable, output remains a bounded scalar
  // descriptor with these equivalent cues rather than suppressing the event.
  bool spatialization_available = true;
  bool audio_first_enabled = false;
  std::array<std::uint8_t, 6> reserved{};
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t haptic_pattern_id = 0;
};

struct TrustedAdmissionRequestV1 final {
  const AdmittedWaveObservationV1* wave = nullptr;
  const acoustic::AcousticTransportContextV2* context = nullptr;
  const acoustic::ContextAdmissionV2* acoustic_admission = nullptr;
  const acoustic::AcousticEmissionV2* emission = nullptr;
  const acoustic::AcousticPathBatchV2* paths = nullptr;
  const acoustic::AcousticObservationBatchV2* observations = nullptr;
};

// Production composition supplies a read-only authority handle and a pure
// verifier.  A null/malformed verifier fails closed.  The signature has only
// const input pointers, and the adapter never exposes its output to it.
using TrustedAdmissionVerifierV1 = bool (*)(
    const void* immutable_authority,
    const TrustedAdmissionRequestV1& request) noexcept;

struct TrustedObservationAuthorityV1 final {
  std::uint32_t contract_version = kAcousticTransportAdapterVersionV1;
  std::uint32_t reserved = 0;
  const void* immutable_authority = nullptr;
  TrustedAdmissionVerifierV1 verify = nullptr;
};

struct AcousticTransportAdapterInputV1 final {
  AdmittedWaveObservationV1 wave{};
  const acoustic::AcousticTransportContextV2* context = nullptr;
  const acoustic::ContextAdmissionV2* acoustic_admission = nullptr;
  const acoustic::AcousticEmissionV2* emission = nullptr;
  const acoustic::AcousticPathBatchV2* paths = nullptr;
  const acoustic::AcousticObservationBatchV2* observations = nullptr;
  AccessibilityAudioFirstV1 accessibility{};
};

using PreCommitCancellationDelegateV1 = void (*)(void* context) noexcept;

struct AcousticTransportAdapterControlV1 final {
  const std::atomic_bool* cancellation_requested = nullptr;
  // Zero selects the finite contract cap, never an unbounded mode.
  std::uint64_t maximum_work_units = 0;
  // Test/scheduler seam invoked only after a successful v2 replay and before
  // any descriptor transaction can commit.  It supplies deterministic
  // in-flight cancellation testing without granting output access.
  PreCommitCancellationDelegateV1 pre_commit_cancellation_delegate = nullptr;
  void* pre_commit_cancellation_context = nullptr;
};

// All large, mutable staging is explicitly supplied by the caller.  The
// adapter never places a 256-descriptor candidate or v2 result batch on a
// production frame.  Every location is expendable until the final output copy.
struct AcousticTransportPathSummaryV1 final {
  std::uint64_t distance_q32 = 0;
  std::uint64_t source_medium_id = 0;
  std::uint64_t arrival_medium_id = 0;
  std::uint64_t source_material_evolution_receipt_id = 0;
  std::uint64_t arrival_material_evolution_receipt_id = 0;
  std::uint64_t source_decay_law_head = 0;
  std::uint64_t arrival_decay_law_head = 0;
  std::uint64_t source_decay_state_digest = 0;
  std::uint64_t arrival_decay_state_digest = 0;
  std::uint64_t source_material_age_attoseconds = 0;
  std::uint64_t arrival_material_age_attoseconds = 0;
  std::uint8_t half_twists = 0;
  bool phase_conjugated = false;
  std::array<std::uint8_t, 6> reserved{};
};

struct SpatialAcousticTransportDescriptorV1 final {
  std::uint64_t observation_receipt_id = 0;
  std::uint64_t source_snapshot_id = 0;
  std::uint64_t path_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t observer_node_id = 0;
  std::uint64_t source_medium_id = 0;
  std::uint64_t arrival_medium_id = 0;
  std::uint64_t source_material_evolution_receipt_id = 0;
  std::uint64_t arrival_material_evolution_receipt_id = 0;
  std::uint64_t source_decay_law_head = 0;
  std::uint64_t arrival_decay_law_head = 0;
  std::uint64_t source_decay_state_digest = 0;
  std::uint64_t arrival_decay_state_digest = 0;
  std::uint64_t source_material_age_attoseconds = 0;
  std::uint64_t arrival_material_age_attoseconds = 0;
  std::uint64_t proper_distance_meters_q32 = 0;
  std::uint64_t universe_delay_attoseconds = 0;
  std::uint64_t observer_proper_delay_attoseconds = 0;
  std::uint64_t received_energy_q32 = 0;
  std::uint64_t observed_frequency_q32 = 0;
  std::uint32_t band_id = 0;
  std::uint8_t dimension = 0;
  UniverseCarrierV1 carrier = UniverseCarrierV1::Phonon;
  DescriptorPresentationV1 presentation = DescriptorPresentationV1::Spatial;
  std::uint8_t mobius_half_twist_count = 0;
  bool spectral_phase_conjugated = false;
  std::array<std::uint8_t, 2> reserved{};
  std::int64_t observed_phase_turns_q32 = 0;
  acoustic::VecQ32V2 arrival_direction{};
  std::uint64_t caption_id = 0;
  std::uint64_t visual_cue_id = 0;
  std::uint64_t haptic_pattern_id = 0;
};

struct AcousticTransportAdapterReceiptV1 final {
  AcousticTransportAdapterStatusV1 status =
      AcousticTransportAdapterStatusV1::InvalidWitness;
  std::uint64_t observation_receipt_id = 0;
  std::uint64_t context_digest = 0;
  std::uint64_t observation_digest = 0;
  std::uint32_t descriptor_count = 0;
  std::uint32_t path_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  bool used_audio_first_scalar_fallback = false;
};

struct AcousticTransportAdapterOutputV1 final {
  std::uint32_t descriptor_count = 0;
  std::array<std::uint8_t, 12> reserved{};
  std::array<SpatialAcousticTransportDescriptorV1, kMaximumDescriptorsV1>
      descriptors{};
  AcousticTransportAdapterReceiptV1 receipt{};
};

struct AcousticTransportAdapterScratchV1 final {
  acoustic::BandScratchV2* transport_bands = nullptr;
  std::size_t transport_band_capacity = 0;
  acoustic::AcousticObservationBatchV2* recomputed_observations = nullptr;
  std::size_t recomputed_observation_capacity = 0;
  AcousticTransportPathSummaryV1* path_summaries = nullptr;
  std::size_t path_summary_capacity = 0;
  AcousticTransportAdapterOutputV1* transaction = nullptr;
};

// All validation and descriptor assembly happens in a private candidate. On
// every error/cancellation the caller's output remains byte-for-byte intact.
[[nodiscard]] AcousticTransportAdapterStatusV1
build_acoustic_transport_descriptors_v1(
    const AcousticTransportAdapterInputV1& input,
    const TrustedObservationAuthorityV1& trusted_authority,
    const AcousticTransportAdapterControlV1& control,
    AcousticTransportAdapterScratchV1 scratch,
    AcousticTransportAdapterOutputV1& output) noexcept;

[[nodiscard]] const char* acoustic_transport_adapter_status_name_v1(
    AcousticTransportAdapterStatusV1 status) noexcept;

}  // namespace latticewake::audio::runtime::acoustic_v2
