#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace latticewake::codec::lsc::v2 {

inline constexpr std::array<std::uint8_t, 4> kMagic{'L', 'S', 'C', 0x1a};
inline constexpr std::uint16_t kMajor = 2;
inline constexpr std::uint16_t kMinor = 0;
inline constexpr std::size_t kPreambleBytes = 64;
inline constexpr std::size_t kChunkHeaderBytes = 72;
inline constexpr std::size_t kDescriptorBytes = 112;
inline constexpr std::size_t kBasisHeaderBytes = 16;
inline constexpr std::size_t kBasisEntryBytes = 32;
inline constexpr std::size_t kAudioDescriptorBytes = 64;
inline constexpr std::size_t kFrameRecordBytes = 144;
inline constexpr std::size_t kIndexHeaderBytes = 16;
inline constexpr std::size_t kIndexEntryBytes = 48;
inline constexpr std::size_t kFooterBytes = 64;

inline constexpr std::uint32_t kMaximumWidth = 12'288;
inline constexpr std::uint32_t kMaximumHeight = 6'480;
inline constexpr std::uint8_t kMaximumChannels = 64;
inline constexpr std::uint32_t kMaximumSlicesPerFrame = 4'096;
inline constexpr std::uint16_t kMaximumReferences = 16;
inline constexpr std::uint16_t kMaximumTracks = 16;
inline constexpr std::uint64_t kMaximumHeaderBytes = 4U * 1'024U;
inline constexpr std::uint64_t kMaximumMetadataBytes = 2U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumPayloadBytes = 16U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumDecodedSliceBytes =
    16U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumIndexSegmentBytes = 1U * 1'024U * 1'024U;
inline constexpr std::uint32_t kMaximumIndexEntriesPerSegment = 16'384;
inline constexpr std::uint64_t kMaximumResidentIndexBytes =
    64U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumPendingBytes = 32U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumScratchBytes = 64U * 1'024U * 1'024U;
inline constexpr std::uint64_t kMaximumPresentationWindowBytes =
    512U * 1'024U * 1'024U;

constexpr std::uint32_t fourcc(char a, char b, char c, char d) noexcept {
  return static_cast<std::uint32_t>(static_cast<std::uint8_t>(a)) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24U);
}

inline constexpr std::uint32_t kDesc = fourcc('D', 'E', 'S', 'C');
inline constexpr std::uint32_t kBasi = fourcc('B', 'A', 'S', 'I');
inline constexpr std::uint32_t kAudd = fourcc('A', 'U', 'D', 'D');
inline constexpr std::uint32_t kFram = fourcc('F', 'R', 'A', 'M');
inline constexpr std::uint32_t kSlce = fourcc('S', 'L', 'C', 'E');
inline constexpr std::uint32_t kIndx = fourcc('I', 'N', 'D', 'X');
inline constexpr std::uint32_t kFoot = fourcc('F', 'O', 'O', 'T');

enum class Topology : std::uint8_t { Planar = 1, Mobius = 2 };
enum class Orientation : std::uint8_t { Normal = 1, Reflected = 2 };
enum class OpenMode : std::uint8_t { Committed = 1, LiveIncomplete = 2 };
enum class FrameType : std::uint8_t { Intra = 1, Predictive = 2 };

enum class Error : std::uint8_t {
  None = 0,
  InvalidArgument,
  UnsupportedVersion,
  UnknownCriticalChunk,
  NonzeroReserved,
  LimitExceeded,
  Overflow,
  Truncated,
  CorruptHeader,
  CorruptPayload,
  InvalidOrder,
  DuplicateId,
  BasisMismatch,
  TopologyMismatch,
  OrientationMismatch,
  ReferenceCycle,
  MissingMandatoryChunk,
  FooterMismatch,
  IndexNotSorted,
  SeekNotFound,
  Backpressure,
  Cancelled,
  DeadlineExceeded,
  LiveIncomplete,
};

