#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "codec/mobius/mobius_topology_v1.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::universe::worldgen::presentation::v1 {

namespace substrate = universe::worldgen::high_dimensions::v1;
namespace mobius = latticewake::codec::mobius;

// PAW-V1 is a presentation-only adapter.  It turns an admitted sparse world
// transaction into deterministic palette/material/lighting controls.  It is
// deliberately not a world generator, a codec, or canonical simulation
// state.  In particular, it never enumerates a dimensional hypervolume.
constexpr std::uint32_t kAdapterVersionV1 = 1U;
constexpr std::uint64_t kAdapterIdentityV1 =
    UINT64_C(0x5041572d50524f31); // "PAW-PRO1"
constexpr std::size_t kMaximumPaletteBandsV1 = 64U;
constexpr std::size_t kMaximumMaterialDescriptorsV1 =
    substrate::kMaximumChunkNodesV1;
constexpr std::size_t kMaximumLightingDescriptorsV1 =
    substrate::kMaximumChunkNodesV1;
constexpr std::size_t kMaximumRegionDescriptorsV1 =
    substrate::kMaximumChunkNodesV1 + substrate::kMaximumChunkSeamsV1;
constexpr std::size_t kMaximumSemanticPatternsV1 = 64U;

// These are public domains.  A future adapter or codec may not silently
// reuse one: all procedural fields are separated from substrate generation,
// and from one another, by these values.
constexpr std::uint64_t kWorldPresentationDomainV1 =
    UINT64_C(0x5041572d574f524c);
constexpr std::uint64_t kSpectralPaletteDomainV1 =
    UINT64_C(0x5041572d53504543);
constexpr std::uint64_t kSpatialMaterialDomainV1 =
    UINT64_C(0x5041572d4d41544c);
constexpr std::uint64_t kSpatialLightingDomainV1 =
    UINT64_C(0x5041572d4c495447);
constexpr std::uint64_t kSemanticPatternDomainV1 =
    UINT64_C(0x5041572d53454d41);
constexpr std::uint64_t kAccessibilityDomainV1 =
    UINT64_C(0x5041572d41434353);
constexpr std::uint64_t kReceiptDomainV1 =
    UINT64_C(0x5041572d52435054);

enum class StatusV1 : std::uint8_t {
  Valid = 0,
  NullInput,
  UnsupportedVersion,
  InvalidWorld,
  InvalidWorldReceipt,
  InvalidChunk,
  InvalidChunkReceipt,
  InvalidLawReceipt,
  InvalidPlaneReceipt,
  InvalidGenerationKey,
  UnsupportedDimension,
  InvalidTopology,
  CodecSeamRejected,
  Cancelled,
  WorkBudgetExceeded,
  ArithmeticOverflow,
};

enum class OrientationV1 : std::uint8_t { Normal = 1, Reflected = 2 };

// The world receipt binds the immutable manifest and the session schema.  It
// is intentionally redundant with the manifest: consumers can reject a
// stale or cross-world receipt before examining generated presentation data.
struct WorldReceiptV1 final {
  std::uint32_t version = kAdapterVersionV1;
  std::uint64_t manifest_digest = 0;
  std::uint64_t universe_identity = 0;
  std::uint64_t world_identity = 0;
  std::uint8_t dimension = 0;
  std::uint64_t axis_schema_digest = 0;
  std::uint64_t topology_epoch = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t evidence_head = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const WorldReceiptV1 &,
                                   const WorldReceiptV1 &) = default;
};

// Laws are a separate receipt because presentation must not infer a visual
// rule from a stale world digest.  All law fields that affect a palette,
// warning pattern, or spatial twist are carried and authenticated here.
struct LawReceiptV1 final {
  std::uint32_t version = kAdapterVersionV1;
  std::uint64_t law_head = 0;
  std::uint64_t time_law_generation = 0;
  std::uint64_t causality_law_generation = 0;
  std::uint64_t boundary_law_generation = 0;
  std::uint64_t matter_law_generation = 0;
  std::uint64_t canonical_tick_unit_identity = 0;
  std::int64_t ordinary_corridor_delta_cells = 0;
  std::int8_t seam_rotation_quarter_turns = 0;
  std::uint32_t maximum_risk_basis_points = 0;
  std::uint64_t minimum_transit_ticks = 0;
  std::uint64_t minimum_cooldown_ticks = 0;
  bool axes_are_spatial_only = false;
  bool seam_non_plane_coordinates_are_preserved = false;
  bool causal_predecessor_must_not_be_later = false;
  bool gpu_canonical_authority_forbidden = false;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const LawReceiptV1 &,
                                   const LawReceiptV1 &) = default;
};

