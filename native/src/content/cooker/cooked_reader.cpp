#include "content/cooker/cooked_reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace latticewake::content::cooker {
namespace {

constexpr std::uint32_t kMagic = 0x3143544cU;
constexpr std::uint16_t kEncodingVersion = 1U;
constexpr auto kKnownSemanticBits =
    static_cast<std::uint32_t>(catalog::Semantic::DeclarativeOnly) |
    static_cast<std::uint32_t>(catalog::Semantic::D4AxesAndPlanes) |
    static_cast<std::uint32_t>(catalog::Semantic::D4Traversal) |
    static_cast<std::uint32_t>(catalog::Semantic::CounterplayAndPreview) |
    static_cast<std::uint32_t>(catalog::Semantic::AllControlSlots) |
    static_cast<std::uint32_t>(catalog::Semantic::AccessibleTell) |
    static_cast<std::uint32_t>(catalog::Semantic::BoundedAiAndFallback) |
    static_cast<std::uint32_t>(catalog::Semantic::WeatherSeasonLinked) |
    static_cast<std::uint32_t>(catalog::Semantic::CausalQuest) |
    static_cast<std::uint32_t>(catalog::Semantic::PerformanceCap) |
    static_cast<std::uint32_t>(catalog::Semantic::LegalIntentBoundary);

class Reader {
 public:
  explicit Reader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}

  [[nodiscard]] bool u8(std::uint8_t& value) noexcept {
    if (remaining() < 1U) return false;
    value = std::to_integer<std::uint8_t>(bytes_[cursor_++]);
    return true;
  }

  [[nodiscard]] bool u16(std::uint16_t& value) noexcept {
    std::uint8_t low = 0;
    std::uint8_t high = 0;
    if (!u8(low) || !u8(high)) return false;
    value = static_cast<std::uint16_t>(low) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(high) << 8U);
    return true;
  }

  [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
    value = 0;
    for (std::uint8_t shift = 0; shift < 32U; shift += 8U) {
      std::uint8_t byte = 0;
      if (!u8(byte)) return false;
      value |= static_cast<std::uint32_t>(byte) << shift;
    }
    return true;
  }

  [[nodiscard]] bool u64(std::uint64_t& value) noexcept {
    value = 0;
    for (std::uint8_t shift = 0; shift < 64U; shift += 8U) {
      std::uint8_t byte = 0;
      if (!u8(byte)) return false;
      value |= static_cast<std::uint64_t>(byte) << shift;
    }
    return true;
  }

  [[nodiscard]] bool text(catalog::FixedText& value) noexcept {
    std::uint8_t size = 0;
    if (!u8(size) || size == 0U || size > catalog::kMaximumIdBytes || remaining() < size) return false;
    catalog::FixedText candidate{};
    candidate.size = size;
    for (std::size_t index = 0; index < size; ++index) {
      candidate.bytes[index] = static_cast<char>(std::to_integer<std::uint8_t>(bytes_[cursor_++]));
    }
    value = candidate;
    return true;
  }

  [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - cursor_; }

 private:
  std::span<const std::byte> bytes_;
  std::size_t cursor_ = 0;
};

constexpr bool known_category(catalog::EntryCategory category) noexcept {
  return category < catalog::EntryCategory::Count;
}

ReadResult failure(ReadStatus status,
                   catalog::AdmissionStatus admission = catalog::AdmissionStatus::InvalidHeader) noexcept {
  return {.status = status, .admission_status = admission, .canonical_digest = 0};
}

}  // namespace

