#include "persistence/profile_metadata/profile_metadata_codec_v3.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <span>

namespace metadata = latticewake::persistence::profile_metadata;
namespace sim = latticewake::sim;

namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kGoldenRecordDigest = UINT64_C(0xbf0dcb247cf4aaff);

constexpr metadata::EncodedProfileMetadataV3 kGoldenMixedSevenBytes{
    std::byte{0x4c}, std::byte{0x57}, std::byte{0x50}, std::byte{0x4d},
    std::byte{0x03}, std::byte{0x00}, std::byte{0x40}, std::byte{0x00},
    std::byte{0x04}, std::byte{0x03}, std::byte{0x02}, std::byte{0x01},
    std::byte{0x43}, std::byte{0x46}, std::byte{0x47}, std::byte{0x33},
    std::byte{0x08}, std::byte{0x07}, std::byte{0x06}, std::byte{0x05},
    std::byte{0x04}, std::byte{0x03}, std::byte{0x02}, std::byte{0x01},
    std::byte{0x18}, std::byte{0x17}, std::byte{0x16}, std::byte{0x15},
    std::byte{0x14}, std::byte{0x13}, std::byte{0x12}, std::byte{0x11},
    std::byte{0x28}, std::byte{0x27}, std::byte{0x26}, std::byte{0x25},
    std::byte{0x24}, std::byte{0x23}, std::byte{0x22}, std::byte{0x21},
    std::byte{0x38}, std::byte{0x37}, std::byte{0x36}, std::byte{0x35},
    std::byte{0x34}, std::byte{0x33}, std::byte{0x32}, std::byte{0x31},
    std::byte{0x44}, std::byte{0x43}, std::byte{0x42}, std::byte{0x41},
    std::byte{0x02}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
    std::byte{0xc9}, std::byte{0x8e}, std::byte{0xd4}, std::byte{0x23},
    std::byte{0x9e}, std::byte{0xd4}, std::byte{0xe1}, std::byte{0xf5},
};

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

std::uint64_t independent_test_digest(std::span<const std::byte> bytes) {
  std::uint64_t digest = kFnvOffset;
  for (const auto value : bytes) {
    digest = (digest ^ std::to_integer<std::uint8_t>(value)) * kFnvPrime;
  }
  return digest;
}

void write_test_u64(metadata::EncodedProfileMetadataV3& bytes,
                    std::size_t offset, std::uint64_t value) {
  for (std::size_t index = 0; index < 8; ++index) {
    bytes[offset + index] =
        static_cast<std::byte>(value >> static_cast<unsigned>(index * 8U));
  }
}

void repair_test_checksum(metadata::EncodedProfileMetadataV3& bytes) {
  write_test_u64(bytes, 56,
                 independent_test_digest(std::span<const std::byte>(bytes).first(56)));
}

metadata::ProfileMetadataV3 golden_value() {
  return {
      .session_id = UINT64_C(0x0102030405060708),
      .master_seed = UINT64_C(0x1112131415161718),
      .ruleset_generation = UINT64_C(0x2122232425262728),
      .content_compatibility_generation = UINT64_C(0x3132333435363738),
      .tick_pipeline_version = UINT32_C(0x41424344),
      .resident_profile = sim::D4ResidentProfile::MixedSeven,
  };
}

metadata::ProfileMetadataV3 sentinel_value() {
  return {.session_id = 91,
          .master_seed = 92,
          .ruleset_generation = 93,
          .content_compatibility_generation = 94,
          .tick_pipeline_version = 95,
          .resident_profile = sim::D4ResidentProfile::LegacyPair};
}

