#pragma once

#include <cstdint>

#include "projection/projection_frame.hpp"

// This grammar is deliberately a presentation vocabulary, not a content or
// simulation taxonomy. It maps only already-disclosed projection fields to
// stable silhouettes, materials, and non-colour patterns. In particular, an
// unknown actor type is never named as a champion, Echo, or boss merely from
// an opaque stable id.
namespace latticewake::render::scene3d::visual_grammar {

enum class SilhouetteV1 : std::uint8_t {
  SurveyedRuinBeam = 1,
  WayfarerBeacon,
  EchoShard,
  UnclassifiedActor,
  PatternCue,
  TextCue,
  AudioCue,
  GeneralCue,
  PortalThreshold,
};

enum class MaterialV1 : std::uint8_t {
  WeatheredAlloy = 1,
  SignalCeramic,
  RefractiveGlass,
  ShelterStone,
  WarningPhosphor,
  ThresholdField,
};

// Every visible semantic class gets a pattern. Colour is an enhancement only;
// high-contrast rendering preserves this pattern verbatim.
enum class PatternV1 : std::uint8_t {
  RuinGrain = 1,
  BeaconChevron,
  ShardHatch,
  SurveyGrid,
  DotMatrix,
  LetterBars,
  SoundRings,
  HazardStripes,
  ThresholdLattice,
};

struct RgbaV1 final {
  std::uint8_t r{};
  std::uint8_t g{};
  std::uint8_t b{};
  std::uint8_t a{255};

  friend constexpr bool operator==(const RgbaV1&, const RgbaV1&) = default;
};

struct VisualDescriptorV1 final {
  SilhouetteV1 silhouette{SilhouetteV1::UnclassifiedActor};
  MaterialV1 material{MaterialV1::ShelterStone};
  PatternV1 pattern{PatternV1::SurveyGrid};
  RgbaV1 base{};
  RgbaV1 accent{};
  // Screen-space units at the CPU reference renderer's standard detail.
  std::uint8_t radius_units{3};
  std::uint8_t accent_radius_units{1};
  bool outlined{false};
  bool high_contrast{false};
};

// Current live D4 explicitly exports archetype stable ids one (player) and
// two (Ghost). Other ids remain unclassified here until a projection contract
// exports a role category; their visuals are still deterministic and distinct
// from those two classes without inventing character lore.
[[nodiscard]] VisualDescriptorV1 actor_descriptor_v1(
    const projection::ProjectedActorV1& actor) noexcept;
[[nodiscard]] VisualDescriptorV1 cue_descriptor_v1(
    const projection::ProjectedCueV1& cue) noexcept;
[[nodiscard]] VisualDescriptorV1 portal_descriptor_v1(
    const projection::ProjectedPortalPreviewV1& portal) noexcept;
[[nodiscard]] VisualDescriptorV1 segment_descriptor_v1(
    const projection::ProjectedSegmentV1& segment) noexcept;

// Converts the same semantic descriptor to luminance plus its already
// meaningful pattern. It does not introduce movement, flashes, or hidden
// state. The result's silhouette and pattern are intentionally unchanged.
[[nodiscard]] VisualDescriptorV1 high_contrast_descriptor_v1(
    VisualDescriptorV1 descriptor) noexcept;

[[nodiscard]] std::uint64_t descriptor_digest_v1(
    const VisualDescriptorV1& descriptor) noexcept;

} // namespace latticewake::render::scene3d::visual_grammar