ReadResult read_ltc1(std::span<const std::byte> bytes, std::uint64_t expected_canonical_digest,
                     catalog::CookedCatalog& cooked, catalog::Catalog& admitted) noexcept {
  if (bytes.empty()) return failure(ReadStatus::EmptyInput);
  if (bytes.size() > catalog::kMaximumCanonicalBytes) return failure(ReadStatus::InputTooLarge);

  Reader reader(bytes);
  catalog::CookedCatalog candidate{};
  std::uint32_t magic = 0;
  if (!reader.u32(magic)) return failure(ReadStatus::Truncated);
  if (magic != kMagic) return failure(ReadStatus::BadMagic);
  if (!reader.u16(candidate.header.schema_generation)) return failure(ReadStatus::Truncated);
  if (candidate.header.schema_generation != kEncodingVersion) {
    return failure(ReadStatus::UnsupportedEncodingVersion);
  }
  if (!reader.u32(candidate.header.content_generation) ||
      !reader.u32(candidate.header.parent_content_generation) ||
      !reader.u64(candidate.header.parent_catalog_digest) ||
      !reader.text(candidate.header.schema_id) || !reader.text(candidate.header.catalog_id) ||
      !reader.text(candidate.header.root_origin_id)) {
    return failure(ReadStatus::Truncated);
  }
  if (!reader.u8(candidate.header.dimension)) return failure(ReadStatus::Truncated);
  for (auto& axis : candidate.header.axis_ids) {
    if (!reader.text(axis)) return failure(ReadStatus::Truncated);
  }
  for (auto& plane : candidate.header.plane_ids) {
    if (!reader.text(plane)) return failure(ReadStatus::Truncated);
  }
  std::uint8_t linear_admission = 0;
  if (!reader.u8(candidate.header.budget.max_entries) ||
      !reader.u8(candidate.header.budget.max_references_per_entry) ||
      !reader.u8(candidate.header.budget.max_active_actors) ||
      !reader.u8(candidate.header.budget.max_active_weather_events) ||
      !reader.u8(candidate.header.budget.max_active_tells) || !reader.u8(linear_admission) ||
      !reader.u8(candidate.entry_count)) {
    return failure(ReadStatus::Truncated);
  }
  if (linear_admission > 1U) return failure(ReadStatus::MalformedField);
  candidate.header.budget.linear_admission = linear_admission == 1U;
  if (candidate.entry_count == 0U || candidate.entry_count > catalog::kMaximumEntries ||
      candidate.header.budget.max_entries > catalog::kMaximumEntries ||
      candidate.header.budget.max_references_per_entry > catalog::kMaximumReferencesPerEntry) {
    return failure(ReadStatus::CountLimitExceeded);
  }

  for (std::size_t entry_index = 0; entry_index < candidate.entry_count; ++entry_index) {
    auto& entry = candidate.entries[entry_index];
    std::uint8_t category_value = 0;
    std::uint32_t semantic_value = 0;
    if (!reader.u8(category_value) || !reader.u32(semantic_value)) return failure(ReadStatus::Truncated);
    entry.category = static_cast<catalog::EntryCategory>(category_value);
    if (!known_category(entry.category)) return failure(ReadStatus::UnknownCategory);
    if ((semantic_value & ~kKnownSemanticBits) != 0U) return failure(ReadStatus::UnknownSemantic);
    entry.semantic = static_cast<catalog::Semantic>(semantic_value);
    if (!reader.text(entry.id) || !reader.text(entry.origin_id) || !reader.u8(entry.reference_count)) {
      return failure(ReadStatus::Truncated);
    }
    if (entry.reference_count > catalog::kMaximumReferencesPerEntry ||
        entry.reference_count > candidate.header.budget.max_references_per_entry) {
      return failure(ReadStatus::CountLimitExceeded);
    }
    for (std::size_t reference_index = 0; reference_index < entry.reference_count; ++reference_index) {
      auto& reference = entry.references[reference_index];
      std::uint8_t expected_category = 0;
      if (!reader.u8(expected_category) || !reader.text(reference.id)) return failure(ReadStatus::Truncated);
      reference.expected_category = static_cast<catalog::EntryCategory>(expected_category);
      if (!known_category(reference.expected_category)) return failure(ReadStatus::UnknownCategory);
    }
  }
  if (reader.remaining() != 0U) return failure(ReadStatus::TrailingData);

  catalog::Catalog admitted_candidate{};
  const auto admission = catalog::admit(candidate, admitted_candidate);
  if (admission != catalog::AdmissionStatus::Valid) {
    return failure(ReadStatus::AdmissionRejected, admission);
  }
  catalog::CanonicalBytes canonical{};
  const auto encoding = catalog::encode_canonical(admitted_candidate, canonical);
  if (encoding != catalog::AdmissionStatus::Valid) {
    return failure(ReadStatus::AdmissionRejected, encoding);
  }
  if (canonical.size != bytes.size() ||
      !std::equal(canonical.bytes.begin(), canonical.bytes.begin() + canonical.size, bytes.begin())) {
    return failure(ReadStatus::NonCanonicalEncoding);
  }

  const std::uint64_t digest = catalog::canonical_digest(canonical);
  if (digest != expected_canonical_digest) return failure(ReadStatus::DigestMismatch);
  cooked = candidate;
  admitted = admitted_candidate;
  return {.status = ReadStatus::Valid, .admission_status = catalog::AdmissionStatus::Valid,
          .canonical_digest = digest};
}

}  // namespace latticewake::content::cooker
