#include "persistence/profile_metadata/profile_metadata_codec_v3.hpp"

#include <algorithm>

namespace latticewake::persistence::profile_metadata {
namespace {

constexpr std::array<std::byte, 4> kMagic{
    std::byte{'L'}, std::byte{'W'}, std::byte{'P'}, std::byte{'M'}};
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::size_t kChecksumOffset = 56;

void write_u16(EncodedProfileMetadataV3& output, std::size_t offset,
               std::uint16_t value) noexcept {
  output[offset] = static_cast<std::byte>(value);
  output[offset + 1] = static_cast<std::byte>(value >> 8U);
}

void write_u32(EncodedProfileMetadataV3& output, std::size_t offset,
               std::uint32_t value) noexcept {
  for (std::uint32_t index = 0; index < 4; ++index)
    output[offset + index] = static_cast<std::byte>(value >> (index * 8U));
}

void write_u64(EncodedProfileMetadataV3& output, std::size_t offset,
               std::uint64_t value) noexcept {
  for (std::uint32_t index = 0; index < 8; ++index)
    output[offset + index] = static_cast<std::byte>(value >> (index * 8U));
}

std::uint16_t read_u16(std::span<const std::byte> input,
                       std::size_t offset) noexcept {
  return static_cast<std::uint16_t>(
      std::to_integer<std::uint16_t>(input[offset]) |
      (std::to_integer<std::uint16_t>(input[offset + 1]) << 8U));
}

std::uint32_t read_u32(std::span<const std::byte> input,
                       std::size_t offset) noexcept {
  std::uint32_t result = 0;
  for (std::uint32_t index = 0; index < 4; ++index)
    result |= std::to_integer<std::uint32_t>(input[offset + index]) <<
              (index * 8U);
  return result;
}

std::uint64_t read_u64(std::span<const std::byte> input,
                       std::size_t offset) noexcept {
  std::uint64_t result = 0;
  for (std::uint32_t index = 0; index < 8; ++index)
    result |= std::to_integer<std::uint64_t>(input[offset + index]) <<
              (index * 8U);
  return result;
}

std::uint64_t checksum(std::span<const std::byte> input) noexcept {
  auto result = kFnvOffset;
  for (const auto value : input) {
    result ^= std::to_integer<std::uint8_t>(value);
    result *= kFnvPrime;
  }
  return result;
}

}  // namespace

ProfileMetadataStatusV3 encode_profile_metadata_v3(
    const ProfileMetadataV3& source, bool cancellation_requested,
    EncodedProfileMetadataV3& output) noexcept {
  if (cancellation_requested) return ProfileMetadataStatusV3::Cancelled;
  if (!sim::valid_d4_resident_profile(source.resident_profile))
    return ProfileMetadataStatusV3::InvalidProfile;

  EncodedProfileMetadataV3 candidate{};
  std::copy(kMagic.begin(), kMagic.end(), candidate.begin());
  write_u16(candidate, 4, kProfileMetadataVersionV3);
  write_u16(candidate, 6,
            static_cast<std::uint16_t>(kProfileMetadataEncodedBytesV3));
  write_u32(candidate, 8, kProfileMetadataEndianMarkerV3);
  write_u32(candidate, 12, kProfileMetadataDomainV3);
  write_u64(candidate, 16, source.session_id);
  write_u64(candidate, 24, source.master_seed);
  write_u64(candidate, 32, source.ruleset_generation);
  write_u64(candidate, 40, source.content_compatibility_generation);
  write_u32(candidate, 48, source.tick_pipeline_version);
  candidate[52] = static_cast<std::byte>(source.resident_profile);
  write_u64(candidate, kChecksumOffset,
            checksum(std::span<const std::byte>(candidate).first(kChecksumOffset)));
  output = candidate;
  return ProfileMetadataStatusV3::Ready;
}

ProfileMetadataStatusV3 decode_profile_metadata_v3(
    std::span<const std::byte> encoded, bool cancellation_requested,
    ProfileMetadataV3& output) noexcept {
  if (cancellation_requested) return ProfileMetadataStatusV3::Cancelled;
  if (encoded.size() < kProfileMetadataEncodedBytesV3)
    return ProfileMetadataStatusV3::Truncated;
  if (encoded.size() > kProfileMetadataEncodedBytesV3)
    return ProfileMetadataStatusV3::TrailingBytes;
  if (read_u64(encoded, kChecksumOffset) !=
      checksum(encoded.first(kChecksumOffset)))
    return ProfileMetadataStatusV3::ChecksumMismatch;
  if (!std::equal(kMagic.begin(), kMagic.end(), encoded.begin()))
    return ProfileMetadataStatusV3::WrongMagic;
  if (read_u16(encoded, 4) != kProfileMetadataVersionV3)
    return ProfileMetadataStatusV3::UnsupportedVersion;
  if (read_u16(encoded, 6) != kProfileMetadataEncodedBytesV3)
    return ProfileMetadataStatusV3::InvalidEncodedSize;
  if (read_u32(encoded, 8) != kProfileMetadataEndianMarkerV3)
    return ProfileMetadataStatusV3::IncompatibleEndian;
  if (read_u32(encoded, 12) != kProfileMetadataDomainV3)
    return ProfileMetadataStatusV3::WrongDomain;
  if (encoded[53] != std::byte{0} || encoded[54] != std::byte{0} ||
      encoded[55] != std::byte{0})
    return ProfileMetadataStatusV3::NonCanonicalReserved;

  ProfileMetadataV3 candidate{
      .session_id = read_u64(encoded, 16),
      .master_seed = read_u64(encoded, 24),
      .ruleset_generation = read_u64(encoded, 32),
      .content_compatibility_generation = read_u64(encoded, 40),
      .tick_pipeline_version = read_u32(encoded, 48),
      .resident_profile = static_cast<sim::D4ResidentProfile>(
          std::to_integer<std::uint8_t>(encoded[52])),
  };
  if (!sim::valid_d4_resident_profile(candidate.resident_profile))
    return ProfileMetadataStatusV3::InvalidProfile;
  output = candidate;
  return ProfileMetadataStatusV3::Ready;
}

ProfileMetadataStatusV3 adapt_legacy_configuration_v1_v2(
    const LegacyConfigurationFieldsV1V2& source, bool cancellation_requested,
    ProfileMetadataV3& output) noexcept {
  if (cancellation_requested) return ProfileMetadataStatusV3::Cancelled;
  const ProfileMetadataV3 candidate{
      .session_id = source.session_id,
      .master_seed = source.master_seed,
      .ruleset_generation = source.ruleset_generation,
      .content_compatibility_generation =
          source.content_compatibility_generation,
      .tick_pipeline_version = source.tick_pipeline_version,
      .resident_profile = sim::D4ResidentProfile::LegacyPair,
  };
  output = candidate;
  return ProfileMetadataStatusV3::Ready;
}

}  // namespace latticewake::persistence::profile_metadata
