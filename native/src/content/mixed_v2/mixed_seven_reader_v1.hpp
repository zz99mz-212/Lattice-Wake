#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// MSV2 is an authoring transport envelope, not a runtime catalog or simulation
// authority.  This bounded reader only produces a copied proposal for a future
// root-owned binding seam; it never admits or publishes canonical state.
namespace latticewake::content::mixed_v2 {

constexpr std::size_t kMaximumInputBytes = 256U * 1024U;
constexpr std::size_t kHeaderBytes = 120U;
constexpr std::size_t kMaximumPayloadBytes = 64U * 1024U;
constexpr std::size_t kMaximumStrings = 1024U;
constexpr std::size_t kMaximumStringBytes = 32U * 1024U;
constexpr std::size_t kMaximumReferences = 512U;
constexpr std::size_t kMaximumRecords = 64U;
constexpr std::size_t kMaximumFieldsPerRecord = 128U;
constexpr std::size_t kMaximumFields = kMaximumRecords * kMaximumFieldsPerRecord;

enum class ReadStatusV1 : std::uint8_t {
  Valid = 0U,
  EmptyInput,
  InputTooLarge,
  Truncated,
  BadMagic,
  UnsupportedVersion,
  UnsupportedSchema,
  UnsupportedProfileGeneration,
  InvalidLength,
  DigestMismatch,
  CountLimitExceeded,
  ScratchTooSmall,
  InvalidUtf8,
  UnsortedOrDuplicateStrings,
  InvalidStringIndex,
  UnsortedOrDuplicateReferences,
  InvalidRecord,
  InvalidField,
  InvalidRoster,
  InvalidReference,
  TrailingData,
  Cancelled,
};

struct DigestV1 final {
  std::array<std::uint8_t, 32U> bytes{};
  friend constexpr bool operator==(const DigestV1&, const DigestV1&) = default;
};

// Refers to caller-owned scratch by offset, never to the MSV2 input bytes.
struct StringRefV1 final {
  std::uint16_t offset = 0U;
  std::uint16_t size = 0U;
};

struct ReferenceProposalV1 final {
  std::uint16_t from = 0U;
  std::uint16_t kind = 0U;
  std::uint16_t target = 0U;
};

struct FieldProposalV1 final {
  std::uint16_t key = 0U;
  std::uint16_t value = 0U;
};

struct RecordProposalV1 final {
  std::uint16_t category = 0U;
  std::uint16_t id = 0U;
  std::uint16_t first_field = 0U;
  std::uint16_t field_count = 0U;
};

// Fixed-capacity, immutable-after-success binding candidate.  It intentionally
// has no simulation handle, allocator, callback, or mutable runtime authority.
struct BindingProposalV1 final {
  std::uint16_t string_count = 0U;
  std::uint16_t string_bytes = 0U;
  std::uint16_t reference_count = 0U;
  std::uint16_t record_count = 0U;
  std::uint16_t field_count = 0U;
  std::array<StringRefV1, kMaximumStrings> strings{};
  std::array<ReferenceProposalV1, kMaximumReferences> references{};
  std::array<RecordProposalV1, kMaximumRecords> records{};
  std::array<FieldProposalV1, kMaximumFields> fields{};
};

struct ReceiptV1 final {
  // Explicitly false: receipt evidence is not runtime/canonical admission.
  bool runtime_authority = false;
  std::uint16_t format_version = 0U;
  std::uint16_t schema_version = 0U;
  std::uint32_t profile_generation = 0U;
  std::uint32_t input_bytes = 0U;
  std::uint32_t payload_bytes = 0U;
  DigestV1 semantic_catalog_sha256{};
  DigestV1 localization_sha256{};
  DigestV1 transport_sha256{};
};

struct ReadResultV1 final {
  ReadStatusV1 status = ReadStatusV1::EmptyInput;
  std::uint32_t bytes_consumed = 0U;
};

using CancellationProbeV1 = bool (*)(void* context) noexcept;

struct ReadOptionsV1 final {
  CancellationProbeV1 cancellation = nullptr;
  void* cancellation_context = nullptr;
};

// The caller supplies string_scratch so variable UTF-8 storage remains bounded
// and explicit.  On every non-Valid result proposal and receipt retain their
// prior values. Scratch is working memory and may be touched before failure.
[[nodiscard]] ReadResultV1 read_mixed_seven_v1(
    std::span<const std::byte> input, std::span<std::byte> string_scratch,
    BindingProposalV1& proposal, ReceiptV1& receipt,
    ReadOptionsV1 options = {}) noexcept;

[[nodiscard]] std::string_view string_view(const BindingProposalV1& proposal,
                                           std::span<const std::byte> string_scratch,
                                           std::uint16_t index) noexcept;

}  // namespace latticewake::content::mixed_v2