// A plane receipt binds the selected sparse chunk's actual inverse seam pair
// to the manifest's canonical plane witness.  The adapter never reimplements
// seam coordinate math; the codec's public Möbius authority verifies the
// one-twist frame independently below.
struct PlaneReceiptV1 final {
  std::uint32_t version = kAdapterVersionV1;
  std::uint64_t plane_identity = 0;
  std::uint8_t axis_a = 0;
  std::uint8_t axis_b = 0;
  std::array<std::int64_t, universe::kAxisCapacity> witness_chunk_minimum_cell{};
  std::uint64_t forward_seam_identity = 0;
  std::uint64_t inverse_seam_identity = 0;
  std::int8_t quarter_turn = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const PlaneReceiptV1 &,
                                   const PlaneReceiptV1 &) = default;
};

// ChunkAdmissionV1 is the world generator's exact admission receipt.  This
// wrapper additionally pins the generated transaction's immutable accounting
// fields so a presentation worker cannot accidentally consume another chunk's
// admission evidence.
struct ChunkReceiptV1 final {
  std::uint32_t version = kAdapterVersionV1;
  substrate::ChunkAdmissionV1 admission{};
  std::uint64_t generation_key_digest = 0;
  std::uint64_t generation_work_units = 0;
  std::uint32_t logical_resident_bytes = 0;
  std::uint64_t receipt_digest = 0;

  friend constexpr bool operator==(const ChunkReceiptV1 &,
                                   const ChunkReceiptV1 &) = default;
};

// The source key is the already-admitted substrate generation key.  Domains
// are explicit rather than hidden in an implementation constant so a replay,
// training capture, or another consumer can record exactly which procedural
// stream was requested.
struct DomainSeparatedGenerationKeyV1 final {
  substrate::GenerationKeyV1 substrate_key{};
  std::uint64_t adapter_domain = kWorldPresentationDomainV1;
  std::uint64_t spectral_domain = kSpectralPaletteDomainV1;
  std::uint64_t spatial_material_domain = kSpatialMaterialDomainV1;
  std::uint64_t spatial_lighting_domain = kSpatialLightingDomainV1;
  std::uint64_t semantic_domain = kSemanticPatternDomainV1;
  std::uint64_t accessibility_domain = kAccessibilityDomainV1;

  friend constexpr bool operator==(const DomainSeparatedGenerationKeyV1 &,
                                   const DomainSeparatedGenerationKeyV1 &) =
      default;
};

struct PresentationControlV1 final {
  const std::atomic_bool *cancel_requested = nullptr;
  // Zero means no adapter work limit.  A non-zero limit is a deterministic
  // transaction boundary, not a game-content cap.
  std::uint64_t maximum_work_units = 0;
  // Zero disables deterministic cancellation.  Otherwise cancellation is
  // observed once emitted work reaches this value.
  std::uint64_t cancel_after_work_units = 0;
  // Scheduling is advisory and cannot affect bytes or digest.
  std::uint16_t worker_count_hint = 1U;
};

struct PaletteControlPointV1 final {
  std::uint64_t identity = 0;
  std::uint8_t band = 0;
  OrientationV1 orientation = OrientationV1::Normal;
  std::uint16_t hue_turn_q16 = 0;
  std::uint16_t chroma_q15 = 0;
  std::uint16_t lightness_q15 = 0;
  std::uint16_t luminance_q15 = 0;
  // This mask is semantic metadata only; it is retained when color is ablated.
  std::uint16_t semantic_pattern_mask = 0;

  friend constexpr bool operator==(const PaletteControlPointV1 &,
                                   const PaletteControlPointV1 &) = default;
};

struct MaterialDescriptorV1 final {
  std::uint64_t identity = 0;
  std::uint64_t source_node_identity = 0;
  std::uint8_t palette_band = 0;
  OrientationV1 orientation = OrientationV1::Normal;
  std::uint16_t roughness_q15 = 0;
  std::uint16_t metallic_q15 = 0;
  std::uint16_t transmission_q15 = 0;
  std::uint16_t emission_q15 = 0;
  std::uint32_t semantic_mask = 0;

