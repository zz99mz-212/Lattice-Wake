#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d7/v1/d7_campaign_state_v1.hpp"

namespace latticewake::persistence::d7::v1 {

constexpr std::uint32_t kD7PersistenceWireVersionV1 = 1U;
constexpr std::uint32_t kD7PersistenceLittleEndianMarkerV1 = 0x01020304U;
constexpr std::size_t kD7PersistenceWireHeaderBytesV1 = 60U;
constexpr std::size_t kMaximumD7PersistenceWireBytesV1 =
    d6::v1::kMaximumD6PersistenceWireBytes +
    2U * migrations::high_dimensions::kMaximumHighDimensionMigrationBytes +
    64U * 1024U;
constexpr std::size_t kMaximumD7PersistencePayloadBytesV1 =
    kMaximumD7PersistenceWireBytesV1 - kD7PersistenceWireHeaderBytesV1;

struct D7PersistencePackageV1 final {
  std::uint32_t version = kD7PersistenceWireVersionV1;
  std::vector<std::byte> predecessor_d6_wire{};
  sim::progression::d7::v1::D7CampaignPersistenceImageV1 state{};
  migrations::high_dimensions::MigrationResult migration{};
};

enum class D7PersistenceStatusV1 : std::uint8_t {
  Encoded = 0U,
  Decoded,
  UnsupportedVersion,
  Truncated,
  InvalidPayload,
  ChecksumMismatch,
  DigestMismatch,
  LimitExceeded,
  AllocationFailure,
};

[[nodiscard]] std::array<std::byte, 32U> d7_sha256_v1(
    std::span<const std::byte> bytes) noexcept;
[[nodiscard]] D7PersistenceStatusV1 encode_d7_persistence_package_v1(
    const D7PersistencePackageV1& source,
    std::vector<std::byte>& output) noexcept;
[[nodiscard]] D7PersistenceStatusV1 decode_d7_persistence_package_v1(
    std::span<const std::byte> bytes, D7PersistencePackageV1& output) noexcept;
[[nodiscard]] D7PersistenceStatusV1 export_d7_persistence_package_v1(
    const sim::progression::d7::v1::D7CampaignStateV1& source,
    D7PersistencePackageV1& output) noexcept;

}  // namespace latticewake::persistence::d7::v1