struct Result final {
  Error error = Error::None;
  const char *detail = "ok";
  [[nodiscard]] explicit operator bool() const noexcept {
    return error == Error::None;
  }
};

struct ExecutionControl final {
  const std::atomic_bool *cancelled = nullptr;
  bool has_deadline = false;
  std::chrono::steady_clock::time_point deadline{};
};

struct Preamble final {
  OpenMode mode = OpenMode::Committed;
  std::array<std::uint8_t, 32> semantic_digest{};
  std::uint64_t first_chunk_offset = kPreambleBytes;
  std::uint64_t footer_offset = 0;
};

struct ChunkHeader final {
  std::uint32_t type = 0;
  std::uint32_t flags = 0;
  std::uint64_t chunk_id = 0;
  std::uint64_t payload_bytes = 0;
  std::uint64_t decoded_bytes = 0;
  std::uint16_t track_id = 0;
  std::uint16_t reference_count = 0;
  std::uint32_t slice_id = 0;
  std::uint64_t frame_id = 0;
  std::int64_t pts = 0;
  std::uint32_t payload_crc32c = 0;
};

inline constexpr std::uint32_t kChunkCritical = 1U << 0U;
inline constexpr std::uint32_t kChunkRecoveryRoot = 1U << 1U;
inline constexpr std::uint32_t kChunkReflected = 1U << 2U;
inline constexpr std::uint32_t kKnownChunkFlags =
    kChunkCritical | kChunkRecoveryRoot | kChunkReflected;

struct Descriptor final {
  std::uint16_t profile = 0;
  Topology topology = Topology::Planar;
  Orientation seam_orientation = Orientation::Normal;
  std::uint8_t channel_count = 0;
  std::uint8_t bytes_per_sample = 0;
  std::uint32_t coded_width = 0;
  std::uint32_t coded_height = 0;
  std::uint32_t display_width = 0;
  std::uint32_t display_height = 0;
  std::uint16_t tile_width = 0;
  std::uint16_t tile_height = 0;
  std::uint32_t timebase_numerator = 0;
  std::uint32_t timebase_denominator = 0;
  std::uint64_t stream_id = 0;
  std::uint64_t basis_family_id = 0;
  std::uint32_t topology_contract_magic = 0;
  std::uint16_t topology_contract_major = 0;
  std::uint16_t topology_contract_minor = 0;
  std::uint64_t topology_authority = 0;
  std::uint64_t topology_descriptor_hash = 0;
  std::array<std::uint8_t, 32> semantic_digest{};
};

struct BasisEntry final {
  std::uint64_t basis_id = 0;
  std::uint8_t support_unit = 0;
  std::int64_t support_minimum = 0;
  std::int64_t support_maximum = 0;
  std::uint32_t normalization_q30 = 0;
};

struct BasisDescriptor final {
  std::uint64_t basis_family_id = 0;
  std::span<const BasisEntry> entries{};
};

struct AudioDescriptor final {
  Topology topology = Topology::Planar;
  Orientation seam_orientation = Orientation::Normal;
  std::uint8_t phase_policy = 0;
  std::uint8_t object_count = 0;
  std::uint8_t rendered_voice_count = 0;
  std::uint8_t critical_cue_count = 0;
  std::uint32_t sample_rate_hz = 0;
  std::uint16_t time_bins = 0;
  std::uint16_t frequency_bins = 0;
  std::uint64_t spectral_basis_id = 0;
  std::uint64_t spatial_basis_id = 0;
  std::uint64_t object_layout_id = 0;
  std::int32_t seam_phase_turn_q31 = 0;
  std::uint16_t hidden_axis_signature_mask = 0;
};

struct FrameRecord final {
  std::uint16_t track_id = 0;
  std::uint64_t frame_id = 0;
  std::int64_t pts = 0;
  std::uint64_t duration = 0;
  FrameType frame_type = FrameType::Intra;
  std::span<const std::uint64_t> references{};
};

