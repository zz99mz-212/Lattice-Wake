#pragma once

// Phenomenon presentation E1 has a bounded, explicitly unverified proposal
// lane and a production witness lane that fails closed because no Möbius
// authority issuer exists. Proposals turn an integrity-checked
// WaveObservationBatchV1 into descriptor candidates; they are neither
// canonical simulation state nor runtime asset admission. The caller-owned
// snapshot hash is a correlation key, not an authenticated Simulation save.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "generation/manifest/v1/procedural_generation_manifest_v1.hpp"
#include "physics/transport/waves/v1/wave_transport_v1.hpp"

namespace latticewake::presentation::phenomena::v1 {

namespace wave = ::latticewake::physics::transport::waves::v1;
namespace manifest = ::latticewake::generation::manifest::v1;

inline constexpr std::uint32_t kPhenomenonPresentationWitnessVersionV1 = 1U;
inline constexpr std::size_t kMaximumPhenomenaV1 = wave::kMaximumPacketsV1;
inline constexpr std::uint64_t kMinimumWorkBudgetV1 = 1U;
inline constexpr std::uint64_t kMaximumWorkBudgetV1 =
    2U * wave::kMaximumPacketsV1 + 8U * wave::kMaximumInteractionsV1;

enum class PresentationWitnessStatusV1 : std::uint8_t {
  ProposalReady = 0U,
  Cancelled,
  UnsupportedContractVersion,
  InvalidRequest,
  InvalidContext,
  InvalidContextAdmission,
  InvalidObservationSeal,
  InvalidTickCorrelation,
  InvalidDimension,
  InvalidAxisMask,
  InvalidLawBinding,
  InvalidFieldBinding,
  InvalidMaterialBinding,
  InvalidMobiusBinding,
  MissingMobiusAdmission,
  UnadmittedProceduralManifest,
  InvalidObservation,
  CapacityExceeded,
  WorkBudgetExceeded,
};

enum class ParticlePresentationKindV1 : std::uint8_t {
  PhotonTrace = 1U,
  PhononDisturbance = 2U,
};

// This is an integrity-bound presentation identity, not a topology or content
// admission. E1 accepts it only when no procedural manifest is supplied. That
// distinction prevents the proposal-only manifest from being promoted by a
// presentation consumer while retaining a testable direct presentation lane.
struct UnverifiedMobiusPresentationProposalV1 final {
  std::uint32_t version = kPhenomenonPresentationWitnessVersionV1;
  std::uint8_t dimension = 0U;
  std::uint8_t half_twist_count = 1U;
  std::uint8_t orientation_reversal = 1U;
  std::uint8_t seam_identification = 1U;
  std::uint16_t active_axis_mask = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint64_t mobius_identity = 0U;
  std::uint64_t topology_generation = 0U;
  std::uint64_t spectral_identity = 0U;
  std::uint64_t spatial_identity = 0U;
  std::uint64_t video_spectral_seed = 0U;
  std::uint64_t video_spatial_seed = 0U;
  std::uint64_t audio_spectral_seed = 0U;
  std::uint64_t audio_spatial_seed = 0U;
  std::uint64_t binding_digest = 0U;
};

struct ColorPresentationDescriptorV1 final {
  std::uint64_t spectral_identity = 0U;
  std::uint64_t spatial_identity = 0U;
  std::uint64_t spectral_seed = 0U;
  std::uint64_t spatial_seed = 0U;
  std::int64_t observed_frequency_q24 = 0;
  std::int64_t radiance_q24 = 0;
  std::uint32_t mobius_phase_q32 = 0U;
  std::uint16_t spectral_band = 0U;
  std::uint16_t reserved = 0U;
};

struct ParticlePresentationDescriptorV1 final {
  ParticlePresentationKindV1 kind = ParticlePresentationKindV1::PhotonTrace;
  std::uint8_t arrived = 0U;
  std::uint16_t active_axis_mask = 0U;
  std::uint32_t reserved = 0U;
  std::uint64_t particle_identity = 0U;
  std::int64_t intensity_q24 = 0;
  wave::VecQ24V1 position{};
  wave::VecQ24V1 direction{};
};

struct AudioPresentationDescriptorV1 final {
  std::uint64_t spectral_seed = 0U;
  std::uint64_t spatial_seed = 0U;
  std::uint64_t medium_identity = 0U;
  std::int64_t observed_frequency_q24 = 0;
  std::int64_t pressure_q24 = 0;
  std::uint8_t physical_acoustic = 0U;
  std::uint8_t accessibility_sonification_only = 0U;
  std::array<std::uint8_t, 6U> reserved{};
};

// Every phenomenon has independent non-colour equivalents. Consumers may
// suppress a modality, but must not infer semantics from colour alone.
struct AccessibilityEquivalentV1 final {
  std::uint64_t shape_identity = 0U;
  std::uint64_t pattern_identity = 0U;
  std::uint64_t text_identity = 0U;
  std::uint64_t haptic_identity = 0U;
};

struct PhenomenonPresentationDescriptorV1 final {
  std::uint64_t packet_id = 0U;
  std::uint64_t source_event_id = 0U;
  std::uint64_t observation_tick = 0U;
  std::uint64_t canonical_snapshot_hash = 0U;
  wave::WaveKindV1 wave_kind = static_cast<wave::WaveKindV1>(0U);
  std::uint8_t dimension = 0U;
  std::uint16_t wave_flags = 0U;
  std::uint16_t active_axis_mask = 0U;
  std::uint16_t reserved0 = 0U;
  std::uint64_t law_head = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t field_head = 0U;
  std::uint64_t field_digest = 0U;
  std::uint64_t material_id = 0U;
  std::uint64_t material_head = 0U;
  std::uint64_t material_digest = 0U;
  wave::MediumKindV1 medium_kind = static_cast<wave::MediumKindV1>(0U);
  std::array<std::uint8_t, 7U> reserved1{};
  std::uint64_t mobius_identity = 0U;
  std::uint64_t mobius_binding_digest = 0U;
  ColorPresentationDescriptorV1 color{};
  ParticlePresentationDescriptorV1 particle{};
  AudioPresentationDescriptorV1 audio{};
  AccessibilityEquivalentV1 accessibility{};
  std::uint64_t descriptor_digest = 0U;
};

struct UnverifiedPhenomenonPresentationProposalReceiptV1 final {
  PresentationWitnessStatusV1 status =
      PresentationWitnessStatusV1::InvalidRequest;
  // These flags make the evidence class machine-readable.
  std::uint8_t proposal_only = 1U;
  std::uint8_t presentation_only = 1U;
  std::uint8_t canonical_state = 0U;
  std::uint8_t runtime_asset = 0U;
  std::uint8_t manifest_admitted = 0U;
  std::uint8_t observation_integrity_checked = 0U;
  std::array<std::uint8_t, 1U> reserved0{};
  std::uint64_t observation_tick = 0U;
  std::uint64_t canonical_snapshot_hash = 0U;
  std::uint64_t context_digest = 0U;
  std::uint64_t observation_digest = 0U;
  std::uint64_t law_digest = 0U;
  std::uint64_t field_digest = 0U;
  std::uint64_t mobius_binding_digest = 0U;
  std::uint32_t descriptor_count = 0U;
  std::uint32_t photon_count = 0U;
  std::uint32_t phonon_count = 0U;
  std::uint32_t arrived_count = 0U;
  std::uint64_t work_units = 0U;
  std::uint64_t cancellation_polls = 0U;
  std::uint64_t proposal_digest = 0U;
};

struct UnverifiedPhenomenonPresentationProposalV1 final {
  std::uint32_t descriptor_count = 0U;
  std::array<std::uint8_t, 12U> reserved{};
  std::array<PhenomenonPresentationDescriptorV1, kMaximumPhenomenaV1>
      descriptors{};
  UnverifiedPhenomenonPresentationProposalReceiptV1 receipt{};
};

// Caller-owned reusable memory keeps the preparation path allocation-free and
// avoids hiding two large fixed-capacity batches on a render/audio thread's
// stack. Scratch is never authoritative and may be overwritten on failure;
// only the separately supplied output has copy-commit guarantees.
struct PhenomenonPresentationScratchV1 final {
  wave::WaveObservationBatchV1 reproduced_observations{};
  UnverifiedPhenomenonPresentationProposalV1 candidate{};
};

struct PhenomenonPresentationProposalRequestV1 final {
  std::uint32_t version = kPhenomenonPresentationWitnessVersionV1;
  std::uint32_t reserved0 = 0U;
  const wave::WaveTransportContextV1 *context = nullptr;
  const wave::ContextAdmissionReceiptV1 *context_admission = nullptr;
  // E1 replays these immutable source records through transport_v1 and
  // requires exact equality with observations before copying any descriptor.
  // That also recovers the final admitted material path without a caller-
  // forgeable packet/material association.
  const wave::WavePacketBatchV1 *packets = nullptr;
  const wave::WaveInteractionBatchV1 *interactions = nullptr;
  const wave::WaveObservationBatchV1 *observations = nullptr;
  PhenomenonPresentationScratchV1 *scratch = nullptr;
  std::uint64_t observation_tick = 0U;
  std::uint64_t canonical_snapshot_hash = 0U;
  UnverifiedMobiusPresentationProposalV1 mobius{};
  std::uint64_t work_budget = kMaximumWorkBudgetV1;
  const std::atomic_bool *cancellation_requested = nullptr;

