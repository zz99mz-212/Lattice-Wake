#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::codec::conformance {

// This decoder is deliberately independent from the production codec.  It
// only verifies the v2 outer container and emits a bounded semantic trace;
// SLCE payload bytes remain opaque derived-presentation data.

constexpr std::uint32_t make_fourcc(char a, char b, char c, char d) noexcept {
  return static_cast<std::uint32_t>(static_cast<std::uint8_t>(a)) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24U);
}

inline constexpr std::uint32_t kDesc = make_fourcc('D', 'E', 'S', 'C');
inline constexpr std::uint32_t kBasi = make_fourcc('B', 'A', 'S', 'I');
inline constexpr std::uint32_t kAudd = make_fourcc('A', 'U', 'D', 'D');
inline constexpr std::uint32_t kFram = make_fourcc('F', 'R', 'A', 'M');
inline constexpr std::uint32_t kSlce = make_fourcc('S', 'L', 'C', 'E');
inline constexpr std::uint32_t kIndx = make_fourcc('I', 'N', 'D', 'X');
inline constexpr std::uint32_t kFoot = make_fourcc('F', 'O', 'O', 'T');

// Frozen mobius_topology_v1 contract identity from the public LSC v2
// specification. This is deliberately a literal wire value, not a production
// header dependency.
inline constexpr std::uint32_t kMobiusTopologyMagic = UINT32_C(0x31424d4c);
inline constexpr std::uint64_t kDefaultBasisFamily =
    make_fourcc('D', 'C', 'T', '1');

inline constexpr std::uint8_t kPlanarTopology = 1U;
inline constexpr std::uint8_t kMobiusTopology = 2U;
inline constexpr std::uint8_t kNormalOrientation = 1U;
inline constexpr std::uint8_t kReflectedOrientation = 2U;

inline constexpr std::size_t kPreambleBytes = 64;
inline constexpr std::size_t kChunkHeaderBytes = 72;
inline constexpr std::size_t kDescriptorBytes = 112;
inline constexpr std::size_t kBasisHeaderBytes = 16;
inline constexpr std::size_t kBasisEntryBytes = 32;
inline constexpr std::size_t kAudioDescriptorBytes = 64;
inline constexpr std::size_t kFrameBytes = 144;
inline constexpr std::size_t kIndexHeaderBytes = 16;
inline constexpr std::size_t kIndexEntryBytes = 48;
inline constexpr std::size_t kFooterBytes = 64;
inline constexpr std::size_t kReferenceFixtureBytes = 1'223;
inline constexpr std::size_t kReferenceFixtureExtensionBytes = 1'296;

inline constexpr std::uint32_t kPreambleLiveIncomplete = 1U << 0U;
inline constexpr std::uint32_t kChunkCritical = 1U << 0U;
inline constexpr std::uint32_t kChunkRecoveryRoot = 1U << 1U;
inline constexpr std::uint32_t kChunkReflected = 1U << 2U;
inline constexpr std::uint32_t kChunkKnownFlags =
    kChunkCritical | kChunkRecoveryRoot | kChunkReflected;
inline constexpr std::uint8_t kIndexRecoveryRoot = 1U << 0U;

// These names are retained as convenient wire orientation values.  Index
// entries carry orientation as a byte, not as a flag bit.
inline constexpr std::uint8_t kIndexNormal = kNormalOrientation;
inline constexpr std::uint8_t kIndexReflected = kReflectedOrientation;

inline constexpr std::uint32_t kMaximumWidth = 12'288;
inline constexpr std::uint32_t kMaximumHeight = 6'480;
inline constexpr std::uint16_t kMaximumChannels = 64;
inline constexpr std::uint16_t kMaximumTracks = 16;
inline constexpr std::uint16_t kMaximumReferences = 16;
inline constexpr std::uint32_t kMaximumSlicesPerFrame = 4'096;
inline constexpr std::size_t kMaximumHeaderBytes = 4 * 1024;
inline constexpr std::size_t kMaximumMetadataBytes = 2 * 1024 * 1024;
inline constexpr std::size_t kMaximumSliceBytes = 16 * 1024 * 1024;
inline constexpr std::size_t kMaximumIndexBytes = 1 * 1024 * 1024;
inline constexpr std::uint32_t kMaximumIndexEntries = 16'384;
inline constexpr std::size_t kMaximumPresentationBytes = 512 * 1024 * 1024;

