#include "actors/generation/embodiment/embodiment_generator_v2.hpp"

namespace latticewake::actors::generation::embodiment {
namespace {

namespace body = sim::actors::embodiment;

constexpr std::uint64_t kFnvOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kFnvPrime = 1'099'511'628'211ULL;

void mix_byte(std::uint64_t &hash, const std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T>
void mix(std::uint64_t &hash, const T value) noexcept {
  static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
  const auto normalized = static_cast<std::uint64_t>(value);
  for (std::size_t index = 0; index < sizeof(normalized); ++index) {
    mix_byte(hash,
             static_cast<std::uint8_t>(normalized >> (index * 8U)));
  }
}

template <typename T, std::size_t N>
bool all_zero(const std::array<T, N> &values) noexcept {
  for (const auto value : values) {
    if (value != T{}) return false;
  }
  return true;
}

template <typename T, std::size_t N>
void mix_array(std::uint64_t &hash,
               const std::array<T, N> &values) noexcept {
  for (const auto value : values) mix(hash, value);
}

std::uint64_t mix_seed(std::uint64_t value) noexcept {
  value += 0x9E3779B97F4A7C15ULL;
  value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
  return value ^ (value >> 31U);
}

bool valid_morphology(const body::MorphologySuperfamilyV1 value) noexcept {
  return static_cast<unsigned>(value) <=
         static_cast<unsigned>(body::MorphologySuperfamilyV1::FieldFluidHybrid);
}

bool valid_medium(const body::SupportMediumV1 value) noexcept {
  return static_cast<unsigned>(value) <=
         static_cast<unsigned>(body::SupportMediumV1::FieldLattice);
}

body::SupportMediumV1 canonical_medium(
    const body::MorphologySuperfamilyV1 morphology) noexcept {
  switch (morphology) {
  case body::MorphologySuperfamilyV1::Crustacean:
  case body::MorphologySuperfamilyV1::MolluscanCephalopod:
  case body::MorphologySuperfamilyV1::AquaticAmphibious:
    return body::SupportMediumV1::SaltWater;
  case body::MorphologySuperfamilyV1::AerialAvian:
    return body::SupportMediumV1::Atmosphere;
  case body::MorphologySuperfamilyV1::Burrowing:
    return body::SupportMediumV1::Soil;
  case body::MorphologySuperfamilyV1::FieldFluidHybrid:
    return body::SupportMediumV1::FieldLattice;
  default:
    return body::SupportMediumV1::Solid;
  }
}

void append_locomotion(body::EmbodimentManifestV1 &manifest,
                       const body::LocomotionModeV1 mode) noexcept {
  manifest.locomotion[manifest.locomotion_count] = mode;
  ++manifest.locomotion_count;
}

std::uint64_t request_digest(const D4GenerationRequestV2 &request) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, request.contract_version);
  mix(hash, request.operational_dimension);
  mix(hash, request.axis_schema);
  mix(hash, request.operational_axis_mask);
  mix(hash, request.stable_identity);
  mix(hash, request.explicit_seed);
  mix(hash, request.d4_habitat_head);
  mix(hash, request.catalog_generation_head);
  mix(hash, request.habitat.law_generation_head);
  mix(hash, request.habitat.habitat_receipt_id);
  mix(hash, request.habitat.material_receipt_id);
  mix(hash, request.habitat.climate_receipt_id);
  mix(hash, request.morphology);
  mix(hash, request.support_medium);
  mix_array(hash, request.reserved0);
  mix(hash, request.culture_receipt_id);
  mix(hash, request.faction.catalog_generation_head);
  mix(hash, request.faction.faction_identity);
  mix(hash, request.faction.faction_receipt_id);
  mix(hash, request.role_receipt_id);
  mix(hash, request.ethical_disposition_receipt_id);
  mix(hash, request.cancellation_requested);
  mix_array(hash, request.reserved1);
  return hash;
}

std::uint64_t receipt_digest(const D4GenerationReceiptV2 &receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  mix(hash, receipt.contract_version);
  mix(hash, receipt.canonical_size);
  mix(hash, receipt.request_digest);
  mix(hash, receipt.manifest_digest);
  mix(hash, receipt.stable_identity);
  mix(hash, receipt.d4_habitat_head);
  mix(hash, receipt.catalog_generation_head);
  mix(hash, receipt.faction_identity);
  mix(hash, receipt.faction_receipt_id);
  mix(hash, receipt.retained_bytes);
  mix(hash, receipt.candidate_work_units);
  mix(hash, receipt.operational_axis_mask);
  mix(hash, receipt.operational_dimension);
  mix(hash, receipt.axis_schema);
  mix(hash, receipt.morphology);
  mix(hash, receipt.support_medium);
  mix_array(hash, receipt.reserved);
  return hash;
}

D4GenerationStatusV2 validate_request(
    const D4GenerationRequestV2 &request) noexcept {
  if (request.cancellation_requested > 1U) {
    return D4GenerationStatusV2::InvalidCancellation;
  }
  if (request.cancellation_requested != 0U) {
    return D4GenerationStatusV2::Cancelled;
  }
  if (request.contract_version != kD4GenerationContractVersionV2) {
    return D4GenerationStatusV2::InvalidRequestVersion;
  }
  if (request.operational_dimension != kD4OperationalDimensionV2) {
    return D4GenerationStatusV2::InvalidDimension;
  }
  if (request.axis_schema != OperationalAxisSchemaV2::CartesianX1ThroughX4) {
    return D4GenerationStatusV2::InvalidAxisSchema;
  }
  if (request.operational_axis_mask != kD4OperationalAxisMaskV2) {
    return D4GenerationStatusV2::InvalidAxisMask;
  }
  if (request.stable_identity == 0U || request.explicit_seed == 0U ||
      request.habitat.law_generation_head == 0U ||
      request.habitat.habitat_receipt_id == 0U ||
      request.habitat.material_receipt_id == 0U ||
      request.habitat.climate_receipt_id == 0U ||
      request.role_receipt_id == 0U) {
    return D4GenerationStatusV2::InvalidIdentity;
  }
  if (request.d4_habitat_head == 0U ||
      request.d4_habitat_head != request.habitat.habitat_receipt_id) {
    return D4GenerationStatusV2::InvalidHabitat;
  }
  if (!valid_morphology(request.morphology)) {
    return D4GenerationStatusV2::InvalidMorphology;
  }
  if (!valid_medium(request.support_medium) ||
      request.support_medium != canonical_medium(request.morphology)) {
    return D4GenerationStatusV2::InvalidHabitat;
  }
  if (request.catalog_generation_head == 0U ||
      request.faction.catalog_generation_head == 0U ||
      request.faction.catalog_generation_head !=
          request.catalog_generation_head ||
      request.faction.faction_identity == 0U ||
      request.faction.faction_receipt_id == 0U) {
    return D4GenerationStatusV2::InvalidFactionBinding;
  }
  if (!all_zero(request.reserved0) || !all_zero(request.reserved1)) {
    return D4GenerationStatusV2::ReservedNonZero;
  }
  return D4GenerationStatusV2::Ready;
}

bool admission_matches(
    const body::EmbodimentManifestV1 &manifest,
    const body::EmbodimentAdmissionReceiptV1 &admission) noexcept {
  const std::uint64_t expected_work =
      static_cast<std::uint64_t>(manifest.segment_count) +
      manifest.locomotion_count + manifest.sense_count +
      manifest.equipment_interface_count;
  return admission.contract_version == body::kEmbodimentContractVersion &&
         admission.canonical_size == sizeof(admission) &&
         admission.manifest_digest == manifest.canonical_digest &&
         admission.stable_identity == manifest.stable_identity &&
         admission.law_generation_head ==
             manifest.receipts.law_generation_head &&
         admission.habitat_receipt_id ==
             manifest.receipts.habitat_receipt_id &&
         admission.retained_bytes == sizeof(manifest) &&
         admission.scratch_bytes == 0U &&
         admission.candidate_work_units == expected_work &&
         expected_work <= kD4GenerationMaximumCandidateWorkUnitsV2;
}

} // namespace