void test_frozen_golden_vector_and_digest() {
  static_assert(metadata::kProfileMetadataEncodedBytesV3 == 64);
  static_assert(kGoldenMixedSevenBytes.size() == 64);
  expect(independent_test_digest(kGoldenMixedSevenBytes) == kGoldenRecordDigest,
         "literal golden record has its frozen full-record digest");

  metadata::EncodedProfileMetadataV3 encoded{};
  expect(metadata::encode_profile_metadata_v3(golden_value(), false, encoded) ==
             metadata::ProfileMetadataStatusV3::Ready &&
             encoded == kGoldenMixedSevenBytes,
         "production encoding matches the literal byte-order/version/domain/checksum vector");
  auto decoded = sentinel_value();
  expect(metadata::decode_profile_metadata_v3(kGoldenMixedSevenBytes, false,
                                               decoded) ==
             metadata::ProfileMetadataStatusV3::Ready &&
             decoded == golden_value(),
         "literal MixedSeven golden vector decodes exactly");
}

void test_both_profiles_and_legacy_adapter() {
  for (const auto profile : {sim::D4ResidentProfile::LegacyPair,
                             sim::D4ResidentProfile::MixedSeven}) {
    auto source = golden_value();
    source.resident_profile = profile;
    metadata::EncodedProfileMetadataV3 encoded{};
    metadata::ProfileMetadataV3 decoded{};
    expect(metadata::encode_profile_metadata_v3(source, false, encoded) ==
               metadata::ProfileMetadataStatusV3::Ready &&
               metadata::decode_profile_metadata_v3(encoded, false, decoded) ==
                   metadata::ProfileMetadataStatusV3::Ready &&
               decoded == source,
           "both validated resident profiles round-trip without changing legacy fields");
  }

  const metadata::LegacyConfigurationFieldsV1V2 legacy{
      .session_id = 1,
      .master_seed = 2,
      .ruleset_generation = 3,
      .content_compatibility_generation = 4,
      .tick_pipeline_version = 5,
  };
  metadata::ProfileMetadataV3 adapted{};
  expect(metadata::adapt_legacy_configuration_v1_v2(legacy, false, adapted) ==
             metadata::ProfileMetadataStatusV3::Ready &&
             adapted.session_id == legacy.session_id &&
             adapted.master_seed == legacy.master_seed &&
             adapted.ruleset_generation == legacy.ruleset_generation &&
             adapted.content_compatibility_generation ==
                 legacy.content_compatibility_generation &&
             adapted.tick_pipeline_version == legacy.tick_pipeline_version &&
             adapted.resident_profile == sim::D4ResidentProfile::LegacyPair,
         "decoded v1/v2 fields adapt only to implicit LegacyPair");

  auto old_bytes = std::span<const std::byte>(kGoldenMixedSevenBytes).first(36);
  auto unchanged = sentinel_value();
  const auto before = unchanged;
  expect(metadata::decode_profile_metadata_v3(old_bytes, false, unchanged) ==
             metadata::ProfileMetadataStatusV3::Truncated &&
             unchanged == before,
         "v3 never reinterprets a historical 36-byte configuration record");
}

void test_invalid_profile_values_fail_atomically() {
  metadata::EncodedProfileMetadataV3 output{};
  output.fill(std::byte{0xa5});
  const auto output_before = output;
  for (const auto invalid : {std::uint8_t{0}, std::uint8_t{3},
                             std::uint8_t{255}}) {
    auto source = golden_value();
    source.resident_profile = static_cast<sim::D4ResidentProfile>(invalid);
    expect(metadata::encode_profile_metadata_v3(source, false, output) ==
               metadata::ProfileMetadataStatusV3::InvalidProfile &&
               output == output_before,
           "invalid profile cannot publish encoded bytes");

    auto encoded = kGoldenMixedSevenBytes;
    encoded[52] = static_cast<std::byte>(invalid);
    repair_test_checksum(encoded);
    auto decoded = sentinel_value();
    const auto decoded_before = decoded;
    expect(metadata::decode_profile_metadata_v3(encoded, false, decoded) ==
               metadata::ProfileMetadataStatusV3::InvalidProfile &&
               decoded == decoded_before,
           "checksum-consistent invalid profile cannot publish decoded metadata");
  }
}

