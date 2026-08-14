#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// LWRCV1LE is a cooker-only authoring transport.  It cannot create actors,
// alter simulation state, or become a content authority.  A future, root-owned
// adapter may consume this copied proposal after separately admitting its rules.
namespace latticewake::content::roster_codex::v1 {

constexpr std::size_t kHeaderBytes = 144U;
constexpr std::size_t kMaximumSemanticJsonBytes = 131072U;
constexpr std::size_t kMaximumLocalizationBytes = 32768U;
constexpr std::size_t kMaximumPayloadBytes = 163840U;
constexpr std::size_t kMaximumInputBytes = kHeaderBytes + kMaximumPayloadBytes;
constexpr std::size_t kMaximumScratchBytes = kMaximumSemanticJsonBytes;
constexpr std::size_t kMaximumRecords = 192U;
constexpr std::size_t kMaximumFields = 2048U;
constexpr std::size_t kMaximumStrings = 4096U;
constexpr std::uint32_t kWorkCeiling = 250000U;

enum class ReadStatusV1 : std::uint8_t {
  Valid = 0U,
  EmptyInput, InputTooLarge, Truncated, BadMagic, UnsupportedVersion,
  InvalidHeader, InvalidLength, DigestMismatch, ScratchTooSmall, InvalidUtf8,
  InvalidJson, NonCanonicalJson, CountMismatch, SemanticInvalid,
  CapacityExceeded, WorkCeilingExceeded, Cancelled,
};

enum class RecordCategoryV1 : std::uint8_t {
  Dimension, Faction, Champion, Echo, EnemyLineage, WorldBoss, Lore,
  TrainingContract, Ability, BossComponent, AccessibleTell,
};

enum class ScalarKindV1 : std::uint8_t { String, Number, Boolean, Null };

struct StringSpanV1 final {
  std::uint32_t offset = 0U;
  std::uint32_t size = 0U;
};

// `owner` names the record whose nested data this describes; it is kNoRecord
// only for direct root-array records.  Fields retain exact decoded scalar spans.
struct FieldV1 final {
  StringSpanV1 key{};
  StringSpanV1 value{};
  ScalarKindV1 kind = ScalarKindV1::String;
};

struct RecordV1 final {
  RecordCategoryV1 category = RecordCategoryV1::Dimension;
  std::uint16_t owner = 0xffffU;
  StringSpanV1 identity{};  // `id`, or decimal D4-D12 dimension identity.
  std::uint16_t first_field = 0U;
  std::uint16_t field_count = 0U;
};

struct ProposalV1 final {
  bool runtime_authority = false;
  std::uint16_t record_count = 0U;
  std::uint16_t field_count = 0U;
  std::uint16_t string_count = 0U;
  std::uint32_t string_bytes = 0U;
  std::array<RecordV1, kMaximumRecords> records{};
  std::array<FieldV1, kMaximumFields> fields{};
  std::array<StringSpanV1, kMaximumStrings> strings{};
};

struct DigestV1 final {
  std::array<std::uint8_t, 32U> bytes{};
  friend constexpr bool operator==(const DigestV1&, const DigestV1&) = default;
};

struct ReceiptV1 final {
  bool runtime_authority = false;
  std::uint16_t format_version = 0U;
  std::uint16_t header_bytes = 0U;
  std::uint32_t input_bytes = 0U;
  std::uint32_t semantic_bytes = 0U;
  std::uint32_t localization_bytes = 0U;
  std::uint32_t work_units = 0U;
  DigestV1 semantic_sha256{};
  DigestV1 localization_sha256{};
  DigestV1 payload_sha256{};
};

struct ReadResultV1 final { ReadStatusV1 status = ReadStatusV1::EmptyInput; std::uint32_t bytes_consumed = 0U; std::uint32_t work_units = 0U; };
using CancellationProbeV1 = bool (*)(void*) noexcept;
struct ReadOptionsV1 final { CancellationProbeV1 cancellation = nullptr; void* cancellation_context = nullptr; };

// On every failure, proposal and receipt are unchanged.  `scratch` is caller
// owned working storage; successful spans point into it and remain immutable as
// long as the caller preserves those bytes.  No allocation, callback, handle,
// threading, or ownership transfer occurs in this boundary.
[[nodiscard]] ReadResultV1 read_roster_codex_v1(
    std::span<const std::byte> input, std::span<std::byte> scratch,
    ProposalV1& proposal, ReceiptV1& receipt, ReadOptionsV1 options = {}) noexcept;

[[nodiscard]] std::string_view string_view(const ProposalV1& proposal,
                                           std::span<const std::byte> scratch,
                                           StringSpanV1 span) noexcept;

}  // namespace latticewake::content::roster_codex::v1