  // E1 cannot admit either manifest capability. Supplying a manifest or a
  // capability-shaped pointer is an explicit fail-closed request.
  const manifest::ProceduralGenerationManifestV1 *procedural_manifest = nullptr;
  const manifest::authority::ValidatorAdmissionCapabilityV1
      *manifest_admission_capability = nullptr;
  const manifest::authority::GeneratorExecutionVerifierCapabilityV1
      *manifest_execution_capability = nullptr;
};

[[nodiscard]] std::uint64_t
compute_unverified_mobius_presentation_proposal_digest_v1(
    const UnverifiedMobiusPresentationProposalV1 &binding) noexcept;
[[nodiscard]] std::uint64_t compute_phenomenon_descriptor_digest_v1(
    const PhenomenonPresentationDescriptorV1 &descriptor) noexcept;
[[nodiscard]] std::uint64_t compute_unverified_phenomenon_proposal_digest_v1(
    const UnverifiedPhenomenonPresentationProposalV1 &proposal) noexcept;

// ProposalReady means only that an integrity-checked, explicitly unverified
// presentation proposal was produced. It carries no Möbius admission.
[[nodiscard]] PresentationWitnessStatusV1
propose_unverified_phenomenon_presentation_v1(
    const PhenomenonPresentationProposalRequestV1 &request,
    UnverifiedPhenomenonPresentationProposalV1 &output) noexcept;

// There is no Möbius admission issuer in E1. The production witness function
// therefore always returns MissingMobiusAdmission and publishes no output.
// A later authority owner must add a non-public issuer and independently
// verifiable receipt; caller-chosen identities, digests, pointers, or proposal
// objects must never open this lane.
[[nodiscard]] PresentationWitnessStatusV1
build_phenomenon_presentation_witness_v1(
    const PhenomenonPresentationProposalRequestV1 &request) noexcept;

static_assert(sizeof(UnverifiedPhenomenonPresentationProposalV1) <=
                  128U * 1024U,
              "presentation proposal must remain a bounded copied receipt");
static_assert(sizeof(PhenomenonPresentationScratchV1) <= 256U * 1024U,
              "caller-owned presentation scratch must remain bounded");

} // namespace latticewake::presentation::phenomena::v1