enum class DecodeError : std::uint8_t {
  None = 0,
  Truncated,
  InvalidPreamble,
  UnsupportedVersion,
  InvalidPreambleFlags,
  InvalidHeader,
  InvalidHeaderCrc,
  InvalidPayloadCrc,
  LengthOverflow,
  ResourceLimit,
  InvalidOrder,
  UnknownCriticalChunk,
  InvalidFlags,
  ReservedNonZero,
  DuplicateChunkId,
  InvalidDescriptor,
  DescriptorBindingMismatch,
  InvalidBasis,
  BasisBindingMismatch,
  InvalidAudioDescriptor,
  OrientationMismatch,
  InvalidFrame,
  InvalidReference,
  InvalidIndex,
  InvalidIndexOrder,
  InvalidFooter,
  TraceCapacity,
  LiveIncomplete,
};

[[nodiscard]] const char *decode_error_name(DecodeError error) noexcept;

enum class TraceEventKind : std::uint8_t {
  Descriptor = 1,
  Chunk = 2,
  Index = 3,
  Footer = 4,
};

// A fixed-size event is intentional: a caller can provide stack storage and
// the decoder never creates a collection from stream-declared counts.
struct TraceEvent {
  TraceEventKind kind{};
  std::uint8_t orientation{};
  std::uint8_t recovery_root{};
  std::uint8_t reserved0{};
  std::uint32_t fourcc{};
  std::uint64_t offset{};
  std::uint64_t chunk_id{};
  std::uint64_t payload_bytes{};
  std::uint64_t decoded_bytes{};
  std::uint64_t frame_id{};
  std::int64_t pts{};
  std::uint32_t slice_id{};
  std::uint16_t track{};
  std::uint16_t flags{};

  // Descriptor fields.  They are zero for non-descriptor events.
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t display_width{};
  std::uint32_t display_height{};
  std::uint16_t tile_width{};
  std::uint16_t tile_height{};
  std::uint16_t profile{};
  std::uint16_t channels{};
  std::uint16_t descriptor_layout_version{};
  std::uint8_t topology{};
  std::uint8_t bytes_per_sample{};
  std::uint8_t seam_axis{};
  std::uint8_t reserved1{};
  std::uint32_t timebase_numerator{};
  std::uint32_t timebase_denominator{};
  std::uint64_t stream_id{};
  std::uint32_t topology_magic{};
  std::uint16_t topology_version{};
  std::uint16_t reserved2{};
  std::uint64_t derived_presentation_authority{};
  std::uint64_t topology_descriptor_hash_value{};
  std::uint64_t basis_family{};
  std::uint16_t topology_minor{};
  std::uint16_t reserved3{};
  // The wire hash is eight bytes in v2; the fixed array preserves the
  // original trace shape and contains the value in its first eight bytes.
  std::array<std::uint8_t, 32> topology_descriptor_hash{};
  std::array<std::uint8_t, 32> semantic_digest{};

  // Audio descriptor fields.  They are zero for non-audio events.
  std::uint16_t audio_layout_version{};
  std::uint8_t audio_phase_policy{};
  std::uint8_t audio_object_count{};
  std::uint8_t audio_rendered_voice_count{};
  std::uint8_t audio_critical_cue_count{};
  std::uint32_t audio_sample_rate{};
  std::uint16_t audio_time_bins{};
  std::uint16_t audio_frequency_bins{};
  std::uint64_t audio_spectral_basis{};
  std::uint64_t audio_spatial_basis{};
  std::uint64_t audio_object_layout{};
  std::int32_t audio_seam_phase_turn{};
  std::uint16_t audio_hidden_axis_mask{};

  // FRAM payload fields.  References are always copied into fixed storage.
  std::uint64_t frame_duration{};
  std::uint8_t frame_type{};
  std::array<std::uint64_t, 16> frame_references{};

  // Index fields.  They are zero for non-index events.
  std::uint64_t target_offset{};
  std::uint64_t target_chunk_id{};
  std::uint64_t target_payload_bytes{};
  std::uint64_t target_decoded_bytes{};

  std::uint64_t footer_final_index_offset{};
  std::uint64_t footer_chunk_count{};
  std::uint64_t footer_stream_bytes{};
  std::uint64_t footer_descriptor_chunk_id{};
};

struct DecodeResult {
  DecodeError error{DecodeError::None};
  std::size_t consumed_bytes{};
  std::size_t trace_events{};
  bool committed{};
};

// The input is an untrusted complete byte span.  `trace` is caller-owned
// bounded storage; on TraceCapacity the result is not a committed artifact.
[[nodiscard]] DecodeResult decode_lsc_container_v2(
    std::span<const std::uint8_t> input,
    std::span<TraceEvent> trace) noexcept;

// Writes the literal little-endian corpus stream into caller-owned storage.
// The optional extension is a single non-critical opaque chunk after AUDD;
// zero means the supplied span is too small.
[[nodiscard]] std::size_t write_lsc_container_v2_reference_fixture(
    std::span<std::uint8_t> output,
    bool include_unknown_noncritical = false) noexcept;

} // namespace latticewake::codec::conformance
