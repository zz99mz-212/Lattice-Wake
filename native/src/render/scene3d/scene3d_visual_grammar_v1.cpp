#include "render/scene3d/scene3d_visual_grammar_v1.hpp"

#include <algorithm>

namespace latticewake::render::scene3d::visual_grammar {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

constexpr RgbaV1 kRuinBase{59, 100, 124, 255};
constexpr RgbaV1 kRuinAccent{142, 206, 218, 255};
constexpr RgbaV1 kWayfarerBase{244, 180, 59, 255};
constexpr RgbaV1 kWayfarerAccent{255, 242, 184, 255};
constexpr RgbaV1 kEchoBase{103, 94, 202, 255};
constexpr RgbaV1 kEchoAccent{205, 197, 255, 255};
constexpr RgbaV1 kSurveyBase{99, 169, 157, 255};
constexpr RgbaV1 kSurveyAccent{202, 245, 221, 255};
constexpr RgbaV1 kPatternBase{70, 165, 255, 255};
constexpr RgbaV1 kTextBase{238, 238, 238, 255};
constexpr RgbaV1 kAudioBase{255, 147, 62, 255};
constexpr RgbaV1 kCueBase{243, 78, 106, 255};
constexpr RgbaV1 kPortalSafe{44, 204, 208, 255};
constexpr RgbaV1 kPortalRisk{240, 76, 112, 255};
constexpr RgbaV1 kWhite{248, 248, 248, 255};

[[nodiscard]] constexpr VisualDescriptorV1 descriptor(
    SilhouetteV1 silhouette, MaterialV1 material, PatternV1 pattern,
    RgbaV1 base, RgbaV1 accent, std::uint8_t radius, std::uint8_t accent_radius,
    bool outlined = false) noexcept {
  return {.silhouette = silhouette,
          .material = material,
          .pattern = pattern,
          .base = base,
          .accent = accent,
          .radius_units = radius,
          .accent_radius_units = accent_radius,
          .outlined = outlined,
          .high_contrast = false};
}

[[nodiscard]] constexpr std::uint8_t luminance(RgbaV1 value) noexcept {
  return static_cast<std::uint8_t>(
      (static_cast<std::uint16_t>(value.r) * 54U +
       static_cast<std::uint16_t>(value.g) * 183U +
       static_cast<std::uint16_t>(value.b) * 19U) >> 8U);
}

void hash_byte(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

} // namespace

VisualDescriptorV1 actor_descriptor_v1(
    const projection::ProjectedActorV1& actor) noexcept {
  // These two values are the only current D4 archetypes with an exported,
  // source-confirmed meaning. Do not map future content ids to lore here.
  if (actor.actor_type_id == 1U) {
    return descriptor(SilhouetteV1::WayfarerBeacon, MaterialV1::SignalCeramic,
                      PatternV1::BeaconChevron, kWayfarerBase, kWayfarerAccent,
                      4U, 1U, true);
  }
  if (actor.actor_type_id == 2U) {
    return descriptor(SilhouetteV1::EchoShard, MaterialV1::RefractiveGlass,
                      PatternV1::ShardHatch, kEchoBase, kEchoAccent, 4U, 1U,
                      true);
  }
  return descriptor(SilhouetteV1::UnclassifiedActor, MaterialV1::ShelterStone,
                    PatternV1::SurveyGrid, kSurveyBase, kSurveyAccent, 3U, 1U,
                    true);
}

VisualDescriptorV1 cue_descriptor_v1(
    const projection::ProjectedCueV1& cue) noexcept {
  // AccessibilityCueKind's stable v1 values are Shape=1, Pattern=2,
  // Text=3, Direction=4, Audio=5, Haptic=6, Color=7.
  switch (cue.cue_type_id) {
    case 2U:
      return descriptor(SilhouetteV1::PatternCue, MaterialV1::WarningPhosphor,
                        PatternV1::DotMatrix, kPatternBase, kWhite, 3U, 1U);
    case 3U:
      return descriptor(SilhouetteV1::TextCue, MaterialV1::WarningPhosphor,
                        PatternV1::LetterBars, kTextBase, kCueBase, 3U, 1U);
    case 5U:
      return descriptor(SilhouetteV1::AudioCue, MaterialV1::WarningPhosphor,
                        PatternV1::SoundRings, kAudioBase, kWhite, 3U, 1U);
    default:
      return descriptor(SilhouetteV1::GeneralCue, MaterialV1::WarningPhosphor,
                        PatternV1::HazardStripes, kCueBase, kWhite, 3U, 1U);
  }
}

VisualDescriptorV1 portal_descriptor_v1(
    const projection::ProjectedPortalPreviewV1& portal) noexcept {
  const bool dangerous = portal.risk_basis_points >= 5000U;
  return descriptor(SilhouetteV1::PortalThreshold, MaterialV1::ThresholdField,
                    PatternV1::ThresholdLattice,
                    dangerous ? kPortalRisk : kPortalSafe, kWhite,
                    dangerous ? 9U : 7U, 1U, true);
}

VisualDescriptorV1 segment_descriptor_v1(
    const projection::ProjectedSegmentV1&) noexcept {
  return descriptor(SilhouetteV1::SurveyedRuinBeam, MaterialV1::WeatheredAlloy,
                    PatternV1::RuinGrain, kRuinBase, kRuinAccent, 1U, 1U);
}

VisualDescriptorV1 high_contrast_descriptor_v1(
    VisualDescriptorV1 descriptor_value) noexcept {
  const auto contrast_tone = [](RgbaV1 value, bool accent) constexpr {
    const std::uint8_t source = luminance(value);
    const std::uint8_t tone = accent ? std::max<std::uint8_t>(source, 232U)
                                    : std::min<std::uint8_t>(source, 68U);
    return RgbaV1{tone, tone, tone, 255};
  };
  descriptor_value.base = contrast_tone(descriptor_value.base, false);
  descriptor_value.accent = contrast_tone(descriptor_value.accent, true);
  descriptor_value.high_contrast = true;
  return descriptor_value;
}

std::uint64_t descriptor_digest_v1(const VisualDescriptorV1& descriptor_value) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_byte(hash, static_cast<std::uint8_t>(descriptor_value.silhouette));
  hash_byte(hash, static_cast<std::uint8_t>(descriptor_value.material));
  hash_byte(hash, static_cast<std::uint8_t>(descriptor_value.pattern));
  hash_byte(hash, descriptor_value.base.r);
  hash_byte(hash, descriptor_value.base.g);
  hash_byte(hash, descriptor_value.base.b);
  hash_byte(hash, descriptor_value.base.a);
  hash_byte(hash, descriptor_value.accent.r);
  hash_byte(hash, descriptor_value.accent.g);
  hash_byte(hash, descriptor_value.accent.b);
  hash_byte(hash, descriptor_value.accent.a);
  hash_byte(hash, descriptor_value.radius_units);
  hash_byte(hash, descriptor_value.accent_radius_units);
  hash_byte(hash, descriptor_value.outlined ? 1U : 0U);
  hash_byte(hash, descriptor_value.high_contrast ? 1U : 0U);
  return hash;
}

} // namespace latticewake::render::scene3d::visual_grammar
