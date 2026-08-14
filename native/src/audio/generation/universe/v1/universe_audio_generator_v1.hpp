#pragma once

// Universe audio E1 is a deterministic proposal lane. It derives bounded
// semantic synthesis descriptors from proposed universe/law, material, and
// content identities. It does not admit runtime audio, emit PCM, own a mixer,
// or mutate canonical simulation state. A later validator-owned integration
// must admit both the manifest and executed proposal before any runtime use.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "codec/bitstream/lsc_container_v2.hpp"
#include "codec/mobius/mobius_topology_v1.hpp"
#include "generation/manifest/v1/procedural_generation_manifest_v1.hpp"
#include "physics/transport/waves/v1/wave_transport_v1.hpp"

namespace latticewake::audio::generation::universe::v1 {

inline constexpr std::uint32_t kUniverseAudioGeneratorVersionV1 = 1U;
inline constexpr std::uint8_t kMinimumOperationalDimensionV1 = 4U;
inline constexpr std::uint8_t kMaximumOperationalDimensionV1 = 12U;
inline constexpr std::size_t kMaximumAxesV1 = 12U;
inline constexpr std::size_t kMaximumMaterialResonancesV1 = 32U;
inline constexpr std::size_t kMaximumTimbreFamiliesV1 = 8U;
inline constexpr std::size_t kMaximumAmbientBedsV1 = 8U;
inline constexpr std::size_t kMaximumEventsV1 = 48U;
inline constexpr std::size_t kMaximumModesV1 = 48U;
inline constexpr std::uint32_t kMinimumAccessibleCarrierMillihzV1 =
    250'000U;
inline constexpr std::uint32_t kMaximumAccessibleCarrierMillihzV1 =
    4'000'000U;
inline constexpr std::uint32_t kMaximumCarrierMillihzV1 = 20'000'000U;
inline constexpr std::uint16_t kBasisPointsOneV1 = 10'000U;
inline constexpr std::uint32_t kDefaultSampleRateHzV1 = 48'000U;
inline constexpr std::uint16_t kDefaultTimeBinsV1 = 32U;
inline constexpr std::uint16_t kDefaultFrequencyBinsV1 = 128U;
inline constexpr std::uint64_t kMaximumWorkUnitsV1 = 16'384U;

using GenerationManifestV1 =
    ::latticewake::generation::manifest::v1::ProceduralGenerationManifestV1;
using LawReceiptV1 = physics::transport::waves::v1::LawReceiptV1;
using MaterialReceiptV1 = physics::transport::waves::v1::MaterialReceiptV1;
using WaveMediumKindV1 = physics::transport::waves::v1::MediumKindV1;

enum class GeneratorStatusV1 : std::uint8_t {
  Ready = 0,
  UnverifiedProposal,
  ManifestAdmissionUnavailable,
  Cancelled,
  InvalidRequest,
  InvalidManifest,
  InvalidLaw,
  InvalidDimension,
  InvalidAxisMask,
  InvalidContentIdentity,
  InvalidMedium,
  InvalidMaterial,
  InvalidEvent,
  InvalidFrequency,
  InvalidAccessibility,
  CapacityExceeded,
  WorkBudgetExceeded,
  MobiusBindingRejected,
  NonCanonicalDigest,
  ArithmeticOverflow,
};

// Motifs are semantic modes, not authored music.  Their synthesis parameters
// are generated from domain-separated keys, and no motif contains a melody or
// a reference to a copyrighted musical work.
enum class MotifKindV1 : std::uint8_t {
  AxisInterval = 1U,
  WorldAmbient = 2U,
  Weather = 3U,
  Faction = 4U,
  Champion = 5U,
  Echo = 6U,
  Boss = 7U,
  Portal = 8U,
  CausalArrival = 9U,
  MaterialResonance = 10U,
};

enum class TimbreFamilyKindV1 : std::uint8_t {
  GlassLattice = 1U,
  ResonantMetal = 2U,
  Membrane = 3U,
  GranularWind = 4U,
  ChoralNoise = 5U,
  SubharmonicPulse = 6U,
  FractalPluck = 7U,
  VacuumClick = 8U,
};

enum class AmbientBedKindV1 : std::uint8_t {
  UniverseBed = 1U,
  WeatherBed = 2U,
  FactionBed = 3U,
  CausalBed = 4U,
  SeamBed = 5U,
  MaterialBed = 6U,
};

struct GenerationControlV1 final {
  const std::atomic_bool *cancellation_requested = nullptr;
  std::uint64_t work_budget = kMaximumWorkUnitsV1;
};

// Each axis has a deterministic interval and a presentation carrier.  The
// carrier is a cue frequency in millihertz; interval_millicents is a semantic
// universe interval and is not a tuning or melody sequence.
struct AxisIntervalV1 final {
  std::uint8_t axis = 0U;
  std::uint8_t active = 0U;
  std::uint16_t reserved = 0U;
  std::uint64_t axis_identity = 0U;
  std::uint64_t interval_identity = 0U;
  std::uint32_t lower_carrier_millihz = 0U;
  std::uint32_t upper_carrier_millihz = 0U;
  std::uint32_t center_carrier_millihz = 0U;
  std::uint32_t interval_millicents = 0U;
  std::uint16_t phase_turn_q15 = 0U;
  std::uint16_t hidden_axis_signature = 0U;
  std::uint64_t caption_id = 0U;
  std::uint64_t visual_cue_id = 0U;
  std::uint64_t haptic_pattern_id = 0U;
};

struct TimbreFamilyV1 final {
  std::uint64_t family_identity = 0U;
  TimbreFamilyKindV1 kind = TimbreFamilyKindV1::GlassLattice;
  std::uint8_t mode_count = 0U;
  std::uint16_t harmonicity_q15 = 0U;
  std::uint16_t inharmonicity_q15 = 0U;
  std::uint16_t transient_ms = 0U;
  std::uint16_t noise_floor_basis_points = 0U;
  std::uint64_t spectral_seed = 0U;
  std::uint64_t spatial_seed = 0U;
};

// A material resonance is copied from an admitted wave medium and then
// procedurally perturbed by the universe law.  It is not a replacement for
// the canonical MaterialReceiptV1.
struct MaterialResonanceV1 final {
  std::uint64_t material_id = 0U;
  std::uint64_t material_head = 0U;
  std::uint64_t resonance_identity = 0U;
  WaveMediumKindV1 medium_kind = WaveMediumKindV1::Vacuum;
  std::uint8_t dimension = 0U;
  std::uint16_t resonance_mode = 0U;
  std::uint32_t center_frequency_millihz = 0U;
  std::uint32_t bandwidth_millihz = 0U;
  std::uint16_t damping_basis_points = 0U;
  std::uint16_t scattering_basis_points = 0U;
  std::uint16_t absorption_basis_points = 0U;
  std::uint16_t phase_turn_q15 = 0U;
};

struct AmbientBedV1 final {
  std::uint64_t bed_identity = 0U;
  AmbientBedKindV1 kind = AmbientBedKindV1::UniverseBed;
  TimbreFamilyKindV1 timbre = TimbreFamilyKindV1::GlassLattice;
  std::uint8_t mode = 0U;
  std::uint16_t axis_mask = 0U;
  std::uint32_t lower_frequency_millihz = 0U;
  std::uint32_t upper_frequency_millihz = 0U;
  std::uint16_t gain_basis_points = 0U;
  std::uint16_t spatial_spread_basis_points = 0U;
  std::uint64_t medium_identity = 0U;
  std::uint64_t weather_or_faction_identity = 0U;
};

// A caller submits only event identities and already-admitted physical
// observations.  The generator chooses semantic synthesis parameters; it
// never derives a new gameplay event or changes an event's law identity.
struct EventSeedV1 final {
  std::uint64_t source_id = 0U;
  std::uint64_t event_id = 0U;
  std::uint64_t content_identity = 0U;
  MotifKindV1 motif = MotifKindV1::WorldAmbient;
  std::uint8_t priority = 0U;
  std::uint8_t reserved0 = 0U;
  std::uint16_t hidden_axis_mask = 0U;
  std::uint16_t disclosed_hidden_axis_mask = 0U;
  std::uint16_t direct_gain_basis_points = kBasisPointsOneV1;
  std::uint16_t occlusion_basis_points = 0U;
  std::uint16_t weather_absorption_basis_points = 0U;
  std::uint16_t portal_wet_basis_points = 0U;
  std::uint32_t distance_q16 = 0U;
  std::uint32_t local_velocity_q16 = 0U;
  std::uint32_t causal_delay_ticks = 0U;
  std::uint32_t reserved1 = 0U;
  std::uint64_t medium_identity = 0U;
  std::uint64_t portal_destination_signature = 0U;
  std::uint64_t causal_predecessor_id = 0U;
  std::uint64_t caption_id = 0U;
  std::uint64_t visual_cue_id = 0U;
  std::uint64_t haptic_pattern_id = 0U;
  bool accessibility_critical = false;
  std::array<std::uint8_t, 7> reserved2{};
};

struct MobiusAudioBindingV1 final {
  std::uint32_t version = kUniverseAudioGeneratorVersionV1;
  codec::mobius::TopologyV1 spectral_topology =
      codec::mobius::TopologyV1::Mobius;
  codec::mobius::TopologyV1 spatial_topology =
      codec::mobius::TopologyV1::Mobius;
  codec::mobius::OrientationV1 spectral_seam_orientation =
      codec::mobius::OrientationV1::Reflected;
  codec::mobius::OrientationV1 spatial_seam_orientation =
      codec::mobius::OrientationV1::Reflected;
  std::uint8_t half_twist_count = 1U;
  std::uint8_t orientation_reversal = 1U;
  std::uint8_t seam_identification = 1U;
  std::uint8_t reserved = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t color_generation = 0U;
  std::uint64_t spectral_generation = 0U;
  std::uint64_t spatial_generation = 0U;
  std::uint64_t audio_spectral_generation = 0U;
  std::uint64_t audio_spatial_generation = 0U;
  std::uint64_t audio_timbre_generation = 0U;
  // The color field is shared with the video spectral/spatial codec, while
  // audio receives domain-separated child streams.  Keeping all four seeds
  // in this receipt makes the cross-codec Möbius binding explicit.
  std::uint64_t video_spectral_seed = 0U;
  std::uint64_t video_spatial_seed = 0U;
  std::uint64_t audio_spectral_seed = 0U;
  std::uint64_t audio_spatial_seed = 0U;
  // These aliases are the seeds consumed by the audio descriptors below.
  std::uint64_t spectral_seed = 0U;
  std::uint64_t spatial_seed = 0U;
  std::uint64_t audio_timbre_seed = 0U;
  std::uint64_t binding_digest = 0U;
};

// This is the explicit bridge to the universe-native wave transport.  It is a
// copied identity witness; a later transport consumer must still admit its
// complete WaveTransportContextV1 before using it.
struct WaveMediumBindingV1 final {
  std::uint32_t contract_version =
      physics::transport::waves::v1::kWaveTransportContractVersionV1;
  WaveMediumKindV1 medium_kind = WaveMediumKindV1::Vacuum;
  std::uint8_t dimension = 0U;
  std::uint8_t reserved0 = 0U;
  std::uint32_t reserved1 = 0U;
  std::uint64_t medium_identity = 0U;
  std::uint64_t material_head = 0U;
  std::uint64_t material_digest = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t law_head = 0U;
  std::uint64_t metric_head = 0U;
  std::uint64_t causal_head = 0U;
  std::uint64_t context_identity = 0U;
};

struct SemanticEventDescriptorV1 final {
  std::uint64_t source_id = 0U;
  std::uint64_t event_id = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t motif_identity = 0U;
  std::uint64_t path_signature = 0U;
  std::uint64_t medium_identity = 0U;
  std::uint64_t material_resonance_identity = 0U;
  MotifKindV1 motif = MotifKindV1::WorldAmbient;
  TimbreFamilyKindV1 timbre = TimbreFamilyKindV1::GlassLattice;
  std::uint8_t mode = 0U;
  std::uint8_t priority = 0U;
  std::uint16_t hidden_axis_mask = 0U;
  std::uint16_t disclosed_hidden_axis_mask = 0U;
  std::uint16_t gain_basis_points = 0U;
  std::uint16_t distance_attenuation_basis_points = 0U;
  std::uint16_t medium_absorption_basis_points = 0U;
  std::uint16_t scattering_basis_points = 0U;
  std::uint16_t spacetime_curvature_basis_points = 0U;
  std::uint16_t redshift_basis_points = 0U;
  std::uint32_t carrier_frequency_millihz = 0U;
  std::uint32_t bandwidth_millihz = 0U;
  std::uint32_t distance_q16 = 0U;
  std::uint32_t causal_delay_ticks = 0U;
  std::int32_t phase_turn_q31 = 0;
  std::uint16_t attack_ms = 0U;
  std::uint16_t release_ms = 0U;
  bool accessibility_critical = false;
  std::array<std::uint8_t, 3> reserved0{};
  std::uint64_t caption_id = 0U;
  std::uint64_t visual_cue_id = 0U;
  std::uint64_t haptic_pattern_id = 0U;
  std::uint64_t portal_destination_signature = 0U;
  std::uint64_t causal_predecessor_id = 0U;
};

struct UnverifiedUniverseAudioProposalReceiptV1 final {
  GeneratorStatusV1 status = GeneratorStatusV1::InvalidRequest;
  std::uint8_t dimension = 0U;
  std::uint16_t active_axis_mask = 0U;
  std::uint16_t hidden_axis_signature_mask = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint64_t manifest_digest = 0U;
  std::uint64_t universe_identity = 0U;
  std::uint64_t world_identity = 0U;
  std::uint64_t law_head = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t medium_context_identity = 0U;
  std::uint64_t hidden_axis_signature = 0U;
  std::uint64_t work_units = 0U;
  std::uint64_t cancellation_polls = 0U;
  std::uint16_t axis_count = 0U;
  std::uint16_t material_resonance_count = 0U;
  std::uint16_t timbre_family_count = 0U;
  std::uint16_t ambient_bed_count = 0U;
  std::uint16_t event_count = 0U;
  std::uint16_t critical_event_count = 0U;
  std::uint16_t mode_count = 0U;
  std::uint16_t reserved1 = 0U;
  std::uint64_t proposal_digest = 0U;
  bool proposal_only = true;
  bool admitted = false;
  bool runtime_asset = false;
  bool canonical_state = false;
  bool semantic_only = true;
  bool procedural = true;
  bool melodic_imitation_forbidden = true;
  bool pcm_authority = false;
  bool mobius_bound = false;
  bool wave_identity_bound = false;
  std::array<std::uint8_t, 2> reserved2{};
};

struct UnverifiedUniverseAudioProposalV1 final {
  std::uint32_t version = kUniverseAudioGeneratorVersionV1;
  std::uint8_t dimension = 0U;
  std::uint16_t active_axis_mask = 0U;
  std::uint16_t hidden_axis_signature_mask = 0U;
  std::uint8_t reserved0 = 0U;
  std::uint8_t reserved1 = 0U;
  std::uint64_t universe_identity = 0U;
  std::uint64_t world_identity = 0U;
  std::uint64_t content_identity = 0U;
  MobiusAudioBindingV1 mobius{};
  WaveMediumBindingV1 wave_medium{};
  codec::lsc::v2::AudioDescriptor codec_descriptor{};
  std::array<AxisIntervalV1, kMaximumAxesV1> axes{};
  std::array<TimbreFamilyV1, kMaximumTimbreFamiliesV1> timbres{};
  std::array<MaterialResonanceV1, kMaximumMaterialResonancesV1>
      material_resonances{};
  std::array<AmbientBedV1, kMaximumAmbientBedsV1> ambient_beds{};
  std::array<SemanticEventDescriptorV1, kMaximumEventsV1> events{};
  UnverifiedUniverseAudioProposalReceiptV1 receipt{};
};

// Pointers are input-only borrowed witnesses.  They are never copied into the
// output, and must remain valid for the duration of the call.
struct UniverseAudioGenerationRequestV1 final {
  const GenerationManifestV1 *manifest = nullptr;
  // E1 exposes no issuer for either deleted capability. These pointers reserve
  // the fail-closed integration seam and cannot be used to mint trust.
  const ::latticewake::generation::manifest::v1::authority::
      ValidatorAdmissionCapabilityV1 *manifest_admission_capability = nullptr;
  const ::latticewake::generation::manifest::v1::authority::
      GeneratorExecutionVerifierCapabilityV1 *manifest_execution_capability =
          nullptr;
  const LawReceiptV1 *law = nullptr;
  std::uint64_t universe_identity = 0U;
  std::uint64_t world_identity = 0U;
  std::uint64_t content_identity = 0U;
  std::uint64_t medium_context_identity = 0U;
  std::uint16_t hidden_axis_signature_mask = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint32_t sample_rate_hz = kDefaultSampleRateHzV1;
  std::uint16_t time_bins = kDefaultTimeBinsV1;
  std::uint16_t frequency_bins = kDefaultFrequencyBinsV1;
  std::uint64_t spectral_basis_identity = 0U;
  std::uint64_t spatial_basis_identity = 0U;
  std::uint64_t object_layout_identity = 0U;
  std::array<MaterialReceiptV1, kMaximumMaterialResonancesV1> materials{};
  std::size_t material_count = 0U;
  std::array<EventSeedV1, kMaximumEventsV1> events{};
  std::size_t event_count = 0U;
  GenerationControlV1 control{};
};

[[nodiscard]] GeneratorStatusV1 build_universe_audio_v1(
    const UniverseAudioGenerationRequestV1 &request,
    UnverifiedUniverseAudioProposalV1 &output) noexcept;

// Pure deterministic descriptor proposal. A successful return is explicitly
// UnverifiedProposal, never Ready/admission/runtime evidence.
[[nodiscard]] GeneratorStatusV1 propose_unverified_universe_audio_v1(
    const UniverseAudioGenerationRequestV1 &request,
    UnverifiedUniverseAudioProposalV1 &output) noexcept;

[[nodiscard]] GeneratorStatusV1 validate_unverified_universe_audio_proposal_v1(
    const UnverifiedUniverseAudioProposalV1 &value) noexcept;

[[nodiscard]] std::uint64_t compute_mobius_audio_binding_digest_v1(
    const MobiusAudioBindingV1 &value) noexcept;
[[nodiscard]] std::uint64_t compute_universe_audio_proposal_digest_v1(
    const UnverifiedUniverseAudioProposalV1 &value) noexcept;
[[nodiscard]] const char *generator_status_name_v1(
    GeneratorStatusV1 status) noexcept;

static_assert(kMaximumAxesV1 == physics::transport::waves::v1::kMaximumAxesV1);
static_assert(kMaximumMaterialResonancesV1 ==
              physics::transport::waves::v1::kMaximumMaterialsV1);

} // namespace latticewake::audio::generation::universe::v1
