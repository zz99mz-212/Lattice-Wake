#include "actors/generation/embodiment/embodiment_generator_v1.hpp"

namespace latticewake::actors::generation::embodiment {
namespace {

using sim::actors::embodiment::EmbodimentManifestV1;
using sim::actors::embodiment::EmbodimentStatus;
using sim::actors::embodiment::LocomotionModeV1;
using sim::actors::embodiment::MorphologySuperfamilyV1;
using sim::actors::embodiment::OriginGrammarV1;
using sim::actors::embodiment::RespirationModeV1;
using sim::actors::embodiment::SupportMediumV1;

std::uint64_t mix_seed(std::uint64_t value) noexcept {
  value += 0x9E3779B97F4A7C15ULL;
  value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
  return value ^ (value >> 31U);
}

void append_locomotion(EmbodimentManifestV1 &manifest, const LocomotionModeV1 mode) noexcept {
  manifest.locomotion[manifest.locomotion_count] = mode;
  ++manifest.locomotion_count;
}

} // namespace

EmbodimentStatus generate_embodiment(const GenerationRequestV1 &request,
                                     GenerationResultV1 &output) noexcept {
  if (request.cancellation_requested > 1U) return EmbodimentStatus::InvalidCancellation;
  if (request.cancellation_requested != 0U) return EmbodimentStatus::Cancelled;
  if (request.stable_identity == 0U || request.explicit_seed == 0U ||
      request.receipts.law_generation_head == 0U || request.receipts.habitat_receipt_id == 0U ||
      request.receipts.material_receipt_id == 0U || request.receipts.climate_receipt_id == 0U)
    return EmbodimentStatus::InvalidIdentity;
  for (const auto value : request.reserved) if (value != 0U) return EmbodimentStatus::ReservedNonZero;

  const std::uint64_t entropy = mix_seed(request.explicit_seed ^ request.stable_identity ^
                                         request.receipts.habitat_receipt_id);
  EmbodimentManifestV1 candidate{};
  candidate.stable_identity = request.stable_identity;
  candidate.generation_seed = request.explicit_seed;
  candidate.receipts = request.receipts;
  candidate.superfamily = static_cast<MorphologySuperfamilyV1>(entropy % 16U);
  candidate.origin = static_cast<OriginGrammarV1>((entropy >> 8U) % 12U);
  candidate.culture_receipt_id = request.culture_receipt_id;
  candidate.faction_receipt_id = request.faction_receipt_id;
  candidate.role_receipt_id = request.role_receipt_id;
  candidate.ethical_disposition_receipt_id = request.ethical_disposition_receipt_id;
  candidate.segment_count = static_cast<std::uint8_t>(2U + ((entropy >> 16U) % 7U));
  candidate.joint_or_interface_count = candidate.segment_count;
  candidate.sense_count = static_cast<std::uint8_t>(2U + ((entropy >> 24U) % 4U));
  candidate.equipment_interface_count = 1U;
  candidate.hydration_required = static_cast<std::uint8_t>((entropy >> 32U) & 1U);
  candidate.thermal_regulation = 1U;
  candidate.metabolism_or_power = static_cast<std::uint8_t>(1U + ((entropy >> 40U) % 15U));
  candidate.manipulation_capability = 1U;
  candidate.damage_repair_capability = static_cast<std::uint8_t>((entropy >> 48U) & 1U);
  candidate.observation_limit = static_cast<std::uint8_t>(1U + ((entropy >> 56U) % 15U));
  candidate.dimensional_access.supported_axis_mask = 0x001FU;
  candidate.dimensional_access.stable_plane_mask = 0x000FU;
  candidate.dimensional_access.hidden_axis_sense_mask = 0x0010U;
  candidate.dimensional_access.transit_posture_id = 1U;
  candidate.dimensional_access.equipment_retention = 1U;
  for (std::size_t index = 0; index < candidate.segment_count; ++index) {
    auto &segment = candidate.segments[index];
    segment.stable_segment_id = static_cast<std::uint32_t>(index + 1U);
    segment.parent_segment_id = index == 0U ? segment.stable_segment_id :
        static_cast<std::uint32_t>(index);
    segment.attachment_load_units = 1U;
    segment.reachable_manipulation_units = index == candidate.segment_count - 1U ? 1U : 0U;
  }
  for (std::size_t index = 0; index < candidate.sense_count; ++index)
    candidate.senses[index] = static_cast<std::uint8_t>(index + 1U);
  candidate.equipment_interfaces[0] = 1U;

  switch (candidate.superfamily) {
  case MorphologySuperfamilyV1::AquaticAmphibious:
  case MorphologySuperfamilyV1::MolluscanCephalopod:
  case MorphologySuperfamilyV1::Crustacean:
    candidate.support_medium = SupportMediumV1::SaltWater;
    candidate.respiration = RespirationModeV1::DissolvedGasExchange;
    append_locomotion(candidate, LocomotionModeV1::Swim);
    append_locomotion(candidate, LocomotionModeV1::Dive);
    break;
  case MorphologySuperfamilyV1::AerialAvian:
    candidate.support_medium = SupportMediumV1::Atmosphere;
    candidate.respiration = RespirationModeV1::OxygenExchange;
    append_locomotion(candidate, LocomotionModeV1::Fly);
    append_locomotion(candidate, LocomotionModeV1::Glide);
    break;
  case MorphologySuperfamilyV1::Burrowing:
    candidate.support_medium = SupportMediumV1::Soil;
    candidate.respiration = RespirationModeV1::OxygenExchange;
    append_locomotion(candidate, LocomotionModeV1::Burrow);
    append_locomotion(candidate, LocomotionModeV1::Walk);
    break;
  case MorphologySuperfamilyV1::FieldFluidHybrid:
    candidate.support_medium = SupportMediumV1::FieldLattice;
    candidate.respiration = RespirationModeV1::FieldSustained;
    append_locomotion(candidate, LocomotionModeV1::PhaseCompatibleTransit);
    append_locomotion(candidate, LocomotionModeV1::Anchor);
    break;
  default:
    candidate.support_medium = SupportMediumV1::Solid;
    candidate.respiration = RespirationModeV1::OxygenExchange;
    append_locomotion(candidate, LocomotionModeV1::Walk);
    if ((entropy & 1U) != 0U) append_locomotion(candidate, LocomotionModeV1::Climb);
    break;
  }
  sim::actors::embodiment::seal_embodiment(candidate);
  GenerationResultV1 candidate_output{};
  candidate_output.manifest = candidate;
  const auto status = sim::actors::embodiment::admit_embodiment(candidate, candidate_output.admission);
  if (status != EmbodimentStatus::Ready) return status;
  output = candidate_output;
  return EmbodimentStatus::Ready;
}

} // namespace latticewake::actors::generation::embodiment