D4GenerationStatusV2 validate_d4_generation_result(
    const D4GenerationRequestV2 &request,
    const D4GenerationResultV2 &result) noexcept {
  const auto request_status = validate_request(request);
  if (request_status != D4GenerationStatusV2::Ready) return request_status;

  const auto &manifest = result.manifest;
  const auto &receipt = result.receipt;
  if (body::validate_embodiment(manifest) != body::EmbodimentStatus::Ready) {
    return D4GenerationStatusV2::GeneratedEmbodimentInvalid;
  }
  if (manifest.stable_identity != request.stable_identity ||
      manifest.generation_seed != request.explicit_seed ||
      manifest.receipts.law_generation_head !=
          request.habitat.law_generation_head ||
      manifest.receipts.habitat_receipt_id !=
          request.habitat.habitat_receipt_id ||
      manifest.receipts.material_receipt_id !=
          request.habitat.material_receipt_id ||
      manifest.receipts.climate_receipt_id !=
          request.habitat.climate_receipt_id ||
      manifest.superfamily != request.morphology ||
      manifest.support_medium != request.support_medium ||
      manifest.culture_receipt_id != request.culture_receipt_id ||
      manifest.faction_receipt_id != request.faction.faction_receipt_id ||
      manifest.role_receipt_id != request.role_receipt_id ||
      manifest.ethical_disposition_receipt_id !=
          request.ethical_disposition_receipt_id ||
      manifest.dimensional_access.supported_axis_mask !=
          kD4OperationalAxisMaskV2 ||
      manifest.dimensional_access.stable_plane_mask !=
          kD4OperationalAxisMaskV2 ||
      manifest.dimensional_access.hidden_axis_sense_mask != 0U ||
      !admission_matches(manifest, result.admission)) {
    return D4GenerationStatusV2::NonCanonicalResult;
  }
  if (receipt.contract_version != kD4GenerationContractVersionV2 ||
      receipt.canonical_size != sizeof(receipt) ||
      receipt.canonical_digest != receipt_digest(receipt) ||
      receipt.request_digest != request_digest(request) ||
      receipt.manifest_digest != manifest.canonical_digest ||
      receipt.stable_identity != request.stable_identity ||
      receipt.d4_habitat_head != request.d4_habitat_head ||
      receipt.catalog_generation_head !=
          request.catalog_generation_head ||
      receipt.faction_identity != request.faction.faction_identity ||
      receipt.faction_receipt_id != request.faction.faction_receipt_id ||
      receipt.retained_bytes != sizeof(result) ||
      receipt.candidate_work_units !=
          result.admission.candidate_work_units ||
      receipt.operational_axis_mask != kD4OperationalAxisMaskV2 ||
      receipt.operational_dimension != kD4OperationalDimensionV2 ||
      receipt.axis_schema !=
          OperationalAxisSchemaV2::CartesianX1ThroughX4 ||
      receipt.morphology != request.morphology ||
      receipt.support_medium != request.support_medium ||
      !all_zero(receipt.reserved)) {
    return D4GenerationStatusV2::NonCanonicalResult;
  }
  return D4GenerationStatusV2::Ready;
}

