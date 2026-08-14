#include "audio/generation/universe/v1/universe_audio_generator_v1.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <type_traits>

namespace latticewake::audio::generation::universe::v1 {
namespace {

constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kGeneratorTag = UINT64_C(0x554e495641554431);
constexpr std::uint64_t kBindingTag = UINT64_C(0x4d4f424155444249);
constexpr std::uint64_t kDescriptorTag = UINT64_C(0x554e495641554453);
constexpr std::uint64_t kAxisTag = UINT64_C(0x41584953494e5452);
constexpr std::uint64_t kTimbreTag = UINT64_C(0x54494d425245464d);
constexpr std::uint64_t kMaterialTag = UINT64_C(0x4d41545245534f4e);
constexpr std::uint64_t kAmbientTag = UINT64_C(0x414d4249454e5442);
constexpr std::uint64_t kEventTag = UINT64_C(0x4556454e544d4f54);
constexpr std::uint64_t kHiddenTag = UINT64_C(0x48494444454e4158);

using ManifestDomain = ::latticewake::generation::manifest::v1::ProceduralDomainV1;
using ManifestDimension = ::latticewake::generation::manifest::v1::DimensionV1;
using ManifestStatus = ::latticewake::generation::manifest::v1::ManifestStatusV1;

class HashWriter final {
public:
  void u8(const std::uint8_t value) noexcept {
    hash_ ^= value;
    hash_ *= kHashPrime;
  }

  void u16(const std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value & UINT16_C(0xff)));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }

  void u32(const std::uint32_t value) noexcept {
    for (unsigned shift = 0U; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void u64(const std::uint64_t value) noexcept {
    for (unsigned shift = 0U; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }

  void bytes(const std::uint8_t *data, const std::size_t count) noexcept {
    if (data == nullptr) return;
    for (std::size_t index = 0U; index < count; ++index) u8(data[index]);
  }

  [[nodiscard]] std::uint64_t finish() const noexcept {
    return hash_ == 0U ? UINT64_C(1) : hash_;
  }

private:
  std::uint64_t hash_ = kHashOffset;
};

[[nodiscard]] constexpr std::uint64_t avalanche(
    std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  value ^= value >> 31U;
  return value == 0U ? UINT64_C(1) : value;
}

[[nodiscard]] constexpr bool is_dimension(const std::uint8_t value) noexcept {
  return value >= kMinimumOperationalDimensionV1 &&
         value <= kMaximumOperationalDimensionV1;
}

[[nodiscard]] constexpr std::uint16_t full_axis_mask(
    const std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

[[nodiscard]] constexpr bool is_valid_medium(
    const WaveMediumKindV1 value) noexcept {
  const auto numeric = static_cast<std::uint8_t>(value);
  return numeric >= static_cast<std::uint8_t>(WaveMediumKindV1::Vacuum) &&
         numeric <= static_cast<std::uint8_t>(WaveMediumKindV1::Solid);
}

[[nodiscard]] constexpr bool is_valid_motif(const MotifKindV1 value) noexcept {
  const auto numeric = static_cast<std::uint8_t>(value);
  return numeric >= static_cast<std::uint8_t>(MotifKindV1::AxisInterval) &&
         numeric <= static_cast<std::uint8_t>(MotifKindV1::MaterialResonance);
}

[[nodiscard]] constexpr bool is_valid_timbre(
    const TimbreFamilyKindV1 value) noexcept {
  const auto numeric = static_cast<std::uint8_t>(value);
  return numeric >= static_cast<std::uint8_t>(TimbreFamilyKindV1::GlassLattice) &&
         numeric <= static_cast<std::uint8_t>(TimbreFamilyKindV1::VacuumClick);
}

[[nodiscard]] constexpr bool is_valid_ambient_kind(
    const AmbientBedKindV1 value) noexcept {
  const auto numeric = static_cast<std::uint8_t>(value);
  return numeric >= static_cast<std::uint8_t>(AmbientBedKindV1::UniverseBed) &&
         numeric <= static_cast<std::uint8_t>(AmbientBedKindV1::MaterialBed);
}

[[nodiscard]] constexpr std::uint16_t clamp_basis_points(
    const std::uint64_t value) noexcept {
  return static_cast<std::uint16_t>(
      value > kBasisPointsOneV1 ? kBasisPointsOneV1 : value);
}

[[nodiscard]] constexpr std::uint64_t safe_add(
    const std::uint64_t left, const std::uint64_t right,
    bool &overflow) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    overflow = true;
    return 0U;
  }
  return left + right;
}

[[nodiscard]] constexpr bool cancelled(const GenerationControlV1 &control) noexcept {
  return control.cancellation_requested != nullptr &&
         control.cancellation_requested->load(std::memory_order_relaxed);
}

[[nodiscard]] bool consume_work(const GenerationControlV1 &control,
                                std::uint64_t &work,
                                std::uint64_t &polls) noexcept {
  ++polls;
  if (cancelled(control)) return false;
  if (work == std::numeric_limits<std::uint64_t>::max()) return false;
  ++work;
  return work <= control.work_budget;
}

[[nodiscard]] std::uint64_t hash_manifest_key(
    const GenerationManifestV1 &manifest, const ManifestDomain domain,
    const std::uint64_t lane, const std::uint64_t item,
    const std::uint64_t source, const std::uint64_t content) noexcept {
  HashWriter writer{};
  writer.u64(kGeneratorTag);
  writer.u32(kUniverseAudioGeneratorVersionV1);
  writer.u64(manifest.manifest_digest);
  writer.u64(manifest.universe_seed);
  writer.u64(manifest.universe_identity);
  writer.u64(manifest.law_generation);
  writer.u64(manifest.generator_identity);
  writer.u64(manifest.generator_version);
  writer.u8(static_cast<std::uint8_t>(manifest.active_dimension));
  writer.u8(static_cast<std::uint8_t>(domain));
  writer.u64(lane);
  writer.u64(item);
  writer.u64(source);
  writer.u64(content);
  const auto domain_index =
      ::latticewake::generation::manifest::v1::domain_index_v1(domain);
  if (domain_index < manifest.domains.size()) {
    const auto &declaration = manifest.domains[domain_index];
    writer.u64(declaration.domain_seed);
    writer.u64(declaration.source_namespace_digest);
    writer.u64(declaration.topology_generation);
    writer.u64(declaration.child_generation);
    writer.u64(declaration.spectral_generation);
    writer.u64(declaration.spatial_generation);
    writer.u64(declaration.audio_spectral_generation);
    writer.u64(declaration.audio_spatial_generation);
  }
  return avalanche(writer.finish());
}

[[nodiscard]] std::uint64_t hash_hidden_signature(
    const std::array<AxisIntervalV1, kMaximumAxesV1> &axes,
    const std::uint8_t dimension, const std::uint16_t hidden_mask) noexcept {
  HashWriter writer{};
  writer.u64(kHiddenTag);
  writer.u8(dimension);
  writer.u16(hidden_mask);
  for (std::size_t index = 0U; index < dimension; ++index) {
    if ((hidden_mask & (UINT16_C(1) << index)) == 0U) continue;
    const auto &axis = axes[index];
    writer.u8(axis.axis);
    writer.u64(axis.axis_identity);
    writer.u64(axis.interval_identity);
    writer.u16(axis.hidden_axis_signature);
  }
  return writer.finish();
}

[[nodiscard]] ManifestDomain world_domain_for(const std::uint8_t dimension) noexcept {
  return ::latticewake::generation::manifest::v1::world_domain_for_dimension_v1(
      static_cast<ManifestDimension>(dimension));
}

[[nodiscard]] ManifestDomain domain_for_motif(
    const MotifKindV1 motif) noexcept {
  switch (motif) {
  case MotifKindV1::AxisInterval:
    return ManifestDomain::MobiusColorField;
  case MotifKindV1::WorldAmbient:
    return ManifestDomain::MusicAcoustics;
  case MotifKindV1::Weather:
    return ManifestDomain::Climate;
  case MotifKindV1::Faction:
    return ManifestDomain::Factions;
  case MotifKindV1::Champion:
  case MotifKindV1::Echo:
    return ManifestDomain::ActorsEmbodiments;
  case MotifKindV1::Boss:
    return ManifestDomain::Bosses;
  case MotifKindV1::Portal:
    return ManifestDomain::PortalsFountains;
  case MotifKindV1::CausalArrival:
    return ManifestDomain::TimeCausality;
  case MotifKindV1::MaterialResonance:
    return ManifestDomain::Materials;
  }
  return ManifestDomain::Count;
}

[[nodiscard]] ManifestDomain domain_for_ambient_kind(
    const AmbientBedKindV1 kind) noexcept {
  switch (kind) {
  case AmbientBedKindV1::UniverseBed:
    return ManifestDomain::MusicAcoustics;
  case AmbientBedKindV1::WeatherBed:
    return ManifestDomain::Climate;
  case AmbientBedKindV1::FactionBed:
    return ManifestDomain::Factions;
  case AmbientBedKindV1::CausalBed:
    return ManifestDomain::TimeCausality;
  case AmbientBedKindV1::SeamBed:
    return ManifestDomain::Topology;
  case AmbientBedKindV1::MaterialBed:
    return ManifestDomain::Materials;
  }
  return ManifestDomain::Count;
}

[[nodiscard]] const MaterialReceiptV1 *find_material(
    const UniverseAudioGenerationRequestV1 &request,
    const std::uint64_t material_id) noexcept {
  for (std::size_t index = 0U; index < request.material_count; ++index) {
    if (request.materials[index].material_id == material_id)
      return &request.materials[index];
  }
  return nullptr;
}

[[nodiscard]] GeneratorStatusV1 validate_law_and_request(
    const UniverseAudioGenerationRequestV1 &request,
    std::uint8_t &dimension, std::uint16_t &active_mask) noexcept {
  if (request.manifest == nullptr || request.law == nullptr ||
      request.universe_identity == 0U || request.world_identity == 0U ||
      request.content_identity == 0U || request.medium_context_identity == 0U ||
      request.reserved0 != 0U) {
    return GeneratorStatusV1::InvalidRequest;
  }
  const auto &manifest = *request.manifest;
  if (::latticewake::generation::manifest::v1::
          validate_procedural_generation_manifest_v1(
          manifest) != ManifestStatus::Ready ||
      ::latticewake::generation::manifest::v1::
              compute_procedural_manifest_digest_v1(manifest) !=
          manifest.manifest_digest) {
    return GeneratorStatusV1::InvalidManifest;
  }
  const auto manifest_dimension =
      static_cast<std::uint8_t>(manifest.active_dimension);
  if (!is_dimension(manifest_dimension)) return GeneratorStatusV1::InvalidDimension;
  if (manifest.universe_identity != request.universe_identity)
    return GeneratorStatusV1::InvalidManifest;
  dimension = manifest_dimension;
  active_mask = full_axis_mask(dimension);
  if ((request.hidden_axis_signature_mask & ~active_mask) != 0U)
    return GeneratorStatusV1::InvalidAxisMask;
  if (request.sample_rate_hz < 8'000U || request.sample_rate_hz > 384'000U ||
      request.time_bins == 0U || request.time_bins > 4'096U ||
      request.frequency_bins < 3U || request.frequency_bins > 4'096U ||
      request.spectral_basis_identity == 0U ||
      request.spatial_basis_identity == 0U ||
      request.object_layout_identity == 0U) {
    return GeneratorStatusV1::InvalidRequest;
  }

  const auto &law = *request.law;
  if (law.contract_version !=
          physics::transport::waves::v1::kWaveTransportContractVersionV1 ||
      law.canonical_size == 0U || law.canonical_size > 4'096U ||
      law.receipt_id == 0U || law.law_head == 0U ||
      law.canonical_digest == 0U || law.universe_id != request.universe_identity ||
      law.world_id != request.world_identity || law.metric_head == 0U ||
      law.causal_head == 0U || law.generation == 0U ||
      law.generation != manifest.law_generation ||
      law.dimension != dimension || law.active_axis_mask != active_mask ||
      law.tick_hz == 0U || law.maximum_work_units == 0U ||
      law.reserved0 != 0U) {
    return GeneratorStatusV1::InvalidLaw;
  }
  for (const auto byte : law.reserved1) {
    if (byte != 0U) return GeneratorStatusV1::InvalidLaw;
  }
  return GeneratorStatusV1::Ready;
}

[[nodiscard]] GeneratorStatusV1 validate_material(
    const MaterialReceiptV1 &material, const std::uint8_t dimension,
    const std::uint64_t universe_identity, const std::uint64_t world_identity) noexcept {
  if (material.contract_version !=
          physics::transport::waves::v1::kWaveTransportContractVersionV1 ||
      material.canonical_size == 0U || material.canonical_size > 4'096U ||
      material.material_id == 0U || material.material_head == 0U ||
      material.canonical_digest == 0U ||
      material.universe_id != universe_identity ||
      material.world_id != world_identity || !is_valid_medium(material.kind) ||
      material.dimension != dimension || material.signal_speed_q24 <= 0 ||
      material.refractive_index_q24 <= 0 ||
      material.absorption_basis_points > kBasisPointsOneV1 ||
      material.scattering_basis_points > kBasisPointsOneV1 ||
      material.reserved0 != 0U) {
    return GeneratorStatusV1::InvalidMaterial;
  }
  for (const auto byte : material.reserved1) {
    if (byte != 0U) return GeneratorStatusV1::InvalidMaterial;
  }
  return GeneratorStatusV1::Ready;
}

[[nodiscard]] GeneratorStatusV1 validate_event_seed(
    const EventSeedV1 &event, const std::uint16_t active_mask,
    const std::uint16_t hidden_mask, const std::uint64_t default_medium_id) noexcept {
  if (event.source_id == 0U || event.event_id == 0U ||
      event.content_identity == 0U || !is_valid_motif(event.motif) ||
      event.reserved0 != 0U || event.reserved1 != 0U ||
      event.direct_gain_basis_points > kBasisPointsOneV1 ||
      event.occlusion_basis_points > kBasisPointsOneV1 ||
      event.weather_absorption_basis_points > kBasisPointsOneV1 ||
      event.portal_wet_basis_points > kBasisPointsOneV1 ||
      (event.hidden_axis_mask & ~active_mask) != 0U ||
      (event.hidden_axis_mask & ~hidden_mask) != 0U ||
      (event.disclosed_hidden_axis_mask & ~event.hidden_axis_mask) != 0U ||
      event.causal_delay_ticks > 1'000'000'000U ||
      (event.motif == MotifKindV1::Portal &&
       event.portal_destination_signature == 0U) ||
      (event.motif == MotifKindV1::CausalArrival &&
       event.causal_predecessor_id == 0U)) {
    return GeneratorStatusV1::InvalidEvent;
  }
  const auto medium_id = event.medium_identity == 0U ? default_medium_id
                                                      : event.medium_identity;
  return medium_id == 0U ? GeneratorStatusV1::InvalidMedium
                          : GeneratorStatusV1::Ready;
}

[[nodiscard]] std::uint64_t compute_context_identity(
    const LawReceiptV1 &law, const MaterialReceiptV1 &material,
    const std::uint64_t context_identity) noexcept {
  HashWriter writer{};
  writer.u64(kGeneratorTag);
  writer.u64(context_identity);
  writer.u64(law.law_head);
  writer.u64(law.metric_head);
  writer.u64(law.causal_head);
  writer.u64(material.material_id);
  writer.u64(material.material_head);
  writer.u64(material.canonical_digest);
  writer.u8(static_cast<std::uint8_t>(material.kind));
  return writer.finish();
}

void fill_codec_descriptor(const UniverseAudioGenerationRequestV1 &request,
                           const UnverifiedUniverseAudioProposalV1 &candidate,
                           UnverifiedUniverseAudioProposalV1 &output) noexcept {
  output.codec_descriptor.topology = codec::lsc::v2::Topology::Mobius;
  output.codec_descriptor.seam_orientation = codec::lsc::v2::Orientation::Reflected;
  output.codec_descriptor.phase_policy = static_cast<std::uint8_t>(
      codec::mobius::PhasePolicyV1::ConjugateOnTwist);
  const auto total_objects = static_cast<std::uint16_t>(
      candidate.receipt.event_count + candidate.receipt.ambient_bed_count);
  const auto object_count = std::min<std::uint16_t>(
      static_cast<std::uint16_t>(8U),
      std::max<std::uint16_t>(candidate.receipt.critical_event_count,
                              total_objects));
  output.codec_descriptor.object_count = static_cast<std::uint8_t>(object_count);
  output.codec_descriptor.rendered_voice_count = static_cast<std::uint8_t>(
      std::min<std::uint16_t>(static_cast<std::uint16_t>(32U), total_objects));
  output.codec_descriptor.critical_cue_count = static_cast<std::uint8_t>(
      candidate.receipt.critical_event_count);
  output.codec_descriptor.sample_rate_hz = request.sample_rate_hz;
  output.codec_descriptor.time_bins = request.time_bins;
  output.codec_descriptor.frequency_bins = request.frequency_bins;
  output.codec_descriptor.spectral_basis_id = request.spectral_basis_identity;
  output.codec_descriptor.spatial_basis_id = request.spatial_basis_identity;
  output.codec_descriptor.object_layout_id = request.object_layout_identity;
  const auto phase_key = candidate.mobius.audio_spectral_seed ^
                         candidate.mobius.audio_spatial_seed ^
                         candidate.mobius.audio_timbre_seed;
  output.codec_descriptor.seam_phase_turn_q31 = static_cast<std::int32_t>(
      static_cast<std::uint32_t>(phase_key & UINT64_C(0x7fffffff)));
  output.codec_descriptor.hidden_axis_signature_mask =
      candidate.hidden_axis_signature_mask;
}

[[nodiscard]] std::uint16_t derive_distance_attenuation(
    const std::uint32_t distance_q16) noexcept {
  return clamp_basis_points(static_cast<std::uint64_t>(distance_q16) / 256U);
}

[[nodiscard]] std::uint16_t derive_gain(
    const EventSeedV1 &event, const std::uint16_t material_absorption,
    const std::uint16_t material_scattering,
    const std::uint16_t distance_attenuation) noexcept {
  const auto total_penalty =
      static_cast<std::uint64_t>(event.occlusion_basis_points) +
      event.weather_absorption_basis_points + event.portal_wet_basis_points +
      material_absorption + material_scattering + distance_attenuation;
  const auto remaining =
      total_penalty >= kBasisPointsOneV1
          ? 0U
          : static_cast<std::uint64_t>(kBasisPointsOneV1) - total_penalty;
  return static_cast<std::uint16_t>(
      (static_cast<std::uint64_t>(event.direct_gain_basis_points) * remaining) /
      kBasisPointsOneV1);
}

} // namespace

std::uint64_t compute_mobius_audio_binding_digest_v1(
    const MobiusAudioBindingV1 &value) noexcept {
  HashWriter writer{};
  writer.u64(kBindingTag);
  writer.u32(value.version);
  writer.u8(static_cast<std::uint8_t>(value.spectral_topology));
  writer.u8(static_cast<std::uint8_t>(value.spatial_topology));
  writer.u8(static_cast<std::uint8_t>(value.spectral_seam_orientation));
  writer.u8(static_cast<std::uint8_t>(value.spatial_seam_orientation));
  writer.u8(value.half_twist_count);
  writer.u8(value.orientation_reversal);
  writer.u8(value.seam_identification);
  writer.u8(value.reserved);
  writer.u64(value.topology_generation);
  writer.u64(value.color_generation);
  writer.u64(value.spectral_generation);
  writer.u64(value.spatial_generation);
  writer.u64(value.audio_spectral_generation);
  writer.u64(value.audio_spatial_generation);
  writer.u64(value.audio_timbre_generation);
  writer.u64(value.video_spectral_seed);
  writer.u64(value.video_spatial_seed);
  writer.u64(value.audio_spectral_seed);
  writer.u64(value.audio_spatial_seed);
  writer.u64(value.spectral_seed);
  writer.u64(value.spatial_seed);
  writer.u64(value.audio_timbre_seed);
  return writer.finish();
}

std::uint64_t compute_universe_audio_proposal_digest_v1(
    const UnverifiedUniverseAudioProposalV1 &value) noexcept {
  HashWriter writer{};
  writer.u64(kDescriptorTag);
  writer.u32(value.version);
  writer.u8(value.dimension);
  writer.u16(value.active_axis_mask);
  writer.u16(value.hidden_axis_signature_mask);
  writer.u8(value.reserved0);
  writer.u8(value.reserved1);
  writer.u64(value.universe_identity);
  writer.u64(value.world_identity);
  writer.u64(value.content_identity);
  writer.u64(compute_mobius_audio_binding_digest_v1(value.mobius));
  const auto &wave = value.wave_medium;
  writer.u32(wave.contract_version);
  writer.u8(static_cast<std::uint8_t>(wave.medium_kind));
  writer.u8(wave.dimension);
  writer.u8(wave.reserved0);
  writer.u32(wave.reserved1);
  writer.u64(wave.medium_identity);
  writer.u64(wave.material_head);
  writer.u64(wave.material_digest);
  writer.u64(wave.law_digest);
  writer.u64(wave.law_head);
  writer.u64(wave.metric_head);
  writer.u64(wave.causal_head);
  writer.u64(wave.context_identity);
  const auto &codec = value.codec_descriptor;
  writer.u8(static_cast<std::uint8_t>(codec.topology));
  writer.u8(static_cast<std::uint8_t>(codec.seam_orientation));
  writer.u8(codec.phase_policy);
  writer.u8(codec.object_count);
  writer.u8(codec.rendered_voice_count);
  writer.u8(codec.critical_cue_count);
  writer.u32(codec.sample_rate_hz);
  writer.u16(codec.time_bins);
  writer.u16(codec.frequency_bins);
  writer.u64(codec.spectral_basis_id);
  writer.u64(codec.spatial_basis_id);
  writer.u64(codec.object_layout_id);
  writer.u32(static_cast<std::uint32_t>(codec.seam_phase_turn_q31));
  writer.u16(codec.hidden_axis_signature_mask);

  const auto axis_count = std::min<std::size_t>(
      static_cast<std::size_t>(value.dimension), value.axes.size());
  const auto timbre_count = std::min<std::size_t>(
      static_cast<std::size_t>(value.receipt.timbre_family_count),
      value.timbres.size());
  const auto material_count = std::min<std::size_t>(
      static_cast<std::size_t>(value.receipt.material_resonance_count),
      value.material_resonances.size());
  const auto ambient_count = std::min<std::size_t>(
      static_cast<std::size_t>(value.receipt.ambient_bed_count),
      value.ambient_beds.size());
  const auto event_count = std::min<std::size_t>(
      static_cast<std::size_t>(value.receipt.event_count), value.events.size());
  for (std::size_t index = 0U; index < axis_count; ++index) {
    const auto &axis = value.axes[index];
    writer.u8(axis.axis);
    writer.u8(axis.active);
    writer.u16(axis.reserved);
    writer.u64(axis.axis_identity);
    writer.u64(axis.interval_identity);
    writer.u32(axis.lower_carrier_millihz);
    writer.u32(axis.upper_carrier_millihz);
    writer.u32(axis.center_carrier_millihz);
    writer.u32(axis.interval_millicents);
    writer.u16(axis.phase_turn_q15);
    writer.u16(axis.hidden_axis_signature);
    writer.u64(axis.caption_id);
    writer.u64(axis.visual_cue_id);
    writer.u64(axis.haptic_pattern_id);
  }
  for (std::size_t index = 0U; index < timbre_count; ++index) {
    const auto &timbre = value.timbres[index];
    writer.u64(timbre.family_identity);
    writer.u8(static_cast<std::uint8_t>(timbre.kind));
    writer.u8(timbre.mode_count);
    writer.u16(timbre.harmonicity_q15);
    writer.u16(timbre.inharmonicity_q15);
    writer.u16(timbre.transient_ms);
    writer.u16(timbre.noise_floor_basis_points);
    writer.u64(timbre.spectral_seed);
    writer.u64(timbre.spatial_seed);
  }
  for (std::size_t index = 0U; index < material_count; ++index) {
    const auto &material = value.material_resonances[index];
    writer.u64(material.material_id);
    writer.u64(material.material_head);
    writer.u64(material.resonance_identity);
    writer.u8(static_cast<std::uint8_t>(material.medium_kind));
    writer.u8(material.dimension);
    writer.u16(material.resonance_mode);
    writer.u32(material.center_frequency_millihz);
    writer.u32(material.bandwidth_millihz);
    writer.u16(material.damping_basis_points);
    writer.u16(material.scattering_basis_points);
    writer.u16(material.absorption_basis_points);
    writer.u16(material.phase_turn_q15);
  }
  for (std::size_t index = 0U; index < ambient_count; ++index) {
    const auto &bed = value.ambient_beds[index];
    writer.u64(bed.bed_identity);
    writer.u8(static_cast<std::uint8_t>(bed.kind));
    writer.u8(static_cast<std::uint8_t>(bed.timbre));
    writer.u8(bed.mode);
    writer.u16(bed.axis_mask);
    writer.u32(bed.lower_frequency_millihz);
    writer.u32(bed.upper_frequency_millihz);
    writer.u16(bed.gain_basis_points);
    writer.u16(bed.spatial_spread_basis_points);
    writer.u64(bed.medium_identity);
    writer.u64(bed.weather_or_faction_identity);
  }
  for (std::size_t index = 0U; index < event_count; ++index) {
    const auto &event = value.events[index];
    writer.u64(event.source_id);
    writer.u64(event.event_id);
    writer.u64(event.content_identity);
    writer.u64(event.motif_identity);
    writer.u64(event.path_signature);
    writer.u64(event.medium_identity);
    writer.u64(event.material_resonance_identity);
    writer.u8(static_cast<std::uint8_t>(event.motif));
    writer.u8(static_cast<std::uint8_t>(event.timbre));
    writer.u8(event.mode);
    writer.u8(event.priority);
    writer.u16(event.hidden_axis_mask);
    writer.u16(event.disclosed_hidden_axis_mask);
    writer.u16(event.gain_basis_points);
    writer.u16(event.distance_attenuation_basis_points);
    writer.u16(event.medium_absorption_basis_points);
    writer.u16(event.scattering_basis_points);
    writer.u16(event.spacetime_curvature_basis_points);
    writer.u16(event.redshift_basis_points);
    writer.u32(event.carrier_frequency_millihz);
    writer.u32(event.bandwidth_millihz);
    writer.u32(event.distance_q16);
    writer.u32(event.causal_delay_ticks);
    writer.u32(static_cast<std::uint32_t>(event.phase_turn_q31));
    writer.u16(event.attack_ms);
    writer.u16(event.release_ms);
    writer.u8(event.accessibility_critical ? 1U : 0U);
    writer.bytes(event.reserved0.data(), event.reserved0.size());
    writer.u64(event.caption_id);
    writer.u64(event.visual_cue_id);
    writer.u64(event.haptic_pattern_id);
    writer.u64(event.portal_destination_signature);
    writer.u64(event.causal_predecessor_id);
  }
  return writer.finish();
}

GeneratorStatusV1 build_universe_audio_v1(
    const UniverseAudioGenerationRequestV1 &request,
    UnverifiedUniverseAudioProposalV1 &output) noexcept {
  (void)output;
  std::uint8_t dimension = 0U;
  std::uint16_t active_mask = 0U;
  const auto request_status =
      validate_law_and_request(request, dimension, active_mask);
  if (request_status != GeneratorStatusV1::Ready) return request_status;
  const auto admission = ::latticewake::generation::manifest::v1::
      validate_procedural_manifest_authority_v1(
          *request.manifest, request.manifest_admission_capability);
  const auto execution = ::latticewake::generation::manifest::v1::
      validate_procedural_manifest_execution_v1(
          *request.manifest, request.manifest_execution_capability);
  if (admission != ManifestStatus::Ready || execution != ManifestStatus::Ready)
    return GeneratorStatusV1::ManifestAdmissionUnavailable;
  // E1 deliberately has no validator-owned promotion step. Even if the
  // reserved capability checks change later, this version cannot publish a
  // runtime asset.
  return GeneratorStatusV1::ManifestAdmissionUnavailable;
}

GeneratorStatusV1 propose_unverified_universe_audio_v1(
    const UniverseAudioGenerationRequestV1 &request,
    UnverifiedUniverseAudioProposalV1 &output) noexcept {
  std::uint8_t dimension = 0U;
  std::uint16_t active_mask = 0U;
  const auto request_status =
      validate_law_and_request(request, dimension, active_mask);
  if (request_status != GeneratorStatusV1::Ready) return request_status;
  if (request.control.work_budget == 0U ||
      request.control.work_budget > kMaximumWorkUnitsV1)
    return GeneratorStatusV1::WorkBudgetExceeded;
  if (request.material_count == 0U ||
      request.material_count > kMaximumMaterialResonancesV1 ||
      request.event_count > kMaximumEventsV1)
    return GeneratorStatusV1::CapacityExceeded;

  const auto *default_material = find_material(request, request.materials[0].material_id);
  if (default_material == nullptr) return GeneratorStatusV1::InvalidMedium;
  for (std::size_t index = 0U; index < request.material_count; ++index) {
    const auto status = validate_material(request.materials[index], dimension,
                                          request.universe_identity,
                                          request.world_identity);
    if (status != GeneratorStatusV1::Ready) return status;
    if (index != 0U && request.materials[index - 1U].material_id >=
                           request.materials[index].material_id)
      return GeneratorStatusV1::InvalidMaterial;
  }
  for (std::size_t index = 0U; index < request.event_count; ++index) {
    const auto &event = request.events[index];
    const auto status = validate_event_seed(
        event, active_mask, request.hidden_axis_signature_mask,
        default_material->material_id);
    if (status != GeneratorStatusV1::Ready) return status;
    if (index != 0U && request.events[index - 1U].event_id >= event.event_id)
      return GeneratorStatusV1::InvalidEvent;
    const auto medium_id = event.medium_identity == 0U
                               ? default_material->material_id
                               : event.medium_identity;
    if (find_material(request, medium_id) == nullptr)
      return GeneratorStatusV1::InvalidMedium;
    if (event.accessibility_critical &&
        (event.caption_id == 0U || event.visual_cue_id == 0U ||
         event.haptic_pattern_id == 0U))
      return GeneratorStatusV1::InvalidAccessibility;
  }

  UnverifiedUniverseAudioProposalV1 candidate{};
  candidate.version = kUniverseAudioGeneratorVersionV1;
  candidate.dimension = dimension;
  candidate.active_axis_mask = active_mask;
  candidate.hidden_axis_signature_mask = request.hidden_axis_signature_mask;
  candidate.universe_identity = request.universe_identity;
  candidate.world_identity = request.world_identity;
  candidate.content_identity = request.content_identity;
  candidate.receipt.status = GeneratorStatusV1::UnverifiedProposal;
  candidate.receipt.dimension = dimension;
  candidate.receipt.active_axis_mask = active_mask;
  candidate.receipt.hidden_axis_signature_mask =
      request.hidden_axis_signature_mask;
  candidate.receipt.manifest_digest = request.manifest->manifest_digest;
  candidate.receipt.universe_identity = request.universe_identity;
  candidate.receipt.world_identity = request.world_identity;
  candidate.receipt.law_head = request.law->law_head;
  candidate.receipt.law_digest = request.law->canonical_digest;
  candidate.receipt.content_identity = request.content_identity;
  candidate.receipt.medium_context_identity = request.medium_context_identity;
  candidate.receipt.semantic_only = true;
  candidate.receipt.procedural = true;
  candidate.receipt.melodic_imitation_forbidden = true;
  candidate.receipt.pcm_authority = false;
  candidate.receipt.proposal_only = true;
  candidate.receipt.admitted = false;
  candidate.receipt.runtime_asset = false;
  candidate.receipt.canonical_state = false;

  const auto &manifest = *request.manifest;
  const auto &manifest_mobius = manifest.mobius;
  candidate.mobius.topology_generation = manifest_mobius.topology_generation;
  candidate.mobius.color_generation = manifest_mobius.color_generation;
  candidate.mobius.spectral_generation = manifest_mobius.spectral_generation;
  candidate.mobius.spatial_generation = manifest_mobius.spatial_generation;
  candidate.mobius.audio_spectral_generation =
      manifest_mobius.audio_spectral_generation;
  candidate.mobius.audio_spatial_generation =
      manifest_mobius.audio_spatial_generation;
  candidate.mobius.audio_timbre_generation =
      manifest_mobius.audio_timbre_generation;
  candidate.mobius.video_spectral_seed = manifest_mobius.video_spectral_seed;
  candidate.mobius.video_spatial_seed = manifest_mobius.video_spatial_seed;
  candidate.mobius.audio_spectral_seed = manifest_mobius.audio_spectral_seed;
  candidate.mobius.audio_spatial_seed = manifest_mobius.audio_spatial_seed;
  candidate.mobius.spectral_seed = manifest_mobius.audio_spectral_seed;
  candidate.mobius.spatial_seed = manifest_mobius.audio_spatial_seed;
  candidate.mobius.audio_timbre_seed = manifest_mobius.audio_timbre_seed;
  candidate.mobius.binding_digest =
      compute_mobius_audio_binding_digest_v1(candidate.mobius);
  candidate.receipt.mobius_bound = true;

  candidate.wave_medium.contract_version =
      physics::transport::waves::v1::kWaveTransportContractVersionV1;
  candidate.wave_medium.medium_kind = default_material->kind;
  candidate.wave_medium.dimension = dimension;
  candidate.wave_medium.medium_identity = default_material->material_id;
  candidate.wave_medium.material_head = default_material->material_head;
  candidate.wave_medium.material_digest = default_material->canonical_digest;
  candidate.wave_medium.law_digest = request.law->canonical_digest;
  candidate.wave_medium.law_head = request.law->law_head;
  candidate.wave_medium.metric_head = request.law->metric_head;
  candidate.wave_medium.causal_head = request.law->causal_head;
  candidate.wave_medium.context_identity = compute_context_identity(
      *request.law, *default_material, request.medium_context_identity);
  candidate.receipt.medium_context_identity =
      candidate.wave_medium.context_identity;
  candidate.receipt.wave_identity_bound = true;

  std::uint64_t work_units = 0U;
  std::uint64_t cancellation_polls = 0U;
  for (std::size_t axis = 0U; axis < dimension; ++axis) {
    if (!consume_work(request.control, work_units, cancellation_polls)) {
      return cancelled(request.control) ? GeneratorStatusV1::Cancelled
                                        : GeneratorStatusV1::WorkBudgetExceeded;
    }
    const auto domain = world_domain_for(dimension);
    const auto key = hash_manifest_key(manifest, domain, kAxisTag, axis,
                                       request.world_identity,
                                       request.content_identity);
    auto &axis_output = candidate.axes[axis];
    axis_output.axis = static_cast<std::uint8_t>(axis);
    axis_output.active = 1U;
    axis_output.axis_identity = avalanche(key ^ UINT64_C(0x61786973));
    axis_output.interval_identity = avalanche(key ^ UINT64_C(0x696e74657276));
    const auto lower = static_cast<std::uint32_t>(
        kMinimumAccessibleCarrierMillihzV1 +
        (key % static_cast<std::uint64_t>(
                   kMaximumAccessibleCarrierMillihzV1 -
                   kMinimumAccessibleCarrierMillihzV1 - 70'000U)));
    const auto span = static_cast<std::uint32_t>(
        10'000U + (key >> 17U) % 70'000U);
    axis_output.lower_carrier_millihz = lower;
    axis_output.upper_carrier_millihz =
        lower + std::min<std::uint32_t>(span,
                                        kMaximumAccessibleCarrierMillihzV1 - lower);
    axis_output.center_carrier_millihz =
        lower + (axis_output.upper_carrier_millihz - lower) / 2U;
    axis_output.interval_millicents = static_cast<std::uint32_t>(
        100U + (key >> 29U) % 1'901U);
    axis_output.phase_turn_q15 =
        static_cast<std::uint16_t>((key >> 41U) & UINT64_C(0x7fff));
    if ((request.hidden_axis_signature_mask & (UINT16_C(1) << axis)) != 0U) {
      axis_output.hidden_axis_signature = static_cast<std::uint16_t>(
          ((key >> 23U) & UINT64_C(0xfffe)) | UINT64_C(1));
    }
    axis_output.caption_id = avalanche(key ^ UINT64_C(0x63617074696f6e));
    axis_output.visual_cue_id = avalanche(key ^ UINT64_C(0x76697375616c));
    axis_output.haptic_pattern_id = avalanche(key ^ UINT64_C(0x686170746963));
  }
  candidate.receipt.axis_count = dimension;
  candidate.receipt.hidden_axis_signature = hash_hidden_signature(
      candidate.axes, dimension, request.hidden_axis_signature_mask);

  candidate.receipt.timbre_family_count = static_cast<std::uint16_t>(
      std::min<std::size_t>(kMaximumTimbreFamiliesV1,
                            std::max<std::size_t>(4U, dimension - 1U)));
  for (std::size_t index = 0U; index < candidate.receipt.timbre_family_count;
       ++index) {
    if (!consume_work(request.control, work_units, cancellation_polls)) {
      return cancelled(request.control) ? GeneratorStatusV1::Cancelled
                                        : GeneratorStatusV1::WorkBudgetExceeded;
    }
    const auto key = hash_manifest_key(
        manifest, ManifestDomain::AudioTimbre, kTimbreTag, index,
        request.universe_identity, request.content_identity);
    auto &timbre = candidate.timbres[index];
    timbre.family_identity = avalanche(key ^ UINT64_C(0x66616d696c79));
    timbre.kind = static_cast<TimbreFamilyKindV1>(
        static_cast<std::uint8_t>(TimbreFamilyKindV1::GlassLattice) +
        static_cast<std::uint8_t>(key % 8U));
    timbre.mode_count = static_cast<std::uint8_t>(1U + (key >> 11U) % 6U);
    timbre.harmonicity_q15 =
        static_cast<std::uint16_t>(4'000U + (key >> 19U) % 27'001U);
    timbre.inharmonicity_q15 =
        static_cast<std::uint16_t>(500U + (key >> 27U) % 15'001U);
    timbre.transient_ms = static_cast<std::uint16_t>(
        8U + (key >> 35U) % 800U);
    timbre.noise_floor_basis_points = static_cast<std::uint16_t>(
        100U + (key >> 43U) % 1'501U);
    timbre.spectral_seed = avalanche(key ^ candidate.mobius.audio_spectral_seed);
    timbre.spatial_seed = avalanche(key ^ candidate.mobius.audio_spatial_seed);
  }

  candidate.receipt.material_resonance_count =
      static_cast<std::uint16_t>(request.material_count);
  for (std::size_t index = 0U; index < request.material_count; ++index) {
    if (!consume_work(request.control, work_units, cancellation_polls)) {
      return cancelled(request.control) ? GeneratorStatusV1::Cancelled
                                        : GeneratorStatusV1::WorkBudgetExceeded;
    }
    const auto &material = request.materials[index];
    const auto key = hash_manifest_key(
        manifest, ManifestDomain::Materials, kMaterialTag, index,
        material.material_id, material.canonical_digest);
    auto &resonance = candidate.material_resonances[index];
    resonance.material_id = material.material_id;
    resonance.material_head = material.material_head;
    resonance.resonance_identity = avalanche(key ^ UINT64_C(0x7265736f6e));
    resonance.medium_kind = material.kind;
    resonance.dimension = dimension;
    resonance.resonance_mode = static_cast<std::uint16_t>(1U + key % 48U);
    resonance.center_frequency_millihz = static_cast<std::uint32_t>(
        80'000U + (key >> 13U) % 17'000'001U);
    resonance.bandwidth_millihz = static_cast<std::uint32_t>(
        1'000U + (key >> 31U) % 500'001U);
    resonance.damping_basis_points = clamp_basis_points(
        static_cast<std::uint64_t>(material.absorption_basis_points) +
        (key >> 47U) % 2'001U);
    resonance.scattering_basis_points = clamp_basis_points(
        static_cast<std::uint64_t>(material.scattering_basis_points) +
        (key >> 53U) % 2'001U);
    resonance.absorption_basis_points = material.absorption_basis_points;
    resonance.phase_turn_q15 =
        static_cast<std::uint16_t>((key >> 7U) & UINT64_C(0x7fff));
  }

  candidate.receipt.ambient_bed_count = static_cast<std::uint16_t>(
      std::min<std::size_t>(kMaximumAmbientBedsV1, 3U + dimension / 3U));
  constexpr std::array<AmbientBedKindV1, 6U> kAmbientKinds = {
      AmbientBedKindV1::UniverseBed, AmbientBedKindV1::WeatherBed,
      AmbientBedKindV1::FactionBed, AmbientBedKindV1::CausalBed,
      AmbientBedKindV1::SeamBed, AmbientBedKindV1::MaterialBed};
  for (std::size_t index = 0U; index < candidate.receipt.ambient_bed_count;
       ++index) {
    if (!consume_work(request.control, work_units, cancellation_polls)) {
      return cancelled(request.control) ? GeneratorStatusV1::Cancelled
                                        : GeneratorStatusV1::WorkBudgetExceeded;
    }
    const auto kind = kAmbientKinds[index % kAmbientKinds.size()];
    const auto domain = domain_for_ambient_kind(kind);
    if (domain == ManifestDomain::Count)
      return GeneratorStatusV1::InvalidRequest;
    const auto key = hash_manifest_key(
        manifest, domain, kAmbientTag, index,
        request.world_identity, request.content_identity);
    auto &bed = candidate.ambient_beds[index];
    bed.bed_identity = avalanche(key ^ UINT64_C(0x626564));
    bed.kind = kind;
    bed.timbre = candidate.timbres[index % candidate.receipt.timbre_family_count].kind;
    bed.mode = static_cast<std::uint8_t>(key % kMaximumModesV1);
    bed.axis_mask = static_cast<std::uint16_t>(
        active_mask & static_cast<std::uint16_t>(key | UINT64_C(1)));
    bed.lower_frequency_millihz = static_cast<std::uint32_t>(
        30'000U + (key >> 9U) % 180'000U);
    bed.upper_frequency_millihz = static_cast<std::uint32_t>(
        2'000'000U + (key >> 25U) % 15'000'001U);
    bed.gain_basis_points = static_cast<std::uint16_t>(
        300U + (key >> 39U) % 1'201U);
    bed.spatial_spread_basis_points = static_cast<std::uint16_t>(
        2'000U + (key >> 51U) % 8'001U);
    bed.medium_identity = default_material->material_id;
    bed.weather_or_faction_identity = avalanche(
        key ^ static_cast<std::uint64_t>(kind));
  }

  std::uint16_t critical_count = 0U;
  for (std::size_t index = 0U; index < request.event_count; ++index) {
    if (!consume_work(request.control, work_units, cancellation_polls)) {
      return cancelled(request.control) ? GeneratorStatusV1::Cancelled
                                        : GeneratorStatusV1::WorkBudgetExceeded;
    }
    const auto &event = request.events[index];
    const auto domain = domain_for_motif(event.motif);
    if (domain == ManifestDomain::Count) return GeneratorStatusV1::InvalidEvent;
    const auto key = hash_manifest_key(manifest, domain, kEventTag, index,
                                       event.source_id ^ request.world_identity,
                                       event.content_identity ^ event.event_id ^
                                           request.law->law_head);
    const auto medium_id = event.medium_identity == 0U
                               ? default_material->material_id
                               : event.medium_identity;
    const auto *material = find_material(request, medium_id);
    if (material == nullptr) return GeneratorStatusV1::InvalidMedium;
    const std::size_t material_index = static_cast<std::size_t>(
        material - request.materials.data());
    auto &descriptor = candidate.events[index];
    descriptor.source_id = event.source_id;
    descriptor.event_id = event.event_id;
    descriptor.content_identity = event.content_identity;
    descriptor.motif_identity = avalanche(key ^ UINT64_C(0x6d6f746966));
    descriptor.path_signature = avalanche(
        key ^ static_cast<std::uint64_t>(event.causal_predecessor_id) ^
        static_cast<std::uint64_t>(event.portal_destination_signature));
    descriptor.medium_identity = medium_id;
    descriptor.material_resonance_identity =
        candidate.material_resonances[material_index].resonance_identity;
    descriptor.motif = event.motif;
    descriptor.timbre = candidate.timbres[index % candidate.receipt.timbre_family_count].kind;
    descriptor.mode = static_cast<std::uint8_t>(key % kMaximumModesV1);
    descriptor.priority = event.priority;
    descriptor.hidden_axis_mask = event.hidden_axis_mask;
    descriptor.disclosed_hidden_axis_mask = event.disclosed_hidden_axis_mask;
    descriptor.distance_q16 = event.distance_q16;
    descriptor.distance_attenuation_basis_points =
        derive_distance_attenuation(event.distance_q16);
    descriptor.medium_absorption_basis_points = material->absorption_basis_points;
    descriptor.scattering_basis_points = material->scattering_basis_points;
    descriptor.spacetime_curvature_basis_points = static_cast<std::uint16_t>(
        100U + (key >> 21U) % 4'901U);
    descriptor.redshift_basis_points = static_cast<std::uint16_t>(
        (static_cast<std::uint64_t>(event.local_velocity_q16) / 256U +
         event.distance_q16 / 1'024U + (key >> 44U) % 501U) % 5'001U);
    if (event.accessibility_critical) {
      ++critical_count;
      if (critical_count > 8U) return GeneratorStatusV1::CapacityExceeded;
      descriptor.carrier_frequency_millihz = static_cast<std::uint32_t>(
          kMinimumAccessibleCarrierMillihzV1 +
          (key % static_cast<std::uint64_t>(
                     kMaximumAccessibleCarrierMillihzV1 -
                     kMinimumAccessibleCarrierMillihzV1)));
    } else {
      descriptor.carrier_frequency_millihz = static_cast<std::uint32_t>(
          80'000U + (key >> 5U) %
                         static_cast<std::uint64_t>(
                             kMaximumCarrierMillihzV1 - 80'000U -
                             600'001U));
    }
    descriptor.bandwidth_millihz = static_cast<std::uint32_t>(
        1'000U + (key >> 33U) % 600'001U);
    descriptor.gain_basis_points = derive_gain(
        event, descriptor.medium_absorption_basis_points,
        descriptor.scattering_basis_points,
        descriptor.distance_attenuation_basis_points);
    bool overflow = false;
    const auto travel_ticks = static_cast<std::uint64_t>(event.distance_q16) /
                                  65'536U + 1U;
    const auto delay = safe_add(event.causal_delay_ticks, travel_ticks, overflow);
    if (overflow || delay > std::numeric_limits<std::uint32_t>::max())
      return GeneratorStatusV1::ArithmeticOverflow;
    descriptor.causal_delay_ticks = static_cast<std::uint32_t>(delay);
    descriptor.phase_turn_q31 = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(key & UINT64_C(0x7fffffff)));
    descriptor.attack_ms = static_cast<std::uint16_t>(
        5U + (key >> 12U) % 500U);
    descriptor.release_ms = static_cast<std::uint16_t>(
        30U + (key >> 20U) % 1'500U);
    descriptor.accessibility_critical = event.accessibility_critical;
    descriptor.caption_id = event.caption_id;
    descriptor.visual_cue_id = event.visual_cue_id;
    descriptor.haptic_pattern_id = event.haptic_pattern_id;
    descriptor.portal_destination_signature = event.portal_destination_signature;
    descriptor.causal_predecessor_id = event.causal_predecessor_id;
    if (descriptor.accessibility_critical &&
        (descriptor.carrier_frequency_millihz <
             kMinimumAccessibleCarrierMillihzV1 ||
         descriptor.carrier_frequency_millihz >
             kMaximumAccessibleCarrierMillihzV1))
      return GeneratorStatusV1::InvalidAccessibility;
  }
  candidate.receipt.event_count = static_cast<std::uint16_t>(request.event_count);
  candidate.receipt.critical_event_count = critical_count;
  candidate.receipt.mode_count = static_cast<std::uint16_t>(
      std::min<std::size_t>(kMaximumModesV1,
                            static_cast<std::size_t>(request.event_count) +
                                candidate.receipt.ambient_bed_count));
  candidate.receipt.work_units = work_units;
  candidate.receipt.cancellation_polls = cancellation_polls;
  fill_codec_descriptor(request, candidate, candidate);
  if (candidate.codec_descriptor.object_count > 8U ||
      candidate.codec_descriptor.rendered_voice_count > 32U ||
      candidate.codec_descriptor.critical_cue_count >
          candidate.codec_descriptor.object_count)
    return GeneratorStatusV1::CapacityExceeded;
  candidate.receipt.proposal_digest =
      compute_universe_audio_proposal_digest_v1(candidate);
  if (validate_unverified_universe_audio_proposal_v1(candidate) !=
      GeneratorStatusV1::UnverifiedProposal)
    return GeneratorStatusV1::NonCanonicalDigest;
  output = candidate;
  return GeneratorStatusV1::UnverifiedProposal;
}

GeneratorStatusV1 validate_unverified_universe_audio_proposal_v1(
    const UnverifiedUniverseAudioProposalV1 &value) noexcept {
  if (value.version != kUniverseAudioGeneratorVersionV1 ||
      !is_dimension(value.dimension) ||
      value.active_axis_mask != full_axis_mask(value.dimension) ||
      (value.hidden_axis_signature_mask & ~value.active_axis_mask) != 0U ||
      value.universe_identity == 0U || value.world_identity == 0U ||
      value.content_identity == 0U ||
      value.receipt.status != GeneratorStatusV1::UnverifiedProposal ||
      value.receipt.dimension != value.dimension ||
      value.receipt.active_axis_mask != value.active_axis_mask ||
      value.receipt.hidden_axis_signature_mask != value.hidden_axis_signature_mask ||
      value.receipt.manifest_digest == 0U || value.receipt.law_head == 0U ||
      value.receipt.law_digest == 0U ||
      value.receipt.medium_context_identity == 0U ||
      !value.receipt.proposal_only || value.receipt.admitted ||
      value.receipt.runtime_asset || value.receipt.canonical_state ||
      !value.receipt.semantic_only ||
      !value.receipt.procedural || !value.receipt.melodic_imitation_forbidden ||
      value.receipt.pcm_authority || !value.receipt.mobius_bound ||
      !value.receipt.wave_identity_bound ||
      value.mobius.version != kUniverseAudioGeneratorVersionV1 ||
      value.mobius.spectral_topology != codec::mobius::TopologyV1::Mobius ||
      value.mobius.spatial_topology != codec::mobius::TopologyV1::Mobius ||
      value.mobius.spectral_seam_orientation !=
          codec::mobius::OrientationV1::Reflected ||
      value.mobius.spatial_seam_orientation !=
          codec::mobius::OrientationV1::Reflected ||
      value.mobius.half_twist_count != 1U ||
      value.mobius.orientation_reversal != 1U ||
      value.mobius.seam_identification != 1U || value.mobius.reserved != 0U ||
      value.mobius.topology_generation == 0U ||
      value.mobius.color_generation == 0U ||
      value.mobius.spectral_generation == 0U ||
      value.mobius.spatial_generation == 0U ||
      value.mobius.audio_spectral_generation == 0U ||
      value.mobius.audio_spatial_generation == 0U ||
      value.mobius.audio_timbre_generation == 0U ||
      value.mobius.video_spectral_seed == 0U ||
      value.mobius.video_spatial_seed == 0U ||
      value.mobius.audio_spectral_seed == 0U ||
      value.mobius.audio_spatial_seed == 0U ||
      value.mobius.spectral_seed == 0U || value.mobius.spatial_seed == 0U ||
      value.mobius.audio_timbre_seed == 0U ||
      value.mobius.spectral_seed != value.mobius.audio_spectral_seed ||
      value.mobius.spatial_seed != value.mobius.audio_spatial_seed ||
      value.mobius.binding_digest !=
          compute_mobius_audio_binding_digest_v1(value.mobius)) {
    return GeneratorStatusV1::NonCanonicalDigest;
  }
  if (value.receipt.axis_count != value.dimension ||
      value.receipt.timbre_family_count < 4U ||
      value.receipt.timbre_family_count > kMaximumTimbreFamiliesV1 ||
      value.receipt.material_resonance_count == 0U ||
      value.receipt.material_resonance_count > kMaximumMaterialResonancesV1 ||
      value.receipt.ambient_bed_count == 0U ||
      value.receipt.ambient_bed_count > kMaximumAmbientBedsV1 ||
      value.receipt.event_count > kMaximumEventsV1 ||
      value.receipt.critical_event_count > value.receipt.event_count ||
      value.receipt.critical_event_count > 8U ||
      value.receipt.mode_count > kMaximumModesV1 ||
      value.receipt.work_units == 0U || value.receipt.cancellation_polls == 0U)
    return GeneratorStatusV1::CapacityExceeded;
  if (value.wave_medium.contract_version !=
          physics::transport::waves::v1::kWaveTransportContractVersionV1 ||
      !is_valid_medium(value.wave_medium.medium_kind) ||
      value.wave_medium.dimension != value.dimension ||
      value.wave_medium.reserved0 != 0U || value.wave_medium.reserved1 != 0U ||
      value.wave_medium.medium_identity == 0U ||
      value.wave_medium.material_head == 0U ||
      value.wave_medium.material_digest == 0U ||
      value.wave_medium.law_digest == 0U || value.wave_medium.law_head == 0U ||
      value.wave_medium.metric_head == 0U || value.wave_medium.causal_head == 0U ||
      value.wave_medium.context_identity == 0U ||
      value.wave_medium.law_digest != value.receipt.law_digest ||
      value.wave_medium.law_head != value.receipt.law_head ||
      value.wave_medium.context_identity != value.receipt.medium_context_identity)
    return GeneratorStatusV1::InvalidMedium;
  const auto &codec = value.codec_descriptor;
  if (codec.topology != codec::lsc::v2::Topology::Mobius ||
      codec.seam_orientation != codec::lsc::v2::Orientation::Reflected ||
      codec.phase_policy == 0U || codec.object_count > 8U ||
      codec.rendered_voice_count > 32U ||
      codec.critical_cue_count > codec.object_count ||
      codec.sample_rate_hz < 8'000U || codec.sample_rate_hz > 384'000U ||
      codec.time_bins == 0U || codec.frequency_bins < 3U ||
      codec.spectral_basis_id == 0U || codec.spatial_basis_id == 0U ||
      codec.object_layout_id == 0U ||
      codec.hidden_axis_signature_mask != value.hidden_axis_signature_mask)
    return GeneratorStatusV1::InvalidRequest;
  if (codec.critical_cue_count != value.receipt.critical_event_count)
    return GeneratorStatusV1::InvalidAccessibility;

  for (std::size_t index = 0U; index < value.dimension; ++index) {
    const auto &axis = value.axes[index];
    if (axis.axis != index || axis.active != 1U || axis.reserved != 0U ||
        axis.axis_identity == 0U || axis.interval_identity == 0U ||
        axis.lower_carrier_millihz < kMinimumAccessibleCarrierMillihzV1 ||
        axis.upper_carrier_millihz < axis.lower_carrier_millihz ||
        axis.upper_carrier_millihz > kMaximumAccessibleCarrierMillihzV1 ||
        axis.center_carrier_millihz < axis.lower_carrier_millihz ||
        axis.center_carrier_millihz > axis.upper_carrier_millihz ||
        axis.interval_millicents == 0U || axis.caption_id == 0U ||
        axis.visual_cue_id == 0U || axis.haptic_pattern_id == 0U ||
        ((value.hidden_axis_signature_mask & (UINT16_C(1) << index)) != 0U &&
         axis.hidden_axis_signature == 0U))
      return GeneratorStatusV1::InvalidRequest;
  }
  if (hash_hidden_signature(value.axes, value.dimension,
                            value.hidden_axis_signature_mask) !=
      value.receipt.hidden_axis_signature)
    return GeneratorStatusV1::NonCanonicalDigest;
  for (std::size_t index = 0U; index < value.receipt.timbre_family_count;
       ++index) {
    const auto &timbre = value.timbres[index];
    if (timbre.family_identity == 0U || !is_valid_timbre(timbre.kind) ||
        timbre.mode_count == 0U || timbre.harmonicity_q15 > 32'767U ||
        timbre.inharmonicity_q15 > 32'767U || timbre.transient_ms == 0U ||
        timbre.noise_floor_basis_points > kBasisPointsOneV1 ||
        timbre.spectral_seed == 0U || timbre.spatial_seed == 0U)
      return GeneratorStatusV1::InvalidRequest;
  }
  for (std::size_t index = 0U; index < value.receipt.material_resonance_count;
       ++index) {
    const auto &material = value.material_resonances[index];
    if (material.material_id == 0U || material.material_head == 0U ||
        material.resonance_identity == 0U || !is_valid_medium(material.medium_kind) ||
        material.dimension != value.dimension || material.resonance_mode == 0U ||
        material.center_frequency_millihz == 0U ||
        material.center_frequency_millihz > kMaximumCarrierMillihzV1 ||
        material.bandwidth_millihz == 0U ||
        material.damping_basis_points > kBasisPointsOneV1 ||
        material.scattering_basis_points > kBasisPointsOneV1 ||
        material.absorption_basis_points > kBasisPointsOneV1)
      return GeneratorStatusV1::InvalidMaterial;
  }
  for (std::size_t index = 0U; index < value.receipt.ambient_bed_count;
       ++index) {
    const auto &bed = value.ambient_beds[index];
    if (bed.bed_identity == 0U || !is_valid_ambient_kind(bed.kind) ||
        !is_valid_timbre(bed.timbre) || bed.axis_mask == 0U ||
        (bed.axis_mask & ~value.active_axis_mask) != 0U ||
        bed.lower_frequency_millihz == 0U ||
        bed.upper_frequency_millihz < bed.lower_frequency_millihz ||
        bed.upper_frequency_millihz > kMaximumCarrierMillihzV1 ||
        bed.gain_basis_points > kBasisPointsOneV1 ||
        bed.spatial_spread_basis_points > kBasisPointsOneV1 ||
        bed.medium_identity == 0U || bed.weather_or_faction_identity == 0U)
      return GeneratorStatusV1::InvalidRequest;
  }
  std::uint16_t critical_count = 0U;
  for (std::size_t index = 0U; index < value.receipt.event_count; ++index) {
    const auto &event = value.events[index];
    if (event.source_id == 0U || event.event_id == 0U ||
        event.content_identity == 0U || event.motif_identity == 0U ||
        event.path_signature == 0U || event.medium_identity == 0U ||
        event.material_resonance_identity == 0U || !is_valid_motif(event.motif) ||
        !is_valid_timbre(event.timbre) ||
        (event.hidden_axis_mask & ~value.active_axis_mask) != 0U ||
        (event.disclosed_hidden_axis_mask & ~event.hidden_axis_mask) != 0U ||
        event.gain_basis_points > kBasisPointsOneV1 ||
        event.distance_attenuation_basis_points > kBasisPointsOneV1 ||
        event.medium_absorption_basis_points > kBasisPointsOneV1 ||
        event.scattering_basis_points > kBasisPointsOneV1 ||
        event.spacetime_curvature_basis_points > kBasisPointsOneV1 ||
        event.redshift_basis_points > kBasisPointsOneV1 ||
        event.carrier_frequency_millihz == 0U ||
        event.carrier_frequency_millihz > kMaximumCarrierMillihzV1 ||
        event.bandwidth_millihz == 0U ||
        static_cast<std::uint64_t>(event.carrier_frequency_millihz) +
                event.bandwidth_millihz >
            kMaximumCarrierMillihzV1 ||
        event.attack_ms == 0U ||
        event.release_ms == 0U)
      return GeneratorStatusV1::InvalidEvent;
    if (index != 0U && value.events[index - 1U].event_id >= event.event_id)
      return GeneratorStatusV1::InvalidEvent;
    if (event.accessibility_critical) {
      ++critical_count;
      if (event.carrier_frequency_millihz <
              kMinimumAccessibleCarrierMillihzV1 ||
          event.carrier_frequency_millihz >
              kMaximumAccessibleCarrierMillihzV1 || event.caption_id == 0U ||
          event.visual_cue_id == 0U || event.haptic_pattern_id == 0U)
        return GeneratorStatusV1::InvalidAccessibility;
    }
    if ((event.hidden_axis_mask & ~value.hidden_axis_signature_mask) != 0U ||
        (event.motif == MotifKindV1::Portal &&
         event.portal_destination_signature == 0U) ||
        (event.motif == MotifKindV1::CausalArrival &&
         event.causal_predecessor_id == 0U))
      return GeneratorStatusV1::InvalidEvent;
  }
  if (critical_count != value.receipt.critical_event_count ||
      critical_count != codec.critical_cue_count ||
      compute_universe_audio_proposal_digest_v1(value) !=
          value.receipt.proposal_digest)
    return GeneratorStatusV1::NonCanonicalDigest;
  return GeneratorStatusV1::UnverifiedProposal;
}

const char *generator_status_name_v1(const GeneratorStatusV1 status) noexcept {
  switch (status) {
  case GeneratorStatusV1::Ready:
    return "ready";
  case GeneratorStatusV1::UnverifiedProposal:
    return "unverified-proposal";
  case GeneratorStatusV1::ManifestAdmissionUnavailable:
    return "manifest-admission-unavailable";
  case GeneratorStatusV1::Cancelled:
    return "cancelled";
  case GeneratorStatusV1::InvalidRequest:
    return "invalid-request";
  case GeneratorStatusV1::InvalidManifest:
    return "invalid-manifest";
  case GeneratorStatusV1::InvalidLaw:
    return "invalid-law";
  case GeneratorStatusV1::InvalidDimension:
    return "invalid-dimension";
  case GeneratorStatusV1::InvalidAxisMask:
    return "invalid-axis-mask";
  case GeneratorStatusV1::InvalidContentIdentity:
    return "invalid-content-identity";
  case GeneratorStatusV1::InvalidMedium:
    return "invalid-medium";
  case GeneratorStatusV1::InvalidMaterial:
    return "invalid-material";
  case GeneratorStatusV1::InvalidEvent:
    return "invalid-event";
  case GeneratorStatusV1::InvalidFrequency:
    return "invalid-frequency";
  case GeneratorStatusV1::InvalidAccessibility:
    return "invalid-accessibility";
  case GeneratorStatusV1::CapacityExceeded:
    return "capacity-exceeded";
  case GeneratorStatusV1::WorkBudgetExceeded:
    return "work-budget-exceeded";
  case GeneratorStatusV1::MobiusBindingRejected:
    return "mobius-binding-rejected";
  case GeneratorStatusV1::NonCanonicalDigest:
    return "non-canonical-digest";
  case GeneratorStatusV1::ArithmeticOverflow:
    return "arithmetic-overflow";
  }
  return "unknown";
}

} // namespace latticewake::audio::generation::universe::v1
