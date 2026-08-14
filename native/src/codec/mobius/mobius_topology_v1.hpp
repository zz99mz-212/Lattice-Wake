#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::codec::mobius {

inline constexpr std::uint32_t kContractMagicV1 = UINT32_C(0x31424d4c);
inline constexpr std::uint16_t kContractMajorV1 = 1;
inline constexpr std::uint16_t kContractMinorV1 = 0;
inline constexpr std::uint64_t kDerivedPresentationAuthorityV1 =
    UINT64_C(0x6c73632d64727631);
inline constexpr std::uint32_t kMaximumCodedWidthV1 = 12'288;
inline constexpr std::uint32_t kMaximumCodedHeightV1 = 6'480;
inline constexpr std::uint8_t kMaximumSpectralChannelsV1 = 64;
inline constexpr std::uint32_t kMaximumTilesPerSliceV1 = 4'096;
inline constexpr std::uint64_t kMaximumScratchBytesPerWorkerV1 =
    UINT64_C(64) * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumResidentWindowBytesV1 =
    UINT64_C(512) * 1'024U * 1'024U;

enum class TopologyV1 : std::uint8_t { Planar = 1, Mobius = 2 };

enum class OrientationV1 : std::uint8_t { Normal = 1, Reflected = 2 };

enum class ProfileV1 : std::uint8_t {
  PlanarScalar = 1,
  Spectral64 = 2,
  Native12K = 3,
  AudioSpectralSpatial = 4,
};

enum class SupportUnitV1 : std::uint8_t {
  NanometreQ16 = 1,
  NormalizedQ30 = 2,
  AbstractBasisQ24 = 3,
};

enum class PhasePolicyV1 : std::uint8_t {
  Unspecified = 0,
  PreserveComplex = 1,
  ConjugateOnTwist = 2,
  DeclaredRotation = 3,
};

enum class DirectionV1 : std::uint8_t {
  ForwardU = 1,
  BackwardU = 2,
  PositiveV = 3,
  NegativeV = 4,
};

enum class TraversalOperationV1 : std::uint8_t {
  ForwardPermutation = 1,
  InversePermutation = 2,
};

enum class FallbackReasonV1 : std::uint8_t {
  None = 0,
  MobiusCapabilityUnavailable = 1,
};

enum class ErrorV1 : std::uint8_t {
  None = 0,
  InvalidIdentity,
  UnsupportedVersion,
  InvalidProfile,
  InvalidExtent,
  InvalidChannelCount,
  InvalidTileGeometry,
  InvalidBasis,
  DuplicateBasis,
  InvalidAudioMetadata,
  Overflow,
  LimitExceeded,
  OutOfBounds,
  SeamMismatch,
  OrientationMismatch,
  UnsupportedTopology,
  InvalidBuffer,
  AliasedScratch,
  Cancelled,
  DeadlineExceeded,
};

struct ContractIdentityV1 final {
  std::uint32_t magic = kContractMagicV1;
  std::uint16_t major = kContractMajorV1;
  std::uint16_t minor = kContractMinorV1;
  std::uint64_t authority = kDerivedPresentationAuthorityV1;
  ProfileV1 profile = ProfileV1::PlanarScalar;
};

struct LimitsV1 final {
  std::uint32_t maximum_width = kMaximumCodedWidthV1;
  std::uint32_t maximum_height = kMaximumCodedHeightV1;
  std::uint8_t maximum_channels = kMaximumSpectralChannelsV1;
  std::uint32_t maximum_tiles = kMaximumTilesPerSliceV1;
  std::uint64_t maximum_scratch_bytes = kMaximumScratchBytesPerWorkerV1;
  std::uint64_t maximum_resident_window_bytes =
      kMaximumResidentWindowBytesV1;
};

struct SpectralChannelV1 final {
  std::uint64_t basis_identity = 0;
  SupportUnitV1 support_unit = SupportUnitV1::NanometreQ16;
  std::int64_t support_minimum = 0;
  std::int64_t support_maximum = 0;
  std::uint32_t normalization_q30 = 0;
};

struct SpectralBasisV1 final {
  std::uint64_t basis_family_identity = 0;
  std::uint8_t channel_count = 0;
  std::array<SpectralChannelV1, kMaximumSpectralChannelsV1> channels{};
};

struct FrameLayoutRequestV1 final {
  ContractIdentityV1 identity{};
  TopologyV1 topology = TopologyV1::Planar;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  std::uint8_t bytes_per_sample = 0;
  std::uint16_t resident_tile_window = 0;
  SpectralBasisV1 spectral_basis{};
};

struct FrameLayoutV1 final {
  ContractIdentityV1 identity{};
  TopologyV1 topology = TopologyV1::Planar;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  std::uint16_t tiles_x = 0;
  std::uint16_t tiles_y = 0;
  std::uint32_t tile_count = 0;
  std::uint8_t channel_count = 0;
  std::uint8_t bytes_per_sample = 0;
  std::uint16_t resident_tile_window = 0;
  std::uint64_t total_sample_count = 0;
  std::uint64_t total_decoded_bytes = 0;
  std::uint64_t maximum_tile_bytes = 0;
  std::uint64_t resident_window_bytes = 0;
  std::uint64_t descriptor_hash = 0;
};

struct TileDescriptorV1 final {
  std::uint32_t sequence = 0;
  std::uint32_t x = 0;
  std::uint32_t y = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint64_t sample_count = 0;
  std::uint64_t decoded_bytes = 0;
};

struct OrientedCoordinateV1 final {
  std::uint32_t u = 0;
  std::uint32_t v = 0;
  OrientationV1 orientation = OrientationV1::Normal;
};

