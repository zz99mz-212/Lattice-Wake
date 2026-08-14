#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// This is a bounded reader for the review-only UTF-8 JSON emitted by
// enemy-champion-codex-v1-cooker.mjs.  JSON has no multibyte binary integers,
// so little-endian validation is deliberately inapplicable here; a future
// binary continuation must define and validate its own explicit LE envelope.
// This reader deliberately has no simulation,
// save, model-training, asset, callback, allocator, or publication authority.
// A successful proposal is a copied one-page view suitable only for a future
// root-owned presentation/tooling admission seam.
namespace latticewake::content::enemy_codex::v1 {

constexpr std::size_t kMaximumInputBytes = 96U * 1024U;
constexpr std::size_t kMaximumScratchBytes = 80U * 1024U;
constexpr std::size_t kMaximumStrings = 4096U;
constexpr std::size_t kMaximumRecords = 512U;
constexpr std::size_t kMaximumFields = 4096U;
constexpr std::uint32_t kWorkCeiling = 300000U;

enum class ReadStatusV1 : std::uint8_t {
  Valid = 0U,
  EmptyInput,
  InputTooLarge,
  ScratchTooSmall,
  InvalidUtf8,
  InvalidJson,
  NonCanonicalJson,
  DigestRequired,
  DigestMismatch,
  CapacityExceeded,
  WorkCeilingExceeded,
  Cancelled,
  SchemaMismatch,
  CountMismatch,
  InvalidReference,
  InvalidBudget,
  TrailingData,
};

enum class RecordCategoryV1 : std::uint8_t {
  Faction,
  AccessibleTell,
  Champion,
  EchoType,
  Boss,
  KitAction,
  BossComponent,
  BossPhase,
  ObservationProhibition,
  Counterplay,
  NarrativeEvidence,
};

struct DigestV1 final {
  std::array<std::uint8_t, 32U> bytes{};
  friend constexpr bool operator==(const DigestV1&, const DigestV1&) = default;
};

struct StringSpanV1 final {
  std::uint32_t offset = 0U;
  std::uint32_t size = 0U;
};

// `owner` is a ProposalV1 record index, or kNoRecord for a root declaration.
// Both `identity` and `reference` are copied string indices; there are no
// borrowed pointers into JSON input.
struct RecordV1 final {
  RecordCategoryV1 category = RecordCategoryV1::Faction;
  std::uint16_t owner = 0xffffU;
  std::uint16_t identity = 0xffffU;
  std::uint16_t reference = 0xffffU;
};

struct FieldV1 final {
  std::uint16_t owner = 0xffffU;
  std::uint16_t key = 0xffffU;
  std::uint16_t value = 0xffffU;
};

struct ProposalV1 final {
  // Stays false by construction.  This is not a gameplay/catalog authority.
  bool runtime_authority = false;
  bool proposal_only = true;
  bool continuation_required_for_more_content = true;
  std::uint16_t string_count = 0U;
  std::uint16_t record_count = 0U;
  std::uint16_t field_count = 0U;
  std::uint32_t string_bytes = 0U;
  std::array<StringSpanV1, kMaximumStrings> strings{};
  std::array<RecordV1, kMaximumRecords> records{};
  std::array<FieldV1, kMaximumFields> fields{};
};

struct ReceiptV1 final {
  bool runtime_authority = false;
  bool proposal_only = true;
  bool continuation_required_for_more_content = true;
  std::uint16_t format_version = 1U;
  std::uint16_t champion_count = 0U;
  std::uint16_t echo_type_count = 0U;
  std::uint16_t boss_count = 0U;
  std::uint16_t faction_count = 0U;
  std::uint16_t tell_count = 0U;
  std::uint32_t input_bytes = 0U;
  std::uint32_t work_units = 0U;
  DigestV1 cooked_sha256{};
};

struct ReadResultV1 final {
  ReadStatusV1 status = ReadStatusV1::EmptyInput;
  std::uint32_t bytes_consumed = 0U;
  std::uint32_t work_units = 0U;
};

using CancellationProbeV1 = bool (*)(void* context) noexcept;

struct ReadOptionsV1 final {
  // The cooked digest from the separately produced Node receipt is mandatory.
  // Merely parsing valid JSON never admits altered review content.
  const DigestV1* expected_cooked_sha256 = nullptr;
  CancellationProbeV1 cancellation = nullptr;
  void* cancellation_context = nullptr;
};

// On any failure `proposal` and `receipt` are unchanged.  `scratch` is
// caller-owned and is transient working/copy storage; successful spans remain
// valid only while the caller keeps it unchanged.  Page capacities are a
// bounded transport working set, not a gameplay or universe content cap.
[[nodiscard]] ReadResultV1 read_enemy_champion_codex_v1(
    std::span<const std::byte> cooked_json, std::span<std::byte> scratch,
    ProposalV1& proposal, ReceiptV1& receipt, ReadOptionsV1 options = {}) noexcept;

[[nodiscard]] std::string_view string_view(const ProposalV1& proposal,
                                           std::span<const std::byte> scratch,
                                           std::uint16_t string_index) noexcept;

}  // namespace latticewake::content::enemy_codex::v1
