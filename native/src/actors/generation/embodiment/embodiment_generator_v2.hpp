#pragma once

#include "sim/actors/embodiment/d4_embodiment_admission_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::actors::generation::embodiment {

// Source-local D4 proposal contract. It does not mutate a roster, persist
// state, or replace D4EmbodimentAdmissionV1. The explicit schema prevents a
// wider-dimensional body from being generated and then rewritten as D4.
constexpr std::uint32_t kD4GenerationContractVersionV2 = 2U;
constexpr std::uint8_t kD4OperationalDimensionV2 = 4U;
constexpr std::uint16_t kD4OperationalAxisMaskV2 =
    sim::actors::embodiment::kD4AxisMask;
constexpr std::uint16_t kD4GenerationMaximumCandidateWorkUnitsV2 =
    static_cast<std::uint16_t>(sim::actors::embodiment::kMaximumSegments +
                               sim::actors::embodiment::kMaximumLocomotionModes +
                               sim::actors::embodiment::kMaximumSenses +
                               sim::actors::embodiment::kMaximumEquipmentInterfaces);

enum class OperationalAxisSchemaV2 : std::uint8_t {
  CartesianX1ThroughX4 = 1U,
};

enum class D4GenerationStatusV2 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidCancellation,
  InvalidRequestVersion,
  InvalidIdentity,
  InvalidDimension,
  InvalidAxisSchema,
  InvalidAxisMask,
  InvalidHabitat,
  InvalidFactionBinding,
  InvalidMorphology,
  ReservedNonZero,
  GeneratedEmbodimentInvalid,
  NonCanonicalResult,
};

// Faction is deliberately a per-entry binding. The catalog generation head is
// kept separate from the faction identity and the receipt consumed by D4
// admission, so a receipt from another catalog generation cannot be implied by
// body morphology or a shared encounter default.
struct FactionBindingV2 final {
  std::uint64_t catalog_generation_head = 0;
  std::uint64_t faction_identity = 0;
  std::uint64_t faction_receipt_id = 0;
};

struct D4GenerationRequestV2 final {
  std::uint32_t contract_version = kD4GenerationContractVersionV2;
  std::uint8_t operational_dimension = kD4OperationalDimensionV2;
  OperationalAxisSchemaV2 axis_schema =
      OperationalAxisSchemaV2::CartesianX1ThroughX4;
  std::uint16_t operational_axis_mask = kD4OperationalAxisMaskV2;
  std::uint64_t stable_identity = 0;
  std::uint64_t explicit_seed = 0;
  // These are the route/catalog authorities supplied by the consumer. The
  // nested habitat and faction receipts must belong to these exact heads.
  std::uint64_t d4_habitat_head = 0;
  std::uint64_t catalog_generation_head = 0;
  sim::actors::embodiment::LawHabitatReceiptV1 habitat{};
  sim::actors::embodiment::MorphologySuperfamilyV1 morphology =
      sim::actors::embodiment::MorphologySuperfamilyV1::Bipedal;
  sim::actors::embodiment::SupportMediumV1 support_medium =
      sim::actors::embodiment::SupportMediumV1::Solid;
  std::array<std::uint8_t, 6> reserved0{};
  std::uint64_t culture_receipt_id = 0;
  FactionBindingV2 faction{};
  std::uint64_t role_receipt_id = 0;
  std::uint64_t ethical_disposition_receipt_id = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 7> reserved1{};
};

// This witness binds every request field (including all authority fields) to
// the admitted manifest without enlarging EmbodimentManifestV1 or creating a
// save/public ABI contract.
struct D4GenerationReceiptV2 final {
  std::uint32_t contract_version = kD4GenerationContractVersionV2;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t request_digest = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t stable_identity = 0;
  std::uint64_t d4_habitat_head = 0;
  std::uint64_t catalog_generation_head = 0;
  std::uint64_t faction_identity = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint16_t retained_bytes = 0;
  std::uint16_t candidate_work_units = 0;
  std::uint16_t operational_axis_mask = 0;
  std::uint8_t operational_dimension = 0;
  OperationalAxisSchemaV2 axis_schema =
      OperationalAxisSchemaV2::CartesianX1ThroughX4;
  sim::actors::embodiment::MorphologySuperfamilyV1 morphology =
      sim::actors::embodiment::MorphologySuperfamilyV1::Bipedal;
  sim::actors::embodiment::SupportMediumV1 support_medium =
      sim::actors::embodiment::SupportMediumV1::Solid;
  std::array<std::uint8_t, 4> reserved{};
};

struct D4GenerationResultV2 final {
  sim::actors::embodiment::EmbodimentManifestV1 manifest{};
  sim::actors::embodiment::EmbodimentAdmissionReceiptV1 admission{};
  D4GenerationReceiptV2 receipt{};
};

[[nodiscard]] D4GenerationStatusV2 generate_d4_embodiment(
    const D4GenerationRequestV2 &request,
    D4GenerationResultV2 &output) noexcept;

[[nodiscard]] D4GenerationStatusV2 validate_d4_generation_result(
    const D4GenerationRequestV2 &request,
    const D4GenerationResultV2 &result) noexcept;

static_assert(std::is_trivially_copyable_v<FactionBindingV2>);
static_assert(std::is_trivially_copyable_v<D4GenerationRequestV2>);
static_assert(std::is_trivially_copyable_v<D4GenerationReceiptV2>);
static_assert(std::is_trivially_copyable_v<D4GenerationResultV2>);
static_assert(sizeof(D4GenerationReceiptV2) <= 128U);
static_assert(sizeof(D4GenerationResultV2) <= 2048U);

} // namespace latticewake::actors::generation::embodiment