void test_length_tamper_and_structure_rejections() {
  auto decoded = sentinel_value();
  const auto before = decoded;
  expect(metadata::decode_profile_metadata_v3(
             std::span<const std::byte>(kGoldenMixedSevenBytes).first(63), false,
             decoded) == metadata::ProfileMetadataStatusV3::Truncated &&
             decoded == before,
         "truncated record rejects atomically");
  std::array<std::byte, 65> trailing{};
  std::copy(kGoldenMixedSevenBytes.begin(), kGoldenMixedSevenBytes.end(),
            trailing.begin());
  expect(metadata::decode_profile_metadata_v3(trailing, false, decoded) ==
             metadata::ProfileMetadataStatusV3::TrailingBytes &&
             decoded == before,
         "trailing byte rejects rather than becoming a second interpretation");

  auto tampered = kGoldenMixedSevenBytes;
  tampered[20] ^= std::byte{1};
  expect(metadata::decode_profile_metadata_v3(tampered, false, decoded) ==
             metadata::ProfileMetadataStatusV3::ChecksumMismatch &&
             decoded == before,
         "one-byte field tampering fails checksum before publication");

  struct StructuralCase final {
    std::size_t offset;
    std::byte value;
    metadata::ProfileMetadataStatusV3 expected;
  };
  constexpr std::array cases{
      StructuralCase{0, std::byte{'X'}, metadata::ProfileMetadataStatusV3::WrongMagic},
      StructuralCase{4, std::byte{4},
                     metadata::ProfileMetadataStatusV3::UnsupportedVersion},
      StructuralCase{6, std::byte{63},
                     metadata::ProfileMetadataStatusV3::InvalidEncodedSize},
      StructuralCase{8, std::byte{5},
                     metadata::ProfileMetadataStatusV3::IncompatibleEndian},
      StructuralCase{12, std::byte{'X'}, metadata::ProfileMetadataStatusV3::WrongDomain},
      StructuralCase{53, std::byte{1},
                     metadata::ProfileMetadataStatusV3::NonCanonicalReserved},
  };
  for (const auto& item : cases) {
    auto encoded = kGoldenMixedSevenBytes;
    encoded[item.offset] = item.value;
    repair_test_checksum(encoded);
    expect(metadata::decode_profile_metadata_v3(encoded, false, decoded) ==
               item.expected &&
               decoded == before,
           "checksum-consistent structural noncanonical value fails atomically");
  }
}

void test_cancellation_is_copy_commit() {
  metadata::EncodedProfileMetadataV3 encoded{};
  encoded.fill(std::byte{0x5a});
  const auto encoded_before = encoded;
  expect(metadata::encode_profile_metadata_v3(golden_value(), true, encoded) ==
             metadata::ProfileMetadataStatusV3::Cancelled &&
             encoded == encoded_before,
         "encode cancellation leaves fixed output unchanged");

  auto decoded = sentinel_value();
  const auto decoded_before = decoded;
  expect(metadata::decode_profile_metadata_v3(kGoldenMixedSevenBytes, true,
                                               decoded) ==
             metadata::ProfileMetadataStatusV3::Cancelled &&
             decoded == decoded_before,
         "decode cancellation leaves metadata unchanged");
  const metadata::LegacyConfigurationFieldsV1V2 legacy{};
  expect(metadata::adapt_legacy_configuration_v1_v2(legacy, true, decoded) ==
             metadata::ProfileMetadataStatusV3::Cancelled &&
             decoded == decoded_before,
         "legacy adapter cancellation leaves metadata unchanged");
}

}  // namespace

int main() {
  test_frozen_golden_vector_and_digest();
  test_both_profiles_and_legacy_adapter();
  test_invalid_profile_values_fail_atomically();
  test_length_tamper_and_structure_rejections();
  test_cancellation_is_copy_commit();
  return 0;
}
