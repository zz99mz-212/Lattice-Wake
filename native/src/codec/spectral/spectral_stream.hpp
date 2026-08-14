#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace latticewake::codec::spectral {

inline constexpr std::uint8_t kStreamMajor = 1;
inline constexpr std::uint8_t kStreamMinor = 0;
inline constexpr std::uint32_t kQ30One = UINT32_C(1) << 30U;

enum class Profile : std::uint8_t {
  LosslessReference = 1,
  PerceptualBounded = 2,
};

enum class ColorModel : std::uint8_t {
  Xyz = 1,
  MultiPrimary = 2,
  SpectralBasis = 3,
};

enum class TransferFunction : std::uint8_t { Linear = 1 };

enum class ChannelSemantic : std::uint8_t {
  Color = 1,
  Alpha = 2,
  Depth = 3,
  MotionX = 4,
  MotionY = 5,
  Auxiliary = 6,
};

enum class Backend : std::uint8_t { CpuScalar = 1, CpuSimd = 2, Spirv = 3 };

struct Channel final {
  ChannelSemantic semantic{ChannelSemantic::Color};
  std::uint16_t quantization_step{1};
  std::uint16_t maximum_error{0};
};

// Matrix coefficients are signed Q2.30, in XYZ-major order. For N declared
// color channels the layout is X[N], Y[N], Z[N]. This makes color meaning
// explicit for XYZ, multi-primary, and sampled spectral-basis inputs.
struct Colorimetry final {
  ColorModel model{ColorModel::Xyz};
  TransferFunction transfer{TransferFunction::Linear};
  std::int32_t white_x_q30{
      static_cast<std::int32_t>(kQ30One * 3127ULL / 10000ULL)};
  std::int32_t white_y_q30{
      static_cast<std::int32_t>(kQ30One * 3290ULL / 10000ULL)};
  std::vector<std::uint8_t> color_channel_indices;
  std::vector<std::int32_t> basis_to_xyz_q30;
  std::string basis_id{"CIE-XYZ-D65"};
};

struct FrameDescriptor final {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint16_t tile_width{32};
  std::uint16_t tile_height{32};
  Profile profile{Profile::LosslessReference};
  std::vector<Channel> channels;
  Colorimetry colorimetry;
};

struct Frame final {
  FrameDescriptor descriptor;
  // Interleaved unsigned normalized samples. Alpha, depth, motion and aux
  // channels are carried only when explicitly declared in descriptor.channels.
  std::vector<std::uint16_t> samples;
};

struct Limits final {
  std::uint32_t max_width{8192};
  std::uint32_t max_height{8192};
  std::uint64_t max_pixels{UINT64_C(16) * 1024U * 1024U};
  std::uint8_t max_channels{16};
  std::uint16_t max_tile_width{64};
  std::uint16_t max_tile_height{64};
  std::uint32_t max_tiles{1U << 20U};
  std::uint32_t max_header_bytes{16U * 1024U};
  std::uint32_t max_chunk_encoded_bytes{1024U * 1024U};
  std::uint32_t max_tile_decoded_bytes{256U * 1024U};
  std::uint64_t max_stream_encoded_bytes{512ULL * 1024ULL * 1024ULL};
  std::uint64_t max_stream_decoded_bytes{256ULL * 1024ULL * 1024ULL};
  std::uint32_t max_expansion_ratio{32768};
  std::uint32_t max_pending_bytes{2U * 1024U * 1024U};
  std::uint64_t max_work_units{UINT64_C(1) << 31U};
};

struct ExecutionControl final {
  const std::atomic_bool *cancelled{nullptr};
  bool has_deadline{false};
  std::chrono::steady_clock::time_point deadline{};
};

struct EncodeOptions final {
  Limits limits{};
  Backend requested_backend{Backend::CpuScalar};
  ExecutionControl control{};
};

struct Receipt final {
  Backend requested_backend{Backend::CpuScalar};
  Backend executed_backend{Backend::CpuScalar};
  std::string fallback_reason;
  std::uint64_t input_bytes{0};
  std::uint64_t output_bytes{0};
  std::uint64_t peak_scratch_bytes{0};
  std::uint64_t work_units{0};
  std::uint32_t tiles{0};
};

enum class Error : std::uint8_t {
  None = 0,
  InvalidArgument,
  UnsupportedVersion,
  UnknownCriticalFeature,
  LimitExceeded,
  ExpansionRatioExceeded,
  Truncated,
  Corrupt,
  NonCanonical,
  Cancelled,
  DeadlineExceeded,
  Backpressure,
  TrailingData,
};

struct Result final {
  Error error{Error::None};
  std::string detail;
  [[nodiscard]] explicit operator bool() const noexcept {
    return error == Error::None;
  }
};

struct EncodedStream final {
  std::vector<std::uint8_t> bytes;
  Receipt receipt;
};

[[nodiscard]] Result encode(const Frame &frame, const EncodeOptions &options,
                            EncodedStream &output);

struct DecodedTile final {
  std::uint32_t sequence{0};
  std::uint32_t x{0};
  std::uint32_t y{0};
  std::uint16_t width{0};
  std::uint16_t height{0};
  std::vector<std::uint16_t> samples;
};

enum class FeedState : std::uint8_t {
  NeedMore,
  Progress,
  Backpressure,
  Complete,
  Failed
};

struct FeedResult final {
  FeedState state{FeedState::NeedMore};
  Result result{};
  std::uint32_t tiles_emitted{0};
};

using TileSink =
    std::function<bool(const FrameDescriptor &, const DecodedTile &)>;

class IncrementalDecoder final {
public:
  explicit IncrementalDecoder(Limits limits = {},
                              ExecutionControl control = {});

  [[nodiscard]] FeedResult feed(std::span<const std::uint8_t> bytes,
                                const TileSink &sink);
  [[nodiscard]] FeedResult finish(const TileSink &sink);
  [[nodiscard]] const FrameDescriptor *descriptor() const noexcept;
  [[nodiscard]] const Receipt &receipt() const noexcept { return receipt_; }
  [[nodiscard]] bool complete() const noexcept { return complete_; }
  void reset();

private:
  FeedResult fail(Error error, std::string detail);
  Limits limits_;
  ExecutionControl control_;
  std::vector<std::uint8_t> pending_;
  FrameDescriptor descriptor_{};
  Receipt receipt_{};
  std::uint64_t declared_encoded_bytes_{0};
  std::uint64_t declared_decoded_bytes_{0};
  std::uint64_t consumed_bytes_{0};
  std::uint64_t decoded_bytes_{0};
  std::uint32_t expected_tiles_{0};
  std::uint32_t next_sequence_{0};
  std::uint32_t rolling_crc_{0};
  bool header_parsed_{false};
  bool complete_{false};
  bool failed_{false};
};

struct Xyz final {
  double x{0.0};
  double y{0.0};
  double z{0.0};
};

struct LinearRgb final {
  double r{0.0};
  double g{0.0};
  double b{0.0};
};

[[nodiscard]] Result color_sample_to_xyz(const FrameDescriptor &descriptor,
                                         std::span<const std::uint16_t> pixel,
                                         Xyz &xyz);
[[nodiscard]] LinearRgb xyz_to_linear_srgb(Xyz xyz) noexcept;

[[nodiscard]] const char *error_name(Error error) noexcept;

} // namespace latticewake::codec::spectral
