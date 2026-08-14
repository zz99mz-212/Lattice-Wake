#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "universe/coordinate.hpp"
#include "universe/progression/mandatory_axis_policy.hpp"

namespace latticewake::persistence::migrations {

// SAV-003 format v3 is deliberately a bounded, typed canonical-record model.
// It is a migration-tool contract, not a live Simulation checkpoint and not a
// public ABI.  A production loader must validate its own universe/topology/law
// authorities before admitting the returned successor bytes.
constexpr std::uint16_t kMigrationSaveFormatVersion = 3U;
constexpr std::uint32_t kMigrationLittleEndianMarker = 0x01020304U;
constexpr std::uint32_t kD4ToD5ToolVersion = 1U;
constexpr std::size_t kMaximumMigrationSourceBytes = 3U * 1024U * 1024U;
constexpr std::size_t kMaximumMigrationOutputBytes = 3U * 1024U * 1024U;
constexpr std::size_t kMaximumMigrationRecords = 4096U;

// Heads are opaque compatibility identities owned by the universe, topology,
// law, and content authorities.  This transformer compares and transports
// them, but never resolves or advances them.
struct ContractHeads {
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;

  friend constexpr bool operator==(const ContractHeads&, const ContractHeads&) = default;
};

struct SaveContract {
  std::uint16_t format_version = kMigrationSaveFormatVersion;
  universe::AxisSchema coordinate_schema{};
  ContractHeads heads{};

  friend constexpr bool operator==(const SaveContract&, const SaveContract&) = default;
};

// These are the only admissible opaque record classes in v1.  Every record
// retains its identity, coordinate, reference, state, causal, and resource
// fields byte-for-byte except for the declared successor coordinate context
// and injected x5 coordinate.
enum class RecordKind : std::uint8_t {
  Entity = 1,
  TopologyReference = 2,
  Inventory = 3,
  Cooldown = 4,
  Wound = 5,
  CausalEvent = 6,
  Resource = 7,
};

struct CanonicalRecord {
  RecordKind kind = RecordKind::Entity;
  std::uint64_t identity = 0;
  std::array<std::int64_t, universe::kAxisCapacity> axes{};
  universe::Coordinate::EdgeProgress edge_progress{};
  std::uint64_t state_identity = 0;
  std::uint64_t reference_identity = 0;
  std::uint64_t causal_head = 0;
  std::uint64_t resource_quantity = 0;

  friend constexpr bool operator==(const CanonicalRecord&, const CanonicalRecord&) = default;
};

struct MigrationReceipt {
  std::uint32_t tool_version = 0;
  std::uint32_t policy_version = 0;
  std::uint64_t policy_id = 0;
  std::uint64_t decision_id = 0;
  // The complete DIM-005 certificate identity is durable migration identity.
  // Cold decoding is structural only: a live loader must supply the packaged
  // policy and admission to validate_d5_document_against_policy before use.
  std::uint64_t mandatory_axis_policy_digest = 0;
  std::uint64_t mandatory_axis_evidence_head = 0;
  std::uint64_t source_digest = 0;
  std::uint64_t destination_digest = 0;

  friend constexpr bool operator==(const MigrationReceipt&, const MigrationReceipt&) = default;
};

struct SaveDocument {
  SaveContract contract{};
  std::vector<CanonicalRecord> records{};
  // D4 source documents have an all-zero receipt.  A successor D5 document
  // carries the exact successful transform receipt.
  MigrationReceipt receipt{};
};

// The manifest policy is supplied by the declared successor universe/content
// authorities.  This module only accepts the explicit injective policy below;
// a lossy or semantic policy is never silently applied.
struct D4ToD5Policy {
  std::uint32_t policy_version = 1U;
  std::uint64_t policy_id = 0;
  std::uint64_t decision_id = 0;
  SaveContract destination{};
  std::int64_t x5_spawn_coordinate = 0;
  // Borrowed, immutable DIM-005 material. Both pointers must remain valid for
  // migrate_d4_to_d5; neither object is retained after it returns. Their full
  // canonical equality is verified before this transformer accepts a request.
  const universe::progression::MandatoryAxisPolicy* mandatory_axis_policy = nullptr;
  const universe::progression::MandatoryAxisAdmission* mandatory_axis_admission = nullptr;
  bool semantic_reinterpretation = false;
  bool lossy = false;
  bool player_confirmed = false;
};

struct MigrationRequest {
  SaveContract expected_source{};
  D4ToD5Policy policy{};
};

enum class MigrationError : std::uint8_t {
  None = 0,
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
  StaleSourceHead,
  UnsupportedTransition,
  AlreadyMigrated,
  BackwardOrSkippedDimension,
  NonInjectivePolicy,
  ConsentRequired,
  LossyMigrationUnsupported,
  InvalidMandatoryAxisProof,
  AllocationFailure,
};

struct MigrationResult {
  // Exact immutable source bytes retained for rollback.  It is copied only
  // after all validation succeeds; a failure leaves the caller's result
  // untouched.  Both result vectors are capped at 3 MiB, leaving bounded
  // decoder records and construction scratch below the 8 MiB task budget.
  std::vector<std::byte> original_bytes{};
  std::vector<std::byte> successor_bytes{};
  MigrationReceipt receipt{};
};

// Canonical little-endian codec for fixtures, tools, and cold-load checks.
// It rejects documents that could not have been emitted by the migration
// boundary; it accepts no JSON, arbitrary chunks, or executable payloads.
[[nodiscard]] MigrationError encode_document(const SaveDocument& source,
                                              std::vector<std::byte>& encoded);
[[nodiscard]] MigrationError decode_document(std::span<const std::byte> encoded,
                                              SaveDocument& decoded);
// Computes the full semantic-document digest: every header and record byte is
// included, except the integrity trailer and the self-referential destination
// digest receipt field (treated as zero).  This makes before/after receipts
// reproducible without weakening the trailer corruption check.
[[nodiscard]] std::uint64_t document_digest(std::span<const std::byte> bytes) noexcept;

// Cold decode deliberately verifies wire integrity and receipt structure, but
// cannot resolve a packaged universe/content authority by itself. A live D5
// admission must call this with the immutable policy and admission selected by
// that authority. It checks full DIM-005 canonical equality, successor schema,
// every destination head, and the persisted policy digest/evidence head.
[[nodiscard]] MigrationError validate_d5_document_against_policy(
    const SaveDocument& document,
    const universe::progression::MandatoryAxisPolicy& mandatory_axis_policy,
    const universe::progression::MandatoryAxisAdmission& mandatory_axis_admission) noexcept;

// Pure D4 -> D5 transform.  source_bytes are read-only and remain valid after
// return.  A D5 source fails closed with AlreadyMigrated so retry handling is
// explicit and cannot create a second successor.
[[nodiscard]] MigrationError migrate_d4_to_d5(
    std::span<const std::byte> source_bytes, const MigrationRequest& request,
    MigrationResult& result);

}  // namespace latticewake::persistence::migrations
