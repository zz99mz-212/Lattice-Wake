#pragma once

#include "sim/checkpoint/canonical_state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace latticewake::persistence::profile_metadata {

constexpr std::uint16_t kProfileMetadataVersionV3 = 3;
constexpr std::size_t kProfileMetadataEncodedBytesV3 = 64;
constexpr std::uint32_t kProfileMetadataEndianMarkerV3 = UINT32_C(0x01020304);
// Little-endian wire bytes are ASCII "CFG3".
constexpr std::uint32_t kProfileMetadataDomainV3 = UINT32_C(0x33474643);

enum class ProfileMetadataStatusV3 : std::uint8_t {
  Ready = 0,
  Cancelled,
  InvalidProfile,
  Truncated,
  TrailingBytes,
  ChecksumMismatch,
  WrongMagic,
  UnsupportedVersion,
  InvalidEncodedSize,
  IncompatibleEndian,
  WrongDomain,
  NonCanonicalReserved,
};

// These are precisely the five fields carried by the historical fixed
// 36-byte configuration record. This is a decoded-field adapter surface, not
// a byte decoder: v1/v2 bytes remain owned by their original artifact codecs.
struct LegacyConfigurationFieldsV1V2 final {
  std::uint64_t session_id = 0;
  std::uint64_t master_seed = 0;
  std::uint64_t ruleset_generation = 0;
  std::uint64_t content_compatibility_generation = 0;
  std::uint32_t tick_pipeline_version = 0;

  friend constexpr bool operator==(const LegacyConfigurationFieldsV1V2&,
                                   const LegacyConfigurationFieldsV1V2&) = default;
};

struct ProfileMetadataV3 final {
  std::uint64_t session_id = 0;
  std::uint64_t master_seed = 0;
  std::uint64_t ruleset_generation = 0;
  std::uint64_t content_compatibility_generation = 0;
  std::uint32_t tick_pipeline_version = 0;
  sim::D4ResidentProfile resident_profile = sim::D4ResidentProfile::LegacyPair;

  friend constexpr bool operator==(const ProfileMetadataV3&,
                                   const ProfileMetadataV3&) = default;
};

using EncodedProfileMetadataV3 =
    std::array<std::byte, kProfileMetadataEncodedBytesV3>;

// Every operation is copy-commit: cancellation or rejection leaves output
// byte-for-byte unchanged. The checksum detects accidental corruption only;
// it is not authentication or an anti-tamper claim.
[[nodiscard]] ProfileMetadataStatusV3 encode_profile_metadata_v3(
    const ProfileMetadataV3& source, bool cancellation_requested,
    EncodedProfileMetadataV3& output) noexcept;

[[nodiscard]] ProfileMetadataStatusV3 decode_profile_metadata_v3(
    std::span<const std::byte> encoded, bool cancellation_requested,
    ProfileMetadataV3& output) noexcept;

// Historical v1/v2 decoders first decode their fixed 36-byte records using
// their frozen codecs, then pass those fields here. The only permitted profile
// interpretation is the historical LegacyPair default.
[[nodiscard]] ProfileMetadataStatusV3 adapt_legacy_configuration_v1_v2(
    const LegacyConfigurationFieldsV1V2& source, bool cancellation_requested,
    ProfileMetadataV3& output) noexcept;

static_assert(std::is_standard_layout_v<ProfileMetadataV3> &&
              std::is_trivially_copyable_v<ProfileMetadataV3>);
static_assert(std::is_standard_layout_v<LegacyConfigurationFieldsV1V2> &&
              std::is_trivially_copyable_v<LegacyConfigurationFieldsV1V2>);

}  // namespace latticewake::persistence::profile_metadata
