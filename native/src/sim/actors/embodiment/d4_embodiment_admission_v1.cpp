#include "sim/actors/embodiment/d4_embodiment_admission_v1.hpp"

namespace latticewake::sim::actors::embodiment {
namespace {
constexpr std::uint64_t kOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kPrime = 1'099'511'628'211ULL;
void byte(std::uint64_t &h, std::uint8_t v) noexcept { h ^= v; h *= kPrime; }
template <typename T> void mix(std::uint64_t &h, T v) noexcept {
  const auto n = static_cast<std::uint64_t>(v);
  for (std::size_t i = 0; i < sizeof(n); ++i) byte(h, static_cast<std::uint8_t>(n >> (8U * i)));
}
bool heads_valid(const D4EmbodimentHeadsV1 &v) noexcept {
  return v.content_head != 0U && v.law_head != 0U && v.habitat_head != 0U &&
         v.faction_head != 0U && v.doctrine_head != 0U;
}
bool zero(const std::array<std::uint8_t, 5> &v) noexcept { for (auto n : v) if (n) return false; return true; }
bool zero3(const std::array<std::uint8_t, 3> &v) noexcept { for (auto n : v) if (n) return false; return true; }
std::uint64_t digest(const D4EmbodimentWitnessV1 &v) noexcept {
  std::uint64_t h = kOffset;
  mix(h, v.contract_version); mix(h, v.canonical_size); mix(h, v.stable_identity); mix(h, v.embodiment_digest);
  mix(h, v.heads.content_head); mix(h, v.heads.law_head); mix(h, v.heads.habitat_head); mix(h, v.heads.faction_head); mix(h, v.heads.doctrine_head);
  mix(h, v.axis_mask); mix(h, v.support_medium); mix(h, v.sensory_profile); mix(h, v.mechanical_signature);
  for (auto n : v.reserved) mix(h, n);
  return h;
}
std::uint8_t signature(const EmbodimentManifestV1 &m) noexcept {
  return static_cast<std::uint8_t>(static_cast<unsigned>(m.superfamily) ^
      (static_cast<unsigned>(m.support_medium) << 4U) ^ m.locomotion_count ^ (m.sense_count << 1U));
}
} // namespace

D4EmbodimentAdmissionStatusV1 validate_d4_embodiment_witness(const D4EmbodimentWitnessV1 &v) noexcept {
  if (v.contract_version != kD4EmbodimentAdmissionContractVersion || v.canonical_size != sizeof(v) ||
      v.canonical_digest != digest(v)) return D4EmbodimentAdmissionStatusV1::NonCanonicalDigest;
  if (v.stable_identity == 0U || v.embodiment_digest == 0U || !heads_valid(v.heads)) return D4EmbodimentAdmissionStatusV1::InvalidHeads;
  if (v.axis_mask != kD4AxisMask || static_cast<unsigned>(v.support_medium) > static_cast<unsigned>(SupportMediumV1::FieldLattice) || !zero3(v.reserved))
    return D4EmbodimentAdmissionStatusV1::InvalidD4Axes;
  return D4EmbodimentAdmissionStatusV1::Ready;
}

D4EmbodimentAdmissionStatusV1 admit_d4_embodiment(const D4EmbodimentAdmissionRequestV1 &r,
                                                    D4EmbodimentWitnessV1 &output) noexcept {
  if (r.cancellation_requested > 1U) return D4EmbodimentAdmissionStatusV1::InvalidCancellation;
  if (r.cancellation_requested != 0U) return D4EmbodimentAdmissionStatusV1::Cancelled;
  if (r.manifest == nullptr || !zero(r.reserved)) return D4EmbodimentAdmissionStatusV1::ReservedNonZero;
  if (!heads_valid(r.heads) || r.permitted_support_media_mask == 0U) return D4EmbodimentAdmissionStatusV1::InvalidHeads;
  const auto &m = *r.manifest;
  if (validate_embodiment(m) != EmbodimentStatus::Ready) return D4EmbodimentAdmissionStatusV1::InvalidEmbodiment;
  if (m.dimensional_access.supported_axis_mask != kD4AxisMask ||
      (m.dimensional_access.stable_plane_mask & ~kD4AxisMask) != 0U ||
      (m.dimensional_access.hidden_axis_sense_mask & ~kD4AxisMask) != 0U) return D4EmbodimentAdmissionStatusV1::InvalidD4Axes;
  const auto medium = static_cast<unsigned>(m.support_medium);
  if ((r.permitted_support_media_mask & (std::uint16_t{1U} << medium)) == 0U) return D4EmbodimentAdmissionStatusV1::IncompatibleHabitat;
  if (m.receipts.law_generation_head != r.heads.law_head || m.receipts.habitat_receipt_id != r.heads.habitat_head ||
      m.faction_receipt_id != r.heads.faction_head) return D4EmbodimentAdmissionStatusV1::InvalidHeads;
  D4EmbodimentWitnessV1 candidate{};
  candidate.stable_identity = m.stable_identity; candidate.embodiment_digest = m.canonical_digest; candidate.heads = r.heads;
  candidate.axis_mask = m.dimensional_access.supported_axis_mask; candidate.support_medium = m.support_medium;
  candidate.sensory_profile = m.senses[0]; candidate.mechanical_signature = signature(m);
  candidate.canonical_size = static_cast<std::uint32_t>(sizeof(candidate)); candidate.canonical_digest = digest(candidate);
  output = candidate; return D4EmbodimentAdmissionStatusV1::Ready;
}
} // namespace latticewake::sim::actors::embodiment
