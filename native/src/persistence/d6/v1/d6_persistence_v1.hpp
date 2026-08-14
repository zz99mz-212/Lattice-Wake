#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <span>
#include <vector>

#include "persistence/artifact.hpp"
#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"
#include "sim/tick/simulation.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_D6_PERSISTENCE_VISIBILITY __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_D6_PERSISTENCE_VISIBILITY
#endif

namespace latticewake::persistence::d6::v1 {

// D6-PERSIST-001 is an explicit little-endian, pageable payload contract.
// It is intentionally not appended to the older D4/D5 artifact codecs. The
// bytes are evidence only: no persistence entry point admits them. Native
// product trust owns cold admission and independently derives SAV-004 plus a
// one-shot verifier token before its private Simulation import. An enclosing
// artifact writer may split these bytes into bounded pages without changing
// this image.
constexpr std::uint32_t kD6PersistenceWireVersion = 1U;
constexpr std::uint32_t kD6PersistenceLittleEndianMarker = 0x01020304U;
constexpr std::size_t kD6PersistenceWireHeaderBytes = 60U;
constexpr std::size_t kMaximumD6PersistenceMigrationBytes =
    migrations::high_dimensions::kMaximumHighDimensionMigrationBytes;
// This bound applies to the complete stored LWD6 byte stream, including its
// fixed header. Payload admission must therefore reserve these 60 bytes.
constexpr std::size_t kMaximumD6PersistenceWireBytes =
    kMaximumArtifactHeaderBytes + kMaximumArtifactPayloadBytes +
    2U * kMaximumD6PersistenceMigrationBytes + 64U * 1024U;
constexpr std::size_t kMaximumD6PersistencePayloadBytes =
    kMaximumD6PersistenceWireBytes - kD6PersistenceWireHeaderBytes;

struct D6PersistencePackageV1 final {
  std::uint32_t version = kD6PersistenceWireVersion;
  // Exact D5 resumable-save bytes, including its immutable D4 anchor. This
  // opaque sub-artifact is decoded and semantically re-admitted before its
  // campaign image is supplied to D6; callers cannot splice a D6 successor
  // onto an out-of-band predecessor.
  std::vector<std::byte> predecessor_save{};
  sim::progression::d6::v1::D6CampaignPersistenceImage state{};
  // Exact SAV-004 source/successor documents. These are retained only as
  // bytes, never as decoded mutable Simulation authority.
  migrations::high_dimensions::MigrationResult migration{};
};

enum class D6PersistenceStatusV1 : std::uint8_t {
  Encoded = 0U,
  Decoded,
  Imported,
  Cancelled,
  UnsupportedVersion,
  Truncated,
  InvalidPayload,
  ChecksumMismatch,
  DigestMismatch,
  LimitExceeded,
  MigrationRejected,
  StateRejected,
  AllocationFailure,
};

// Public because SHA-256 is an open content-identity algorithm, not an
// admission secret.  This permits independent fixtures to re-sign hostile
// transport bytes and prove that semantic validation—not a stale checksum—
// rejects them.
[[nodiscard]] LATTICEWAKE_D6_PERSISTENCE_VISIBILITY std::array<std::byte, 32U>
compute_d6_persistence_payload_sha256_v1(
    std::span<const std::byte> payload) noexcept;

[[nodiscard]] LATTICEWAKE_D6_PERSISTENCE_VISIBILITY D6PersistenceStatusV1 encode_d6_persistence_package_v1(
    const D6PersistencePackageV1& source, std::vector<std::byte>& encoded) noexcept;
[[nodiscard]] LATTICEWAKE_D6_PERSISTENCE_VISIBILITY D6PersistenceStatusV1 decode_d6_persistence_package_v1(
    std::span<const std::byte> encoded, D6PersistencePackageV1& decoded) noexcept;

// Constructs a package only from the immutable material frozen by a live D5
// -> D6 publication.  This is the only convenience exporter: callers cannot
// accidentally splice a post-cutover D6 image onto a separately assembled D5
// root or SAV-004 payload.  `output` changes only on complete success.
[[nodiscard]] LATTICEWAKE_D6_PERSISTENCE_VISIBILITY D6PersistenceStatusV1 export_d6_persistence_package_v1(
    const sim::Simulation& source, D6PersistencePackageV1& output) noexcept;

}  // namespace latticewake::persistence::d6::v1

#undef LATTICEWAKE_D6_PERSISTENCE_VISIBILITY