struct SliceRecord final {
  std::uint16_t track_id = 0;
  std::uint64_t frame_id = 0;
  std::int64_t pts = 0;
  std::uint32_t slice_id = 0;
  Orientation orientation = Orientation::Normal;
  bool recovery_root = false;
  std::uint64_t decoded_bytes = 0;
};

struct IndexEntry final {
  std::uint16_t track_id = 0;
  Orientation orientation = Orientation::Normal;
  bool recovery_root = false;
  std::uint32_t slice_id = 0;
  std::int64_t pts = 0;
  std::uint64_t frame_id = 0;
  std::uint64_t chunk_id = 0;
  std::uint64_t chunk_offset = 0;
  std::uint64_t decoded_bytes = 0;
};

struct Footer final {
  std::uint64_t final_index_offset = 0;
  std::uint64_t chunk_count = 0;
  std::uint64_t stream_bytes = 0;
  std::uint64_t descriptor_chunk_id = 0;
  std::array<std::uint8_t, 32> semantic_digest{};
};

struct Binding final {
  Topology topology = Topology::Planar;
  Orientation orientation = Orientation::Normal;
  std::uint64_t basis_family_id = 0;
  std::uint64_t topology_descriptor_hash = 0;
  std::array<std::uint8_t, 32> semantic_digest{};
};

[[nodiscard]] bool is_known_chunk(std::uint32_t type) noexcept;
[[nodiscard]] std::uint32_t
crc32c(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] Result check_control(const ExecutionControl &control) noexcept;
[[nodiscard]] bool index_less(const IndexEntry &left,
                              const IndexEntry &right) noexcept;

[[nodiscard]] Result encode_preamble(const Preamble &value,
                                     std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_preamble(std::span<const std::uint8_t> input,
                                     Preamble &output) noexcept;
[[nodiscard]] Result
encode_chunk_header(const ChunkHeader &value,
                    std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_chunk_header(std::span<const std::uint8_t> input,
                                         ChunkHeader &output) noexcept;
[[nodiscard]] Result encode_descriptor(const Descriptor &value,
                                       std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_descriptor(std::span<const std::uint8_t> input,
                                       Descriptor &output) noexcept;
[[nodiscard]] Result encode_basis(const BasisDescriptor &value,
                                  std::span<std::uint8_t> output,
                                  std::size_t &written) noexcept;
[[nodiscard]] Result decode_basis(std::span<const std::uint8_t> input,
                                  std::span<BasisEntry> entry_storage,
                                  std::uint64_t &family_id,
                                  std::size_t &entry_count) noexcept;
[[nodiscard]] Result encode_audio(const AudioDescriptor &value,
                                  std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_audio(std::span<const std::uint8_t> input,
                                  AudioDescriptor &output) noexcept;
[[nodiscard]] Result encode_frame(const FrameRecord &value,
                                  std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_frame(std::span<const std::uint8_t> input,
                                  const ChunkHeader &header,
                                  FrameRecord &output,
                                  std::span<std::uint64_t> references,
                                  std::size_t &reference_count) noexcept;
[[nodiscard]] Result encode_index(std::span<const IndexEntry> entries,
                                  std::uint64_t previous_index_offset,
                                  std::span<std::uint8_t> output,
                                  std::size_t &written) noexcept;
[[nodiscard]] Result decode_index(std::span<const std::uint8_t> input,
                                  std::span<IndexEntry> output,
                                  std::uint64_t &previous_index_offset,
                                  std::size_t &entry_count) noexcept;
[[nodiscard]] Result encode_footer(const Footer &value,
                                   std::span<std::uint8_t> output) noexcept;
[[nodiscard]] Result decode_footer(std::span<const std::uint8_t> input,
                                   Footer &output) noexcept;

[[nodiscard]] const char *error_name(Error error) noexcept;

} // namespace latticewake::codec::lsc::v2