struct TraversalAddressV1 final {
  std::uint32_t u = 0;
  std::uint32_t v = 0;
  std::uint8_t channel = 0;
  OrientationV1 orientation = OrientationV1::Normal;
};

struct TraversalShapeV1 final {
  TopologyV1 topology = TopologyV1::Planar;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t channels = 0;
};

struct AudioTimeFrequencyMetadataV1 final {
  ContractIdentityV1 identity{
      .magic = kContractMagicV1,
      .major = kContractMajorV1,
      .minor = kContractMinorV1,
      .authority = kDerivedPresentationAuthorityV1,
      .profile = ProfileV1::AudioSpectralSpatial,
  };
  TopologyV1 topology = TopologyV1::Planar;
  std::uint32_t sample_rate_hz = 0;
  std::uint16_t time_bin_count = 0;
  std::uint16_t frequency_bin_count = 0;
  std::uint64_t spectral_basis_identity = 0;
  std::uint64_t spatial_basis_identity = 0;
  std::uint64_t object_layout_identity = 0;
  std::uint16_t hidden_axis_signature_mask = 0;
  std::uint8_t object_count = 0;
  std::uint8_t rendered_voice_count = 0;
  std::uint8_t accessibility_critical_cue_count = 0;
  bool half_twist_enabled = false;
  OrientationV1 frequency_orientation_at_seam = OrientationV1::Normal;
  PhasePolicyV1 phase_policy = PhasePolicyV1::Unspecified;
  std::int32_t seam_phase_turn_q31 = 0;
};

struct ExecutionControlV1 final {
  const std::atomic_bool *cancelled = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
};

struct LayoutReceiptV1 final {
  TopologyV1 topology = TopologyV1::Planar;
  ProfileV1 profile = ProfileV1::PlanarScalar;
  std::uint64_t descriptor_hash = 0;
  std::uint64_t declared_sample_count = 0;
  std::uint64_t declared_decoded_bytes = 0;
  std::uint64_t resident_window_bytes = 0;
  std::uint64_t peak_internal_bytes = 0;
  std::uint64_t work_units = 0;
  std::uint32_t tile_count = 0;
};

struct TraversalReceiptV1 final {
  TopologyV1 topology = TopologyV1::Planar;
  TraversalOperationV1 operation =
      TraversalOperationV1::ForwardPermutation;
  std::uint64_t sample_count = 0;
  std::uint64_t work_units = 0;
  std::uint64_t caller_scratch_bytes = 0;
  std::uint64_t peak_internal_bytes = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t traversal_hash = 0;
};

struct SeamReceiptV1 final {
  TopologyV1 topology = TopologyV1::Planar;
  std::uint64_t seam_pairs_checked = 0;
  std::uint64_t work_units = 0;
  std::uint64_t cancellation_polls = 0;
  std::uint64_t seam_hash = 0;
};

struct TopologySelectionV1 final {
  TopologyV1 requested = TopologyV1::Planar;
  TopologyV1 executed = TopologyV1::Planar;
  FallbackReasonV1 fallback_reason = FallbackReasonV1::None;
};

[[nodiscard]] ErrorV1 validate_identity(const ContractIdentityV1 &identity,
                                        ProfileV1 expected) noexcept;

[[nodiscard]] ErrorV1
validate_spectral_basis(const SpectralBasisV1 &basis,
                        std::uint8_t expected_channels,
                        std::uint64_t &work_units) noexcept;

[[nodiscard]] ErrorV1
validate_audio_metadata(const AudioTimeFrequencyMetadataV1 &metadata,
                        std::uint64_t &metadata_hash) noexcept;

[[nodiscard]] ErrorV1 build_frame_layout(const FrameLayoutRequestV1 &request,
                                         const LimitsV1 &limits,
                                         FrameLayoutV1 &output,
                                         LayoutReceiptV1 &receipt) noexcept;

[[nodiscard]] ErrorV1 tile_descriptor(const FrameLayoutV1 &layout,
                                      std::uint32_t sequence,
                                      TileDescriptorV1 &output) noexcept;

[[nodiscard]] ErrorV1 normalize_lifted(const FrameLayoutV1 &layout,
                                       std::int64_t lifted_u,
                                       std::int64_t lifted_v,
                                       OrientedCoordinateV1 &output) noexcept;

[[nodiscard]] ErrorV1 step_neighbor(const FrameLayoutV1 &layout,
                                    const OrientedCoordinateV1 &origin,
                                    DirectionV1 direction,
                                    OrientedCoordinateV1 &output) noexcept;

[[nodiscard]] ErrorV1 verify_seam(const FrameLayoutV1 &layout,
                                  const ExecutionControlV1 &control,
                                  SeamReceiptV1 &receipt) noexcept;

[[nodiscard]] ErrorV1 traversal_address(const TraversalShapeV1 &shape,
                                        std::uint64_t traversal_index,
                                        TraversalAddressV1 &output) noexcept;

[[nodiscard]] ErrorV1 traversal_index(const TraversalShapeV1 &shape,
                                      const TraversalAddressV1 &address,
                                      std::uint64_t &output) noexcept;

[[nodiscard]] ErrorV1
transform_samples(const TraversalShapeV1 &shape,
                  TraversalOperationV1 operation,
                  std::span<const std::uint16_t> input,
                  std::span<std::uint16_t> output,
                  std::span<std::uint16_t> caller_scratch,
                  const ExecutionControlV1 &control,
                  TraversalReceiptV1 &receipt) noexcept;

[[nodiscard]] ErrorV1 select_topology(TopologyV1 requested,
                                      bool mobius_capability_available,
                                      bool allow_planar_fallback,
                                      TopologySelectionV1 &output) noexcept;

[[nodiscard]] const char *error_name(ErrorV1 error) noexcept;

} // namespace latticewake::codec::mobius
