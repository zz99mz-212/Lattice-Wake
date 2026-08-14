#include "content/catalog/catalog.hpp"

#include <algorithm>

namespace latticewake::content::catalog {
namespace {

constexpr std::string_view kSchema = "latticewake/content-catalog/v1";
constexpr std::array<std::string_view, 4> kD4Axes = {"x1", "x2", "x3", "x4"};
constexpr std::array<std::string_view, 6> kD4Planes = {
    "x1-x2", "x1-x3", "x1-x4", "x2-x3", "x2-x4", "x3-x4"};
constexpr auto kKnownSemanticBits = static_cast<std::uint32_t>(Semantic::DeclarativeOnly) |
                                   static_cast<std::uint32_t>(Semantic::D4AxesAndPlanes) |
                                   static_cast<std::uint32_t>(Semantic::D4Traversal) |
                                   static_cast<std::uint32_t>(Semantic::CounterplayAndPreview) |
                                   static_cast<std::uint32_t>(Semantic::AllControlSlots) |
                                   static_cast<std::uint32_t>(Semantic::AccessibleTell) |
                                   static_cast<std::uint32_t>(Semantic::BoundedAiAndFallback) |
                                   static_cast<std::uint32_t>(Semantic::WeatherSeasonLinked) |
                                   static_cast<std::uint32_t>(Semantic::CausalQuest) |
                                   static_cast<std::uint32_t>(Semantic::PerformanceCap) |
                                   static_cast<std::uint32_t>(Semantic::LegalIntentBoundary);

constexpr bool valid_category(EntryCategory category) noexcept {
  return category < EntryCategory::Count;
}

constexpr bool valid_id_character(char value, bool first) noexcept {
  const bool lower = value >= 'a' && value <= 'z';
  const bool digit = value >= '0' && value <= '9';
  return first ? lower : (lower || digit || value == '.' || value == '_' || value == '-');
}

constexpr bool separator(char value) noexcept {
  return value == '.' || value == '_' || value == '-';
}

bool valid_raw_text(const FixedText& text) noexcept {
  if (text.size == 0U || text.size > kMaximumIdBytes || text.bytes[text.size] != '\0') return false;
  for (std::size_t index = static_cast<std::size_t>(text.size) + 1U;
       index < text.bytes.size(); ++index) {
    if (text.bytes[index] != '\0') return false;
  }
  return true;
}

bool valid_text(const FixedText& text) noexcept {
  if (!valid_raw_text(text)) return false;
  for (std::size_t index = 0; index < text.size; ++index) {
    if (!valid_id_character(text.bytes[index], index == 0U)) return false;
    if (separator(text.bytes[index]) &&
        (index + 1U == text.size || separator(text.bytes[index + 1U]))) return false;
  }
  return true;
}

bool zeroed_reference(const CookedReference& reference) noexcept {
  return is_zeroed(reference.id) && reference.expected_category == EntryCategory::Unknown;
}

bool zeroed_entry(const CookedEntry& entry) noexcept {
  if (!is_zeroed(entry.id) || !is_zeroed(entry.origin_id) ||
      entry.category != EntryCategory::Unknown || entry.semantic != Semantic::None ||
      entry.reference_count != 0U) return false;
  return std::all_of(entry.references.begin(), entry.references.end(), zeroed_reference);
}

int compare_text(const FixedText& left, const FixedText& right) noexcept {
  const auto left_text = left.view();
  const auto right_text = right.view();
  if (left_text < right_text) return -1;
  return left_text > right_text ? 1 : 0;
}

bool has_semantic(const AdmittedEntry& entry, Semantic required) noexcept {
  return has_all(entry.semantic, required);
}

bool category_requires_performance(EntryCategory category) noexcept {
  switch (category) {
    case EntryCategory::Anchor:
    case EntryCategory::Ability:
    case EntryCategory::Consumable:
    case EntryCategory::Champion:
    case EntryCategory::Ghost:
    case EntryCategory::Boss:
    case EntryCategory::Encounter:
    case EntryCategory::Quest:
    case EntryCategory::Weather:
      return true;
    default:
      return false;
  }
}

bool category_requires_ai(EntryCategory category) noexcept {
  switch (category) {
    case EntryCategory::Ability:
    case EntryCategory::Consumable:
    case EntryCategory::Champion:
    case EntryCategory::Ghost:
    case EntryCategory::Boss:
    case EntryCategory::FallbackPolicy:
      return true;
    default:
      return false;
  }
}

void write_u8(CanonicalBytes& destination, std::uint8_t value, bool& okay) noexcept {
  if (destination.size >= destination.bytes.size()) {
    okay = false;
    return;
  }
  destination.bytes[destination.size++] = static_cast<std::byte>(value);
}

void write_u16_le(CanonicalBytes& destination, std::uint16_t value, bool& okay) noexcept {
  write_u8(destination, static_cast<std::uint8_t>(value & 0xffU), okay);
  write_u8(destination, static_cast<std::uint8_t>((value >> 8U) & 0xffU), okay);
}

void write_u32_le(CanonicalBytes& destination, std::uint32_t value, bool& okay) noexcept {
  for (std::uint8_t shift = 0; shift < 32U; shift += 8U) {
    write_u8(destination, static_cast<std::uint8_t>((value >> shift) & 0xffU), okay);
  }
}

void write_u64_le(CanonicalBytes& destination, std::uint64_t value, bool& okay) noexcept {
  for (std::uint8_t shift = 0; shift < 64U; shift += 8U) {
    write_u8(destination, static_cast<std::uint8_t>((value >> shift) & 0xffU), okay);
  }
}

void write_text(CanonicalBytes& destination, const FixedText& text, bool& okay) noexcept {
  write_u8(destination, text.size, okay);
  for (std::size_t index = 0; index < text.size; ++index) {
    write_u8(destination, static_cast<std::uint8_t>(text.bytes[index]), okay);
  }
}

}  // namespace

bool set_text(FixedText& destination, std::string_view source) noexcept {
  if (source.empty() || source.size() > kMaximumIdBytes) return false;
  FixedText result{};
  for (std::size_t index = 0; index < source.size(); ++index) {
    result.bytes[index] = source[index];
  }
  result.size = static_cast<std::uint8_t>(source.size());
  destination = result;
  return true;
}

bool is_zeroed(const FixedText& value) noexcept {
  return value.size == 0U && std::all_of(value.bytes.begin(), value.bytes.end(),
                                         [](char byte) { return byte == '\0'; });
}

AdmissionStatus admit(const CookedCatalog& cooked, Catalog& admitted) noexcept {
  admitted = {};
  const auto& header = cooked.header;
  if (!valid_raw_text(header.schema_id) || header.schema_id.view() != kSchema ||
      header.schema_generation != 1U) {
    return AdmissionStatus::InvalidSchema;
  }
  if (!valid_text(header.catalog_id) || !valid_text(header.root_origin_id)) {
    return AdmissionStatus::InvalidHeader;
  }
  if (header.content_generation == 0U ||
      ((header.content_generation == 1U) !=
       (header.parent_content_generation == 0U && header.parent_catalog_digest == 0U)) ||
      (header.content_generation > 1U &&
       (header.parent_content_generation + 1U != header.content_generation ||
        header.parent_catalog_digest == 0U))) {
    return AdmissionStatus::InvalidGenerationChain;
  }
  if (header.dimension != 4U || !header.budget.linear_admission ||
      header.budget.max_entries == 0U || header.budget.max_entries > kMaximumEntries ||
      header.budget.max_references_per_entry == 0U ||
      header.budget.max_references_per_entry > kMaximumReferencesPerEntry ||
      header.budget.max_active_actors == 0U || header.budget.max_active_actors > 4U ||
      header.budget.max_active_weather_events == 0U || header.budget.max_active_weather_events > 1U ||
      header.budget.max_active_tells == 0U || header.budget.max_active_tells > 8U) {
    return AdmissionStatus::InvalidBudget;
  }
  for (std::size_t index = 0; index < kD4Axes.size(); ++index) {
    if (!valid_text(header.axis_ids[index]) || header.axis_ids[index].view() != kD4Axes[index]) {
      return AdmissionStatus::MissingD4Contract;
    }
  }
  for (std::size_t index = 0; index < kD4Planes.size(); ++index) {
    if (!valid_text(header.plane_ids[index]) || header.plane_ids[index].view() != kD4Planes[index]) {
      return AdmissionStatus::MissingD4Contract;
    }
  }
  if (cooked.entry_count == 0U || cooked.entry_count > header.budget.max_entries) {
    return AdmissionStatus::EntryBudgetExceeded;
  }
  for (std::size_t index = cooked.entry_count; index < cooked.entries.size(); ++index) {
    if (!zeroed_entry(cooked.entries[index])) return AdmissionStatus::DirtyUnusedEntry;
  }

  std::array<std::uint8_t, static_cast<std::size_t>(EntryCategory::Count)> category_counts{};
  for (std::size_t index = 0; index < cooked.entry_count; ++index) {
    const auto& source = cooked.entries[index];
    if (!valid_category(source.category)) return AdmissionStatus::UnknownCategory;
    if (!valid_text(source.id) || !valid_text(source.origin_id)) return AdmissionStatus::MalformedText;
    if (source.reference_count > header.budget.max_references_per_entry) {
      return AdmissionStatus::EntryBudgetExceeded;
    }
    for (std::size_t reference = source.reference_count; reference < source.references.size(); ++reference) {
      if (!zeroed_reference(source.references[reference])) return AdmissionStatus::DirtyUnusedReference;
    }
    if ((static_cast<std::uint32_t>(source.semantic) & ~kKnownSemanticBits) != 0U) {
      return AdmissionStatus::UnknownSemantic;
    }
    if (!has_all(source.semantic, Semantic::DeclarativeOnly)) {
      return AdmissionStatus::MissingDeclarativeOnly;
    }
    ++category_counts[static_cast<std::size_t>(source.category)];
  }
  for (std::size_t category = 0; category < category_counts.size(); ++category) {
    if (category_counts[category] == 0U) return AdmissionStatus::MissingCategory;
  }
  if (category_counts[static_cast<std::size_t>(EntryCategory::Catalog)] != 1U) {
    return AdmissionStatus::CatalogIdentityMismatch;
  }

  admitted.header = header;
  admitted.entry_count = cooked.entry_count;
  for (std::size_t index = 0; index < cooked.entry_count; ++index) {
    const auto& source = cooked.entries[index];
    admitted.entries[index] = {.id = source.id, .origin_id = source.origin_id,
                               .category = source.category, .semantic = source.semantic,
                               .reference_count = source.reference_count};
    admitted.by_identity[index] = static_cast<std::uint8_t>(index);
    admitted.by_category_then_identity[index] = static_cast<std::uint8_t>(index);
  }
  const auto compare_identity = [&admitted](std::uint8_t left, std::uint8_t right) {
    return compare_text(admitted.entries[left].id, admitted.entries[right].id) < 0;
  };
  std::sort(admitted.by_identity.begin(), admitted.by_identity.begin() + admitted.entry_count,
            compare_identity);
  std::sort(admitted.by_category_then_identity.begin(),
            admitted.by_category_then_identity.begin() + admitted.entry_count,
            [&admitted, &compare_identity](std::uint8_t left, std::uint8_t right) {
              const auto left_category = admitted.entries[left].category;
              const auto right_category = admitted.entries[right].category;
              return left_category == right_category ? compare_identity(left, right) :
                     static_cast<std::uint8_t>(left_category) < static_cast<std::uint8_t>(right_category);
            });
  for (std::size_t index = 1; index < admitted.entry_count; ++index) {
    const auto prior = admitted.by_identity[index - 1U];
    const auto current = admitted.by_identity[index];
    if (admitted.entries[prior].id == admitted.entries[current].id) return AdmissionStatus::DuplicateIdentity;
  }

  const auto* catalog_entry = find(admitted, header.catalog_id.view());
  if (catalog_entry == nullptr || catalog_entry->category != EntryCategory::Catalog ||
      catalog_entry->origin_id != header.root_origin_id) {
    return AdmissionStatus::CatalogIdentityMismatch;
  }
  const auto root = find(admitted, header.root_origin_id.view());
  if (root == nullptr) return AdmissionStatus::MissingOrigin;
  if (root->category != EntryCategory::Origin) return AdmissionStatus::OriginCategoryMismatch;
  for (std::size_t entry = 0; entry < cooked.entry_count; ++entry) {
    const auto* origin = find(admitted, cooked.entries[entry].origin_id.view());
    if (origin == nullptr) return AdmissionStatus::MissingOrigin;
    if (origin->category != EntryCategory::Origin) return AdmissionStatus::OriginCategoryMismatch;
    std::array<bool, kMaximumEntries> seen_references{};
    for (std::size_t reference = 0; reference < cooked.entries[entry].reference_count; ++reference) {
      const auto& source_reference = cooked.entries[entry].references[reference];
      if (!valid_category(source_reference.expected_category) || !valid_text(source_reference.id)) {
        return AdmissionStatus::UnknownCategory;
      }
      const auto* target = find(admitted, source_reference.id.view());
      if (target == nullptr) return AdmissionStatus::MissingReference;
      if (target->category != source_reference.expected_category) {
        return AdmissionStatus::ReferenceCategoryMismatch;
      }
      const auto target_index = static_cast<std::uint8_t>(target - admitted.entries.data());
      if (seen_references[target_index]) return AdmissionStatus::DuplicateReference;
      seen_references[target_index] = true;
      admitted.entries[entry].references[reference] = target_index;
    }
  }

  for (std::size_t index = 0; index < admitted.entry_count; ++index) {
    const auto& entry = admitted.entries[index];
    if (entry.category == EntryCategory::World &&
        !has_semantic(entry, Semantic::D4AxesAndPlanes | Semantic::WeatherSeasonLinked)) {
      return AdmissionStatus::MissingD4Contract;
    }
    if (entry.category == EntryCategory::TraversalRule &&
        !has_semantic(entry, Semantic::D4Traversal | Semantic::CounterplayAndPreview)) {
      return AdmissionStatus::MissingTraversalContract;
    }
    if (entry.category == EntryCategory::Champion &&
        !has_semantic(entry, Semantic::AllControlSlots | Semantic::D4AxesAndPlanes)) {
      return AdmissionStatus::MissingControlSlots;
    }
    if (entry.category == EntryCategory::Tell && !has_semantic(entry, Semantic::AccessibleTell)) {
      return AdmissionStatus::MissingAccessibilityContract;
    }
    if (category_requires_ai(entry.category) &&
        !has_semantic(entry, Semantic::BoundedAiAndFallback | Semantic::LegalIntentBoundary)) {
      return AdmissionStatus::MissingAiContract;
    }
    if (entry.category == EntryCategory::Weather &&
        !has_semantic(entry, Semantic::WeatherSeasonLinked | Semantic::CounterplayAndPreview)) {
      return AdmissionStatus::MissingWeatherContract;
    }
    if (entry.category == EntryCategory::Quest && !has_semantic(entry, Semantic::CausalQuest)) {
      return AdmissionStatus::MissingCausalQuest;
    }
    if (category_requires_performance(entry.category) && !has_semantic(entry, Semantic::PerformanceCap)) {
      return AdmissionStatus::MissingPerformanceCap;
    }
  }
  return AdmissionStatus::Valid;
}

const AdmittedEntry* find(const Catalog& catalog, std::string_view stable_id) noexcept {
  std::size_t first = 0;
  std::size_t last = catalog.entry_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    const auto& candidate = catalog.entries[catalog.by_identity[middle]].id.view();
    if (candidate < stable_id) first = middle + 1U;
    else last = middle;
  }
  if (first == catalog.entry_count) return nullptr;
  const auto& entry = catalog.entries[catalog.by_identity[first]];
  return entry.id.view() == stable_id ? &entry : nullptr;
}

