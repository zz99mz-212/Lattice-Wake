#pragma once

#include "sim/actors/embodiment/embodiment_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace latticewake::sim::actors::embodiment {

// POP-D4-005B staging-only D4 body admission.  It validates an already-sealed
// embodiment without becoming an ActorRoster, save, or public ABI authority.
constexpr std::uint32_t kD4EmbodimentAdmissionContractVersion = 1;
constexpr std::uint16_t kD4AxisMask = 0x000FU; // x1..x4, and no x5+

enum class D4EmbodimentAdmissionStatusV1 : std::uint8_t {
  Ready = 0, Cancelled, InvalidCancellation, InvalidEmbodiment,
  InvalidD4Axes, IncompatibleHabitat, InvalidHeads, ReservedNonZero,
  NonCanonicalDigest,
};

struct D4EmbodimentHeadsV1 final {
  std::uint64_t content_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t habitat_head = 0;
  std::uint64_t faction_head = 0;
  std::uint64_t doctrine_head = 0;
};

// A bit per SupportMediumV1 permits only world-law declared support media.
struct D4EmbodimentAdmissionRequestV1 final {
  const EmbodimentManifestV1 *manifest = nullptr;
  D4EmbodimentHeadsV1 heads{};
  std::uint16_t permitted_support_media_mask = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 5> reserved{};
};

// Pointer-free immutable witness.  Mutable actor facts are intentionally
// absent: position, vitality, status, inventory and combat remain ActorRoster.
struct D4EmbodimentWitnessV1 final {
  std::uint32_t contract_version = kD4EmbodimentAdmissionContractVersion;
  std::uint32_t canonical_size = 0;
  std::uint64_t canonical_digest = 0;
  std::uint64_t stable_identity = 0;
  std::uint64_t embodiment_digest = 0;
  D4EmbodimentHeadsV1 heads{};
  std::uint16_t axis_mask = 0;
  SupportMediumV1 support_medium = SupportMediumV1::Solid;
  std::uint8_t sensory_profile = 0;
  std::uint8_t mechanical_signature = 0;
  std::array<std::uint8_t, 3> reserved{};
};

[[nodiscard]] D4EmbodimentAdmissionStatusV1 admit_d4_embodiment(
    const D4EmbodimentAdmissionRequestV1 &request,
    D4EmbodimentWitnessV1 &output) noexcept;
[[nodiscard]] D4EmbodimentAdmissionStatusV1 validate_d4_embodiment_witness(
    const D4EmbodimentWitnessV1 &witness) noexcept;

static_assert(std::is_trivially_copyable_v<D4EmbodimentHeadsV1>);
static_assert(std::is_trivially_copyable_v<D4EmbodimentWitnessV1>);
static_assert(sizeof(D4EmbodimentWitnessV1) <= 128U);

} // namespace latticewake::sim::actors::embodiment
