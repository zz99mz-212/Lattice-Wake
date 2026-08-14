#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "universe/coordinate.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"

namespace latticewake::persistence::migrations::high_dimensions {

// SAV-004 is a private, versioned cold-migration boundary for D5 -> D12.
// It owns no live Simulation state and exports no C ABI.  A future live loader
// must independently select the exact HighDimensionPolicy/Admission before it
// admits a decoded successor to the canonical simulation core.
constexpr std::uint16_t kHighDimensionMigrationFormatVersion = 1U;
constexpr std::uint32_t kHighDimensionMigrationLittleEndianMarker = 0x01020304U;
constexpr std::uint32_t kHighDimensionMigrationToolVersion = 1U;
constexpr std::size_t kMaximumHighDimensionMigrationBytes = 3U * 1024U * 1024U;
constexpr std::size_t kMaximumHighDimensionMigrationRecords = 4096U;

struct ContractHeads final {
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;

  friend constexpr bool operator==(const ContractHeads&, const ContractHeads&) = default;
};

struct SessionContract final {
  std::uint16_t format_version = kHighDimensionMigrationFormatVersion;
  universe::AxisSchema coordinate_schema{};
  ContractHeads heads{};

  friend constexpr bool operator==(const SessionContract&, const SessionContract&) = default;
};

// Every field is an opaque, pre-existing canonical identity or quantity.  The
// transformer does not interpret gameplay state, lore, climate, resources, or
// causality; it carries them byte-for-byte while adding exactly one spatial
// axis.  Stable (kind, identity) order makes the codec deterministic.
enum class SessionRecordKind : std::uint8_t {
  Actor = 1,
  TopologyReference = 2,
  CombatState = 3,
  Inventory = 4,
  Resource = 5,
  CausalEvent = 6,
  LorePin = 7,
  ClimatePin = 8,
};

struct SessionRecord final {
  SessionRecordKind kind = SessionRecordKind::Actor;
  std::uint64_t identity = 0;
  std::array<std::int64_t, universe::kAxisCapacity> axes{};
  universe::Coordinate::EdgeProgress edge_progress{};
  std::uint64_t state_identity = 0;
  std::uint64_t reference_identity = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t resource_quantity = 0;
  std::uint64_t lore_pin = 0;
  std::uint64_t climate_pin = 0;

  friend constexpr bool operator==(const SessionRecord&, const SessionRecord&) = default;
};

// Non-zero only for a document emitted by this module.  D5 source images may
// have a zero receipt because their D4 -> D5 migration uses SAV-003; D6-D12
// sources must carry their immediately preceding SAV-004 receipt.
struct MigrationReceipt final {
  std::uint32_t tool_version = 0;
  std::uint32_t policy_version = 0;
  std::uint8_t predecessor_dimension = 0;
  std::uint8_t successor_dimension = 0;
  std::uint64_t predecessor_schema_digest = 0;
  std::uint64_t successor_schema_digest = 0;
  ContractHeads predecessor_heads{};
  ContractHeads successor_heads{};
  std::uint64_t policy_digest = 0;
  std::uint64_t policy_evidence_head = 0;
  std::uint64_t source_digest = 0;
  std::uint64_t destination_digest = 0;

  friend constexpr bool operator==(const MigrationReceipt&, const MigrationReceipt&) = default;
};

struct SessionDocument final {
  SessionContract contract{};
  std::vector<SessionRecord> records{};
  MigrationReceipt receipt{};
};

struct MigrationRequest final {
  // Exact source identity selected by the caller's save/replay authority.
  // The policy is borrowed for this call only and is never retained.
  SessionContract expected_source{};
  const universe::progression::high_dimensions::HighDimensionPolicy* policy = nullptr;
  const universe::progression::high_dimensions::HighDimensionAdmission* admission = nullptr;
  bool cancelled = false;
};

enum class MigrationError : std::uint8_t {
  None = 0,
  Cancelled,
  Truncated,
  WrongMagic,
  UnsupportedVersion,
  IncompatibleEndian,
  CorruptChecksum,
  LimitExceeded,
  Overflow,
  InvalidContract,
  InvalidCoordinateSchema,
  DirtyUnusedAxis,
  InvalidCoordinate,
  UnknownRecordKind,
  DuplicateIdentity,
  UnstableRecordOrder,
  StaleSourceContract,
  UnsupportedTransition,
  BackwardOrSkippedDimension,
  InvalidPolicyAdmission,
  InvalidPolicyPair,
  InvalidReceipt,
  WrongAddedAxis,
  AllocationFailure,
};

struct MigrationResult final {
  // Both vectors are published together only after all cold checks and
  // allocations succeed.  They are capped by kMaximumHighDimensionMigrationBytes.
  std::vector<std::byte> original_bytes{};
  std::vector<std::byte> successor_bytes{};
  MigrationReceipt receipt{};
};

[[nodiscard]] MigrationError encode_document(const SessionDocument& document,
                                              std::vector<std::byte>& encoded);
[[nodiscard]] MigrationError decode_document(std::span<const std::byte> encoded,
                                              SessionDocument& decoded);
// Covers every semantic byte except the wire checksum and the self-referential
// receipt destination digest, which is treated as zero.
[[nodiscard]] std::uint64_t document_digest(std::span<const std::byte> bytes) noexcept;

// Structural decode alone has no live authority.  This validates a cold
// successor against the exact admitted policy that produced it.
[[nodiscard]] MigrationError validate_document_against_policy(
    const SessionDocument& document,
    const universe::progression::high_dimensions::HighDimensionPolicy& policy,
    const universe::progression::high_dimensions::HighDimensionAdmission& admission) noexcept;

// Pure, deterministic D -> D+1 migration for D5 -> D12 policy admissions.
// Source, request policy, and result have no retained cross-call state.
[[nodiscard]] MigrationError migrate_one_dimension(
    std::span<const std::byte> source_bytes, const MigrationRequest& request,
    MigrationResult& result);

}  // namespace latticewake::persistence::migrations::high_dimensions