const AdmittedEntry* find(const Catalog& catalog, EntryCategory category,
                          std::string_view stable_id) noexcept {
  std::size_t first = 0;
  std::size_t last = catalog.entry_count;
  while (first < last) {
    const std::size_t middle = first + (last - first) / 2U;
    const auto index = catalog.by_category_then_identity[middle];
    const auto& entry = catalog.entries[index];
    const bool before = entry.category < category ||
                        (entry.category == category && entry.id.view() < stable_id);
    if (before) first = middle + 1U;
    else last = middle;
  }
  if (first == catalog.entry_count) return nullptr;
  const auto& entry = catalog.entries[catalog.by_category_then_identity[first]];
  return entry.category == category && entry.id.view() == stable_id ? &entry : nullptr;
}

AdmissionStatus encode_canonical(const Catalog& catalog, CanonicalBytes& destination) noexcept {
  destination = {};
  bool okay = true;
  write_u32_le(destination, 0x3143544cU, okay);  // "LTC1", bytes are explicitly little-endian.
  write_u16_le(destination, catalog.header.schema_generation, okay);
  write_u32_le(destination, catalog.header.content_generation, okay);
  write_u32_le(destination, catalog.header.parent_content_generation, okay);
  write_u64_le(destination, catalog.header.parent_catalog_digest, okay);
  write_text(destination, catalog.header.schema_id, okay);
  write_text(destination, catalog.header.catalog_id, okay);
  write_text(destination, catalog.header.root_origin_id, okay);
  write_u8(destination, catalog.header.dimension, okay);
  for (const auto& axis : catalog.header.axis_ids) write_text(destination, axis, okay);
  for (const auto& plane : catalog.header.plane_ids) write_text(destination, plane, okay);
  write_u8(destination, catalog.header.budget.max_entries, okay);
  write_u8(destination, catalog.header.budget.max_references_per_entry, okay);
  write_u8(destination, catalog.header.budget.max_active_actors, okay);
  write_u8(destination, catalog.header.budget.max_active_weather_events, okay);
  write_u8(destination, catalog.header.budget.max_active_tells, okay);
  write_u8(destination, catalog.header.budget.linear_admission ? 1U : 0U, okay);
  write_u8(destination, catalog.entry_count, okay);
  for (std::size_t order = 0; order < catalog.entry_count; ++order) {
    const auto& entry = catalog.entries[catalog.by_identity[order]];
    write_u8(destination, static_cast<std::uint8_t>(entry.category), okay);
    write_u32_le(destination, static_cast<std::uint32_t>(entry.semantic), okay);
    write_text(destination, entry.id, okay);
    write_text(destination, entry.origin_id, okay);
    write_u8(destination, entry.reference_count, okay);
    // Admission compacts references to source-order indexes for fast runtime
    // access, but those indexes are not canonical.  Canonical bytes therefore
    // sort and write each target's stable identity and category.
    std::array<const AdmittedEntry*, kMaximumReferencesPerEntry> references{};
    for (std::size_t reference = 0; reference < entry.reference_count; ++reference) {
      references[reference] = &catalog.entries[entry.references[reference]];
    }
    std::sort(references.begin(), references.begin() + entry.reference_count,
              [](const AdmittedEntry* left, const AdmittedEntry* right) {
                return left->id.view() < right->id.view();
              });
    for (std::size_t reference = 0; reference < entry.reference_count; ++reference) {
      write_u8(destination, static_cast<std::uint8_t>(references[reference]->category), okay);
      write_text(destination, references[reference]->id, okay);
    }
  }
  return okay ? AdmissionStatus::Valid : AdmissionStatus::CanonicalOverflow;
}

std::uint64_t canonical_digest(const CanonicalBytes& bytes) noexcept {
  std::uint64_t digest = 14695981039346656037ULL;
  for (std::size_t index = 0; index < bytes.size; ++index) {
    digest ^= static_cast<std::uint8_t>(bytes.bytes[index]);
    digest *= 1099511628211ULL;
  }
  return digest;
}

bool full_byte_equal(const CanonicalBytes& left, const CanonicalBytes& right) noexcept {
  return left.size == right.size &&
         std::equal(left.bytes.begin(), left.bytes.begin() + left.size, right.bytes.begin());
}

}  // namespace latticewake::content::catalog