D4GenerationStatusV2 generate_d4_embodiment(
    const D4GenerationRequestV2 &request,
    D4GenerationResultV2 &output) noexcept {
  const auto request_status = validate_request(request);
  if (request_status != D4GenerationStatusV2::Ready) return request_status;

  const std::uint64_t entropy = mix_seed(
      request.explicit_seed ^ request.stable_identity ^
      request.habitat.habitat_receipt_id ^
      (static_cast<std::uint64_t>(request.morphology) << 32U));

  body::EmbodimentManifestV1 manifest{};
  manifest.stable_identity = request.stable_identity;
  manifest.generation_seed = request.explicit_seed;
  manifest.receipts = request.habitat;
  manifest.superfamily = request.morphology;
  manifest.support_medium = request.support_medium;
  manifest.origin = static_cast<body::OriginGrammarV1>((entropy >> 8U) % 12U);
  manifest.culture_receipt_id = request.culture_receipt_id;
  manifest.faction_receipt_id = request.faction.faction_receipt_id;
  manifest.role_receipt_id = request.role_receipt_id;
  manifest.ethical_disposition_receipt_id =
      request.ethical_disposition_receipt_id;
  manifest.segment_count =
      static_cast<std::uint8_t>(2U + ((entropy >> 16U) % 7U));
  manifest.joint_or_interface_count = manifest.segment_count;
  manifest.sense_count =
      static_cast<std::uint8_t>(2U + ((entropy >> 24U) % 4U));
  manifest.equipment_interface_count = 1U;
  manifest.hydration_required =
      static_cast<std::uint8_t>((entropy >> 32U) & 1U);
  manifest.thermal_regulation = 1U;
  manifest.metabolism_or_power =
      static_cast<std::uint8_t>(1U + ((entropy >> 40U) % 15U));
  manifest.manipulation_capability = 1U;
  manifest.damage_repair_capability =
      static_cast<std::uint8_t>((entropy >> 48U) & 1U);
  manifest.observation_limit =
      static_cast<std::uint8_t>(1U + ((entropy >> 56U) % 15U));

  // D4 is authored directly: x1..x4 are the complete operational and stable
  // coordinate set, with no hidden x5+ sense to mutate away later.
  manifest.dimensional_access.supported_axis_mask =
      kD4OperationalAxisMaskV2;
  manifest.dimensional_access.stable_plane_mask =
      kD4OperationalAxisMaskV2;
  manifest.dimensional_access.hidden_axis_sense_mask = 0U;
  manifest.dimensional_access.transit_posture_id = 1U;
  manifest.dimensional_access.equipment_retention = 1U;

  for (std::size_t index = 0; index < manifest.segment_count; ++index) {
    auto &segment = manifest.segments[index];
    segment.stable_segment_id = static_cast<std::uint32_t>(index + 1U);
    segment.parent_segment_id = index == 0U
                                    ? segment.stable_segment_id
                                    : static_cast<std::uint32_t>(index);
    segment.attachment_load_units = 1U;
    segment.reachable_manipulation_units =
        index == manifest.segment_count - 1U ? 1U : 0U;
  }
  for (std::size_t index = 0; index < manifest.sense_count; ++index) {
    manifest.senses[index] = static_cast<std::uint8_t>(index + 1U);
  }
  manifest.equipment_interfaces[0] = 1U;

  switch (manifest.superfamily) {
  case body::MorphologySuperfamilyV1::Crustacean:
  case body::MorphologySuperfamilyV1::MolluscanCephalopod:
  case body::MorphologySuperfamilyV1::AquaticAmphibious:
    manifest.respiration = body::RespirationModeV1::DissolvedGasExchange;
    append_locomotion(manifest, body::LocomotionModeV1::Swim);
    append_locomotion(manifest, body::LocomotionModeV1::Dive);
    break;
  case body::MorphologySuperfamilyV1::AerialAvian:
    manifest.respiration = body::RespirationModeV1::OxygenExchange;
    append_locomotion(manifest, body::LocomotionModeV1::Fly);
    append_locomotion(manifest, body::LocomotionModeV1::Glide);
    break;
  case body::MorphologySuperfamilyV1::Burrowing:
    manifest.respiration = body::RespirationModeV1::OxygenExchange;
    append_locomotion(manifest, body::LocomotionModeV1::Burrow);
    append_locomotion(manifest, body::LocomotionModeV1::Walk);
    break;
  case body::MorphologySuperfamilyV1::FieldFluidHybrid:
    manifest.respiration = body::RespirationModeV1::FieldSustained;
    append_locomotion(manifest,
                      body::LocomotionModeV1::PhaseCompatibleTransit);
    append_locomotion(manifest, body::LocomotionModeV1::Anchor);
    break;
  default:
    manifest.respiration = body::RespirationModeV1::OxygenExchange;
    append_locomotion(manifest, body::LocomotionModeV1::Walk);
    if ((entropy & 1U) != 0U) {
      append_locomotion(manifest, body::LocomotionModeV1::Climb);
    }
    break;
  }

  body::seal_embodiment(manifest);
  D4GenerationResultV2 candidate{};
  candidate.manifest = manifest;
  if (body::admit_embodiment(manifest, candidate.admission) !=
      body::EmbodimentStatus::Ready) {
    return D4GenerationStatusV2::GeneratedEmbodimentInvalid;
  }

  candidate.receipt.request_digest = request_digest(request);
  candidate.receipt.manifest_digest = manifest.canonical_digest;
  candidate.receipt.stable_identity = request.stable_identity;
  candidate.receipt.d4_habitat_head = request.d4_habitat_head;
  candidate.receipt.catalog_generation_head =
      request.catalog_generation_head;
  candidate.receipt.faction_identity = request.faction.faction_identity;
  candidate.receipt.faction_receipt_id = request.faction.faction_receipt_id;
  candidate.receipt.retained_bytes =
      static_cast<std::uint16_t>(sizeof(candidate));
  candidate.receipt.candidate_work_units = static_cast<std::uint16_t>(
      candidate.admission.candidate_work_units);
  candidate.receipt.operational_axis_mask = kD4OperationalAxisMaskV2;
  candidate.receipt.operational_dimension = kD4OperationalDimensionV2;
  candidate.receipt.axis_schema =
      OperationalAxisSchemaV2::CartesianX1ThroughX4;
  candidate.receipt.morphology = request.morphology;
  candidate.receipt.support_medium = request.support_medium;
  candidate.receipt.canonical_size =
      static_cast<std::uint32_t>(sizeof(candidate.receipt));
  candidate.receipt.canonical_digest = receipt_digest(candidate.receipt);

  if (validate_d4_generation_result(request, candidate) !=
      D4GenerationStatusV2::Ready) {
    return D4GenerationStatusV2::NonCanonicalResult;
  }
  output = candidate;
  return D4GenerationStatusV2::Ready;
}

} // namespace latticewake::actors::generation::embodiment