  friend constexpr bool operator==(const MaterialDescriptorV1 &,
                                   const MaterialDescriptorV1 &) = default;
};

struct LightingDescriptorV1 final {
  std::uint64_t identity = 0;
  std::uint64_t source_node_identity = 0;
  OrientationV1 orientation = OrientationV1::Normal;
  std::int16_t direction_x_q15 = 0;
  std::int16_t direction_y_q15 = 0;
  std::int16_t direction_z_q15 = 0;
  std::uint16_t intensity_q15 = 0;
  std::uint16_t temperature_q15 = 0;
  std::uint8_t first_band = 0;
  std::uint8_t last_band = 0;
  std::uint32_t semantic_mask = 0;

  friend constexpr bool operator==(const LightingDescriptorV1 &,
                                   const LightingDescriptorV1 &) = default;
};

enum class RegionKindV1 : std::uint8_t { Node = 1, Seam = 2 };

struct RegionDescriptorV1 final {
  std::uint64_t identity = 0;
  std::uint64_t source_identity = 0;
  RegionKindV1 kind = RegionKindV1::Node;
  OrientationV1 orientation = OrientationV1::Normal;
  std::uint16_t spatial_u = 0;
  std::uint16_t spatial_v = 0;
  std::uint8_t palette_band = 0;
  std::uint64_t semantic_mask = 0;

  friend constexpr bool operator==(const RegionDescriptorV1 &,
                                   const RegionDescriptorV1 &) = default;
};

enum class SemanticPatternKindV1 : std::uint8_t {
  AxisContour = 1,
  RouteRibbon = 2,
  PortalPreview = 3,
  SeamReflection = 4,
  CutsetWarning = 5,
  HabitatMarker = 6,
  ResourceMarker = 7,
  EventMarker = 8,
};

struct SemanticPatternV1 final {
  std::uint64_t identity = 0;
  std::uint64_t source_identity = 0;
  SemanticPatternKindV1 kind = SemanticPatternKindV1::AxisContour;
  std::uint8_t axis_index = 0;
  std::uint8_t severity = 0;
  std::uint16_t glyph_code = 0;
  std::uint16_t pulse_q15 = 0;
  std::uint64_t semantic_mask = 0;

  friend constexpr bool operator==(const SemanticPatternV1 &,
                                   const SemanticPatternV1 &) = default;
};

struct AccessibilityDescriptorV1 final {
  bool color_ablation = false;
  std::uint8_t non_color_pattern_count = 0;
  std::uint16_t required_non_color_channel_mask = 0;
  std::uint64_t ablation_domain = kAccessibilityDomainV1;
  std::uint64_t pattern_digest = 0;

  friend constexpr bool operator==(const AccessibilityDescriptorV1 &,
                                   const AccessibilityDescriptorV1 &) =
      default;
};

struct PresentationRequestV1 final {
  const substrate::HighDimensionWorldManifestV1 *world = nullptr;
  const substrate::SparseChunkV1 *chunk = nullptr;
  const WorldReceiptV1 *world_receipt = nullptr;
  const ChunkReceiptV1 *chunk_receipt = nullptr;
  const LawReceiptV1 *law_receipt = nullptr;
  const PlaneReceiptV1 *plane_receipt = nullptr;
  DomainSeparatedGenerationKeyV1 generation_key{};
  bool accessibility_color_ablation = false;
  PresentationControlV1 control{};
};

struct PresentationDescriptorV1 final {
  std::uint32_t version = kAdapterVersionV1;
  std::uint64_t adapter_identity = kAdapterIdentityV1;
  std::uint64_t manifest_digest = 0;
  std::uint64_t generation_key_digest = 0;
  std::uint64_t chunk_digest = 0;
  std::uint64_t law_receipt_digest = 0;
  std::uint64_t plane_receipt_digest = 0;
  mobius::TopologyV1 spectral_topology = mobius::TopologyV1::Planar;
  mobius::TopologyV1 spatial_topology = mobius::TopologyV1::Planar;
  mobius::SeamReceiptV1 spectral_seam{};
  mobius::SeamReceiptV1 spatial_seam{};
  std::uint8_t palette_count = 0;
  std::uint8_t material_count = 0;
  std::uint8_t lighting_count = 0;
  std::uint8_t region_count = 0;
  std::uint8_t pattern_count = 0;
  std::uint64_t generation_work_units = 0;
  std::array<PaletteControlPointV1, kMaximumPaletteBandsV1> palette{};
  std::array<MaterialDescriptorV1, kMaximumMaterialDescriptorsV1> materials{};
  std::array<LightingDescriptorV1, kMaximumLightingDescriptorsV1> lighting{};
  std::array<RegionDescriptorV1, kMaximumRegionDescriptorsV1> regions{};
  std::array<SemanticPatternV1, kMaximumSemanticPatternsV1> patterns{};
  AccessibilityDescriptorV1 accessibility{};
  std::uint64_t descriptor_digest = 0;

  friend constexpr bool operator==(const PresentationDescriptorV1 &left,
                                   const PresentationDescriptorV1 &right) {
    return left.version == right.version &&
           left.adapter_identity == right.adapter_identity &&
           left.manifest_digest == right.manifest_digest &&
           left.generation_key_digest == right.generation_key_digest &&
           left.chunk_digest == right.chunk_digest &&
           left.law_receipt_digest == right.law_receipt_digest &&
           left.plane_receipt_digest == right.plane_receipt_digest &&
           left.spectral_topology == right.spectral_topology &&
           left.spatial_topology == right.spatial_topology &&
           left.spectral_seam.topology == right.spectral_seam.topology &&
           left.spectral_seam.seam_pairs_checked ==
               right.spectral_seam.seam_pairs_checked &&
           left.spectral_seam.work_units == right.spectral_seam.work_units &&
           left.spectral_seam.cancellation_polls ==
               right.spectral_seam.cancellation_polls &&
           left.spectral_seam.seam_hash == right.spectral_seam.seam_hash &&
           left.spatial_seam.topology == right.spatial_seam.topology &&
           left.spatial_seam.seam_pairs_checked ==
               right.spatial_seam.seam_pairs_checked &&
           left.spatial_seam.work_units == right.spatial_seam.work_units &&
           left.spatial_seam.cancellation_polls ==
               right.spatial_seam.cancellation_polls &&
           left.spatial_seam.seam_hash == right.spatial_seam.seam_hash &&
           left.palette_count == right.palette_count &&
           left.material_count == right.material_count &&
           left.lighting_count == right.lighting_count &&
           left.region_count == right.region_count &&
           left.pattern_count == right.pattern_count &&
           left.generation_work_units == right.generation_work_units &&
           left.palette == right.palette && left.materials == right.materials &&
           left.lighting == right.lighting && left.regions == right.regions &&
           left.patterns == right.patterns &&
           left.accessibility == right.accessibility &&
           left.descriptor_digest == right.descriptor_digest;
  }
};

[[nodiscard]] StatusV1 make_world_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    WorldReceiptV1 &output) noexcept;
[[nodiscard]] StatusV1 make_chunk_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    const substrate::SparseChunkV1 &chunk,
    const substrate::ChunkAdmissionV1 &admission,
    ChunkReceiptV1 &output) noexcept;
[[nodiscard]] StatusV1 make_law_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    LawReceiptV1 &output) noexcept;
[[nodiscard]] StatusV1 make_plane_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    const substrate::SparseChunkV1 &chunk,
    PlaneReceiptV1 &output) noexcept;

[[nodiscard]] std::uint64_t compute_world_receipt_digest(
    const WorldReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t compute_chunk_receipt_digest(
    const ChunkReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t compute_law_receipt_digest(
    const LawReceiptV1 &receipt) noexcept;
[[nodiscard]] std::uint64_t compute_plane_receipt_digest(
    const PlaneReceiptV1 &receipt) noexcept;

// The transaction is copy-commit: output is unchanged on every non-Valid
// status.  Work is proportional to emitted palette points, sparse chunk
// records, and semantic patterns; no dimensional hypervolume is allocated or
// traversed.
[[nodiscard]] StatusV1 build_presentation_descriptor(
    const PresentationRequestV1 &request,
    PresentationDescriptorV1 &output) noexcept;

[[nodiscard]] const char *status_name(StatusV1 status) noexcept;

} // namespace latticewake::universe::worldgen::presentation::v1
