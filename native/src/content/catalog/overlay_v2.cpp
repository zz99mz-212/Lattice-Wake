#include "content/catalog/overlay_v2.hpp"

#include <algorithm>
#include <array>

namespace latticewake::content::overlay_v2 {
namespace {

constexpr std::string_view kSchema = "latticewake/content-overlay/v2";
constexpr std::array<std::string_view, 5U> kD5Axes = {"x1", "x2", "x3", "x4", "x5"};
constexpr std::string_view kX5Meaning = "causal-phase";
constexpr auto kKnownSemanticBits = static_cast<std::uint32_t>(Semantic::DeclarativeOnly) |
    static_cast<std::uint32_t>(Semantic::D5AxisSemantics) |
    static_cast<std::uint32_t>(Semantic::RoutePreview) |
    static_cast<std::uint32_t>(Semantic::AccessibilityCue) |
    static_cast<std::uint32_t>(Semantic::Counterplay) |
    static_cast<std::uint32_t>(Semantic::Fallback) |
    static_cast<std::uint32_t>(Semantic::ExplicitAftermathChoice) |
    static_cast<std::uint32_t>(Semantic::Seasonal) |
    static_cast<std::uint32_t>(Semantic::BossPhases) |
    static_cast<std::uint32_t>(Semantic::BoundedAi);

constexpr bool valid_category(EntryCategory value) noexcept { return value < EntryCategory::Count; }

constexpr bool valid_character(char value, bool first) noexcept {
  const bool lower = value >= 'a' && value <= 'z';
  const bool digit = value >= '0' && value <= '9';
  return first ? lower : lower || digit || value == '.' || value == '_' || value == '-';
}

constexpr bool separator(char value) noexcept { return value == '.' || value == '_' || value == '-'; }

bool valid_raw_text(const FixedText& text) noexcept {
  if (text.size == 0U || text.size > kMaximumIdBytes || text.bytes[text.size] != '\0') return false;
  for (std::size_t index = static_cast<std::size_t>(text.size) + 1U; index < text.bytes.size(); ++index) {
    if (text.bytes[index] != '\0') return false;
  }
  return true;
}

bool valid_text(const FixedText& text) noexcept {
  if (!valid_raw_text(text)) return false;
  for (std::size_t index = 0U; index < text.size; ++index) {
    if (!valid_character(text.bytes[index], index == 0U) ||
        (separator(text.bytes[index]) &&
         (index + 1U == text.size || separator(text.bytes[index + 1U])))) return false;
  }
  return true;
}

bool contains_restricted_identity(std::string_view value) noexcept {
  // Store deny markers as FNV-1a values so the binary contract does not carry
  // protected public-identity spellings.  Input remains ordinary stable-ID
  // text and is rejected before publication.
  constexpr std::array<std::uint64_t, 9U> restricted = {
      0xaf20835ab25353c5ULL, 0xa4c0c60a2450f8feULL, 0x8973d9b1aadd4684ULL,
      0xafbd1cfff26cd899ULL, 0x9be3f38e9045f1d0ULL, 0x133d8f6615d9591cULL,
      0xf5cbbec57aaf6ce2ULL, 0x03926b94bc0f6f66ULL, 0x68fbbff88ee6fed0ULL};
  // Stable IDs are capped at 95 bytes; this bounded scan stays allocation-free
  // and retains linear admission in entries/references at the catalog scale.
  for (std::size_t first = 0U; first < value.size(); ++first) {
    std::uint64_t digest = 14695981039346656037ULL;
    for (std::size_t last = first; last < value.size(); ++last) {
      digest ^= static_cast<unsigned char>(value[last]);
      digest *= 1099511628211ULL;
      if (std::find(restricted.begin(), restricted.end(), digest) != restricted.end()) return true;
    }
  }
  return false;
}

bool zeroed_reference(const CookedReference& value) noexcept {
  return is_zeroed(value.id) && value.expected_category == EntryCategory::Unknown;
}

bool zeroed_entry(const CookedEntry& value) noexcept {
  if (!is_zeroed(value.id) || !is_zeroed(value.origin_id) ||
      value.category != EntryCategory::Unknown || value.semantic != Semantic::None ||
      value.reference_count != 0U) return false;
  return std::all_of(value.references.begin(), value.references.end(), zeroed_reference);
}

int compare_text(const FixedText& left, const FixedText& right) noexcept {
  if (left.view() < right.view()) return -1;
  return left.view() > right.view() ? 1 : 0;
}

bool has_reference(const Overlay& overlay, const AdmittedEntry& entry,
                   EntryCategory category) noexcept {
  for (std::size_t index = 0U; index < entry.reference_count; ++index) {
    if (overlay.entries[entry.references[index]].category == category) return true;
  }
  return false;
}

void write_u8(CanonicalBytes& out, std::uint8_t value, bool& okay) noexcept {
  if (out.size >= out.bytes.size()) { okay = false; return; }
  out.bytes[out.size++] = static_cast<std::byte>(value);
}

void write_u16(CanonicalBytes& out, std::uint16_t value, bool& okay) noexcept {
  write_u8(out, static_cast<std::uint8_t>(value & 0xffU), okay);
  write_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xffU), okay);
}

void write_u32(CanonicalBytes& out, std::uint32_t value, bool& okay) noexcept {
  for (std::uint8_t shift = 0U; shift < 32U; shift += 8U) write_u8(out, static_cast<std::uint8_t>(value >> shift), okay);
}

void write_u64(CanonicalBytes& out, std::uint64_t value, bool& okay) noexcept {
  for (std::uint8_t shift = 0U; shift < 64U; shift += 8U) write_u8(out, static_cast<std::uint8_t>(value >> shift), okay);
}

void write_text(CanonicalBytes& out, const FixedText& text, bool& okay) noexcept {
  write_u8(out, text.size, okay);
  for (std::size_t index = 0U; index < text.size; ++index) write_u8(out, static_cast<std::uint8_t>(text.bytes[index]), okay);
}

class Reader final {
 public:
  explicit Reader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}
  [[nodiscard]] bool u8(std::uint8_t& out) noexcept {
    if (cursor_ == bytes_.size()) return false;
    out = std::to_integer<std::uint8_t>(bytes_[cursor_++]); return true;
  }
  [[nodiscard]] bool u16(std::uint16_t& out) noexcept {
    std::uint8_t a = 0U; std::uint8_t b = 0U;
    if (!u8(a) || !u8(b)) return false;
    out = static_cast<std::uint16_t>(static_cast<std::uint16_t>(a) |
                                     static_cast<std::uint16_t>(
                                         static_cast<std::uint16_t>(b) << 8U));
    return true;
  }
  [[nodiscard]] bool u32(std::uint32_t& out) noexcept {
    out = 0U;
    for (std::uint8_t shift = 0U; shift < 32U; shift += 8U) { std::uint8_t byte = 0U; if (!u8(byte)) return false; out |= static_cast<std::uint32_t>(byte) << shift; }
    return true;
  }
  [[nodiscard]] bool u64(std::uint64_t& out) noexcept {
    out = 0U;
    for (std::uint8_t shift = 0U; shift < 64U; shift += 8U) { std::uint8_t byte = 0U; if (!u8(byte)) return false; out |= static_cast<std::uint64_t>(byte) << shift; }
    return true;
  }
  [[nodiscard]] bool text(FixedText& out) noexcept {
    std::uint8_t size = 0U;
    if (!u8(size) || size == 0U || size > kMaximumIdBytes || bytes_.size() - cursor_ < size) return false;
    std::array<char, kMaximumIdBytes + 1U> chars{};
    for (std::size_t index = 0U; index < size; ++index) chars[index] = static_cast<char>(std::to_integer<std::uint8_t>(bytes_[cursor_++]));
    return set_text(out, std::string_view(chars.data(), size));
  }
  [[nodiscard]] bool complete() const noexcept { return cursor_ == bytes_.size(); }
 private:
  std::span<const std::byte> bytes_;
  std::size_t cursor_ = 0U;
};

void reference(CookedEntry& entry, std::string_view id, EntryCategory category) noexcept {
  auto& target = entry.references[entry.reference_count++];
  (void)set_text(target.id, id);
  target.expected_category = category;
}

void fixture_entry(CookedOverlay& cooked, EntryCategory category, std::string_view id,
                   Semantic semantic,
                   std::initializer_list<std::pair<std::string_view, EntryCategory>> refs = {}) noexcept {
  auto& entry = cooked.entries[cooked.entry_count++];
  (void)set_text(entry.id, id);
  (void)set_text(entry.origin_id, "origin.latticewake.d5");
  entry.category = category;
  entry.semantic = semantic;
  for (const auto& [ref, expected] : refs) reference(entry, ref, expected);
}

}  // namespace

bool set_text(FixedText& destination, std::string_view source) noexcept {
  if (source.empty() || source.size() > kMaximumIdBytes) return false;
  FixedText result{};
  for (std::size_t index = 0U; index < source.size(); ++index) result.bytes[index] = source[index];
  result.size = static_cast<std::uint8_t>(source.size());
  destination = result;
  return true;
}

bool is_zeroed(const FixedText& value) noexcept {
  return value.size == 0U && std::all_of(value.bytes.begin(), value.bytes.end(),
                                         [](char byte) { return byte == '\0'; });
}

const AdmittedEntry* find(const Overlay& overlay, std::string_view stable_id) noexcept {
  std::size_t lower = 0U;
  std::size_t upper = overlay.entry_count;
  while (lower < upper) {
    const std::size_t midpoint = lower + (upper - lower) / 2U;
    const auto& candidate = overlay.entries[overlay.by_identity[midpoint]];
    if (candidate.id.view() < stable_id) lower = midpoint + 1U;
    else if (candidate.id.view() > stable_id) upper = midpoint;
    else return &candidate;
  }
  return nullptr;
}

AdmissionStatus admit(const CookedOverlay& cooked, const catalog::Catalog& d4_parent,
                      const D4ParentEvidence& parent_evidence, Overlay& admitted) noexcept {
  admitted = {};
  const auto& header = cooked.header;
  if (!valid_raw_text(header.schema_id) || header.schema_id.view() != kSchema ||
      header.schema_generation != 2U) return AdmissionStatus::InvalidSchema;
  if (!valid_text(header.catalog_id) || !valid_text(header.root_origin_id) ||
      !valid_text(header.x5_gameplay_meaning)) return AdmissionStatus::InvalidHeader;
  if (contains_restricted_identity(header.catalog_id.view()) ||
      contains_restricted_identity(header.root_origin_id.view())) return AdmissionStatus::RestrictedIdentity;
  if (header.content_generation == 0U || header.dimension != 5U ||
      header.x5_gameplay_meaning.view() != kX5Meaning) return AdmissionStatus::MissingD5Contract;
  for (std::size_t index = 0U; index < kD5Axes.size(); ++index) {
    if (!valid_text(header.axis_ids[index]) || header.axis_ids[index].view() != kD5Axes[index]) return AdmissionStatus::MissingD5Contract;
  }
  if (!header.budget.linear_admission || header.budget.max_entries == 0U ||
      header.budget.max_entries > kMaximumEntries || header.budget.max_references_per_entry == 0U ||
      header.budget.max_references_per_entry > kMaximumReferencesPerEntry ||
      header.budget.max_active_actors == 0U || header.budget.max_active_actors > 8U ||
      header.budget.max_active_tells == 0U || header.budget.max_active_tells > 8U) return AdmissionStatus::InvalidBudget;
  if (d4_parent.header.dimension != 4U || d4_parent.header.content_generation == 0U ||
      parent_evidence.pin.content_generation != d4_parent.header.content_generation ||
      header.parent.content_generation != parent_evidence.pin.content_generation) return AdmissionStatus::ParentGenerationMismatch;
  if (parent_evidence.canonical.size == 0U || parent_evidence.canonical.size > catalog::kMaximumCanonicalBytes ||
      header.parent.canonical_size != parent_evidence.canonical.size ||
      parent_evidence.pin.canonical_size != parent_evidence.canonical.size) return AdmissionStatus::ParentSizeMismatch;
  const auto evidence_digest = catalog::canonical_digest(parent_evidence.canonical);
  if (evidence_digest == 0U || evidence_digest != parent_evidence.pin.catalog_digest ||
      header.parent.catalog_digest != evidence_digest) return AdmissionStatus::ParentDigestMismatch;
  catalog::CanonicalBytes recomputed_parent{};
  if (catalog::encode_canonical(d4_parent, recomputed_parent) != catalog::AdmissionStatus::Valid) return AdmissionStatus::ParentBytesMismatch;
  if (recomputed_parent.size != parent_evidence.canonical.size) return AdmissionStatus::ParentSizeMismatch;
  if (!catalog::full_byte_equal(recomputed_parent, parent_evidence.canonical)) return AdmissionStatus::ParentBytesMismatch;
  if (cooked.entry_count == 0U || cooked.entry_count > header.budget.max_entries) return AdmissionStatus::EntryBudgetExceeded;
  for (std::size_t index = cooked.entry_count; index < cooked.entries.size(); ++index) {
    if (!zeroed_entry(cooked.entries[index])) return AdmissionStatus::DirtyUnusedEntry;
  }

  std::array<std::uint8_t, static_cast<std::size_t>(EntryCategory::Count)> counts{};
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) {
    const auto& source = cooked.entries[index];
    if (!valid_category(source.category)) return AdmissionStatus::UnknownCategory;
    if (!valid_text(source.id) || !valid_text(source.origin_id)) return AdmissionStatus::MalformedText;
    if (contains_restricted_identity(source.id.view()) || contains_restricted_identity(source.origin_id.view())) return AdmissionStatus::RestrictedIdentity;
    if ((static_cast<std::uint32_t>(source.semantic) & ~kKnownSemanticBits) != 0U) return AdmissionStatus::UnknownSemantic;
    if (!has_all(source.semantic, Semantic::DeclarativeOnly)) return AdmissionStatus::MissingD5Contract;
    if (source.reference_count > header.budget.max_references_per_entry) return AdmissionStatus::EntryBudgetExceeded;
    for (std::size_t ref = source.reference_count; ref < source.references.size(); ++ref) {
      if (!zeroed_reference(source.references[ref])) return AdmissionStatus::DirtyUnusedReference;
    }
    ++counts[static_cast<std::size_t>(source.category)];
  }
  constexpr std::array<EntryCategory, 16U> required = {
      EntryCategory::Catalog, EntryCategory::Origin, EntryCategory::Lore, EntryCategory::Faction,
      EntryCategory::World, EntryCategory::Season, EntryCategory::Route, EntryCategory::Fountain,
      EntryCategory::Ability, EntryCategory::Consumable, EntryCategory::Fallback, EntryCategory::Champion,
      EntryCategory::Echo, EntryCategory::Boss, EntryCategory::Aftermath, EntryCategory::Tell};
  for (const auto category : required) if (counts[static_cast<std::size_t>(category)] == 0U) return AdmissionStatus::MissingCategory;
  if (counts[static_cast<std::size_t>(EntryCategory::Catalog)] != 1U ||
      counts[static_cast<std::size_t>(EntryCategory::Route)] != 2U ||
      counts[static_cast<std::size_t>(EntryCategory::Aftermath)] != 2U ||
      counts[static_cast<std::size_t>(EntryCategory::Boss)] != 1U ||
      counts[static_cast<std::size_t>(EntryCategory::Season)] < 2U ||
      counts[static_cast<std::size_t>(EntryCategory::Champion)] < 2U) return AdmissionStatus::InvalidHeader;

  admitted.header = header;
  admitted.entry_count = cooked.entry_count;
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) {
    const auto& source = cooked.entries[index];
    admitted.entries[index] = {.id = source.id, .origin_id = source.origin_id, .category = source.category,
                               .semantic = source.semantic, .reference_count = source.reference_count};
    admitted.by_identity[index] = static_cast<std::uint8_t>(index);
  }
  std::sort(admitted.by_identity.begin(), admitted.by_identity.begin() + admitted.entry_count,
            [&admitted](std::uint8_t left, std::uint8_t right) {
              return compare_text(admitted.entries[left].id, admitted.entries[right].id) < 0;
            });
  for (std::size_t index = 1U; index < admitted.entry_count; ++index) {
    if (admitted.entries[admitted.by_identity[index - 1U]].id == admitted.entries[admitted.by_identity[index]].id) return AdmissionStatus::DuplicateIdentity;
  }
  const auto* catalog_entry = find(admitted, header.catalog_id.view());
  const auto* origin = find(admitted, header.root_origin_id.view());
  if (catalog_entry == nullptr || catalog_entry->category != EntryCategory::Catalog ||
      catalog_entry->origin_id != header.root_origin_id || origin == nullptr) return AdmissionStatus::MissingOrigin;
  if (origin->category != EntryCategory::Origin) return AdmissionStatus::OriginCategoryMismatch;

  for (std::size_t entry = 0U; entry < cooked.entry_count; ++entry) {
    const auto* entry_origin = find(admitted, cooked.entries[entry].origin_id.view());
    if (entry_origin == nullptr) return AdmissionStatus::MissingOrigin;
    if (entry_origin->category != EntryCategory::Origin) return AdmissionStatus::OriginCategoryMismatch;
    std::array<bool, kMaximumEntries> seen{};
    for (std::size_t ref = 0U; ref < cooked.entries[entry].reference_count; ++ref) {
      const auto& source_ref = cooked.entries[entry].references[ref];
      if (!valid_category(source_ref.expected_category)) return AdmissionStatus::UnknownCategory;
      if (!valid_text(source_ref.id)) return AdmissionStatus::MalformedText;
      if (contains_restricted_identity(source_ref.id.view())) return AdmissionStatus::RestrictedIdentity;
      const auto* target = find(admitted, source_ref.id.view());
      if (target == nullptr) return AdmissionStatus::MissingReference;
      if (target->category != source_ref.expected_category) return AdmissionStatus::ReferenceCategoryMismatch;
      const auto target_index = static_cast<std::uint8_t>(target - admitted.entries.data());
      if (seen[target_index]) return AdmissionStatus::DuplicateReference;
      seen[target_index] = true;
      admitted.entries[entry].references[ref] = target_index;
    }
  }
  for (std::size_t index = 0U; index < admitted.entry_count; ++index) {
    const auto& entry = admitted.entries[index];
    if (entry.category == EntryCategory::World && !has_all(entry.semantic, Semantic::D5AxisSemantics | Semantic::Seasonal)) return AdmissionStatus::MissingD5Contract;
    if (entry.category == EntryCategory::Tell && !has_all(entry.semantic, Semantic::AccessibilityCue)) return AdmissionStatus::MissingAccessibilityContract;
    if (entry.category == EntryCategory::Fallback && !has_all(entry.semantic, Semantic::Fallback | Semantic::BoundedAi)) return AdmissionStatus::MissingFallbackContract;
    if ((entry.category == EntryCategory::Champion || entry.category == EntryCategory::Echo || entry.category == EntryCategory::Boss) &&
        (!has_all(entry.semantic, Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi) ||
         !has_reference(admitted, entry, EntryCategory::Tell) || !has_reference(admitted, entry, EntryCategory::Fallback))) return AdmissionStatus::MissingCounterplayContract;
    if (entry.category == EntryCategory::Route &&
        (!has_all(entry.semantic, Semantic::D5AxisSemantics | Semantic::RoutePreview | Semantic::AccessibilityCue | Semantic::Fallback) ||
         !has_reference(admitted, entry, EntryCategory::Tell) || !has_reference(admitted, entry, EntryCategory::Fallback))) return AdmissionStatus::InvalidRouteBinding;
    if (entry.category == EntryCategory::Fountain &&
        (!has_all(entry.semantic, Semantic::AccessibilityCue | Semantic::Fallback) ||
         !has_reference(admitted, entry, EntryCategory::Tell) || !has_reference(admitted, entry, EntryCategory::Fallback))) return AdmissionStatus::MissingAccessibilityContract;
    if (entry.category == EntryCategory::Boss &&
        (!has_all(entry.semantic, Semantic::BossPhases) || !has_reference(admitted, entry, EntryCategory::Route))) return AdmissionStatus::InvalidRouteBinding;
    if (entry.category == EntryCategory::Aftermath &&
        (!has_all(entry.semantic, Semantic::ExplicitAftermathChoice) || !has_reference(admitted, entry, EntryCategory::Boss) ||
         !has_reference(admitted, entry, EntryCategory::Faction))) return AdmissionStatus::InvalidAftermathBinding;
  }
  CanonicalBytes canonical{};
  return encode_canonical(cooked, canonical);
}

AdmissionStatus encode_canonical(const CookedOverlay& cooked, CanonicalBytes& destination) noexcept {
  destination = {};
  bool okay = true;
  write_u8(destination, 'L', okay); write_u8(destination, 'W', okay); write_u8(destination, 'O', okay); write_u8(destination, '2', okay);
  write_text(destination, cooked.header.schema_id, okay); write_text(destination, cooked.header.catalog_id, okay);
  write_text(destination, cooked.header.root_origin_id, okay); write_text(destination, cooked.header.x5_gameplay_meaning, okay);
  write_u16(destination, cooked.header.schema_generation, okay); write_u32(destination, cooked.header.content_generation, okay);
  write_u8(destination, cooked.header.dimension, okay);
  for (const auto& axis : cooked.header.axis_ids) write_text(destination, axis, okay);
  write_u8(destination, cooked.header.budget.max_entries, okay); write_u8(destination, cooked.header.budget.max_references_per_entry, okay);
  write_u8(destination, cooked.header.budget.max_active_actors, okay); write_u8(destination, cooked.header.budget.max_active_tells, okay);
  write_u8(destination, cooked.header.budget.linear_admission ? 1U : 0U, okay);
  write_u32(destination, cooked.header.parent.content_generation, okay); write_u64(destination, cooked.header.parent.catalog_digest, okay);
  write_u32(destination, cooked.header.parent.canonical_size, okay); write_u8(destination, cooked.entry_count, okay);
  std::array<std::uint8_t, kMaximumEntries> order{};
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) order[index] = static_cast<std::uint8_t>(index);
  std::sort(order.begin(), order.begin() + cooked.entry_count, [&cooked](std::uint8_t left, std::uint8_t right) {
    return compare_text(cooked.entries[left].id, cooked.entries[right].id) < 0;
  });
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) {
    const auto& entry = cooked.entries[order[index]];
    write_text(destination, entry.id, okay); write_text(destination, entry.origin_id, okay);
    write_u8(destination, static_cast<std::uint8_t>(entry.category), okay);
    write_u32(destination, static_cast<std::uint32_t>(entry.semantic), okay); write_u8(destination, entry.reference_count, okay);
    std::array<std::uint8_t, kMaximumReferencesPerEntry> refs{};
    for (std::size_t ref = 0U; ref < entry.reference_count; ++ref) refs[ref] = static_cast<std::uint8_t>(ref);
    std::sort(refs.begin(), refs.begin() + entry.reference_count, [&entry](std::uint8_t left, std::uint8_t right) {
      return compare_text(entry.references[left].id, entry.references[right].id) < 0;
    });
    for (std::size_t ref = 0U; ref < entry.reference_count; ++ref) {
      const auto& reference = entry.references[refs[ref]];
      write_text(destination, reference.id, okay); write_u8(destination, static_cast<std::uint8_t>(reference.expected_category), okay);
    }
  }
  return okay ? AdmissionStatus::Valid : AdmissionStatus::CanonicalOverflow;
}

AdmissionStatus decode_canonical(std::span<const std::byte> source, CookedOverlay& cooked) noexcept {
  cooked = {};
  if (source.empty() || source.size() > kMaximumCanonicalBytes) return AdmissionStatus::CanonicalMalformed;
  Reader reader(source);
  std::uint8_t magic[4]{};
  for (auto& byte : magic) if (!reader.u8(byte)) return AdmissionStatus::CanonicalMalformed;
  if (magic[0] != 'L' || magic[1] != 'W' || magic[2] != 'O' || magic[3] != '2' ||
      !reader.text(cooked.header.schema_id) || !reader.text(cooked.header.catalog_id) ||
      !reader.text(cooked.header.root_origin_id) || !reader.text(cooked.header.x5_gameplay_meaning) ||
      !reader.u16(cooked.header.schema_generation) || !reader.u32(cooked.header.content_generation) ||
      !reader.u8(cooked.header.dimension)) return AdmissionStatus::CanonicalMalformed;
  for (auto& axis : cooked.header.axis_ids) if (!reader.text(axis)) return AdmissionStatus::CanonicalMalformed;
  std::uint8_t linear = 0U;
  if (!reader.u8(cooked.header.budget.max_entries) || !reader.u8(cooked.header.budget.max_references_per_entry) ||
      !reader.u8(cooked.header.budget.max_active_actors) || !reader.u8(cooked.header.budget.max_active_tells) ||
      !reader.u8(linear) || linear > 1U || !reader.u32(cooked.header.parent.content_generation) ||
      !reader.u64(cooked.header.parent.catalog_digest) || !reader.u32(cooked.header.parent.canonical_size) ||
      !reader.u8(cooked.entry_count) || cooked.entry_count > kMaximumEntries) return AdmissionStatus::CanonicalMalformed;
  cooked.header.budget.linear_admission = linear == 1U;
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) {
    auto& entry = cooked.entries[index];
    std::uint8_t category = 0U;
    std::uint32_t semantic = 0U;
    if (!reader.text(entry.id) || !reader.text(entry.origin_id) || !reader.u8(category) || !reader.u32(semantic) ||
        !reader.u8(entry.reference_count) || entry.reference_count > kMaximumReferencesPerEntry) return AdmissionStatus::CanonicalMalformed;
    entry.category = static_cast<EntryCategory>(category); entry.semantic = static_cast<Semantic>(semantic);
    for (std::size_t ref = 0U; ref < entry.reference_count; ++ref) {
      std::uint8_t expected = 0U;
      if (!reader.text(entry.references[ref].id) || !reader.u8(expected)) return AdmissionStatus::CanonicalMalformed;
      entry.references[ref].expected_category = static_cast<EntryCategory>(expected);
    }
  }
  return reader.complete() ? AdmissionStatus::Valid : AdmissionStatus::CanonicalMalformed;
}

std::uint64_t canonical_digest(const CanonicalBytes& bytes) noexcept {
  if (bytes.size == 0U || bytes.size > bytes.bytes.size()) return 0U;
  std::uint64_t digest = 14695981039346656037ULL;
  for (std::size_t index = 0U; index < bytes.size; ++index) { digest ^= std::to_integer<std::uint8_t>(bytes.bytes[index]); digest *= 1099511628211ULL; }
  return digest;
}

bool full_byte_equal(const CanonicalBytes& left, const CanonicalBytes& right) noexcept {
  if (left.size != right.size) return false;
  return std::equal(left.bytes.begin(), left.bytes.begin() + left.size, right.bytes.begin());
}

CookedOverlay make_d5_product_overlay() noexcept {
  CookedOverlay cooked{};
  (void)set_text(cooked.header.schema_id, kSchema); (void)set_text(cooked.header.catalog_id, "catalog.d5.resonant-ward.2");
  (void)set_text(cooked.header.root_origin_id, "origin.latticewake.d5"); (void)set_text(cooked.header.x5_gameplay_meaning, kX5Meaning);
  cooked.header.schema_generation = 2U; cooked.header.content_generation = 2U; cooked.header.dimension = 5U;
  for (std::size_t index = 0U; index < kD5Axes.size(); ++index) (void)set_text(cooked.header.axis_ids[index], kD5Axes[index]);
  cooked.header.budget = {.max_entries = 96U, .max_references_per_entry = 16U, .max_active_actors = 8U, .max_active_tells = 8U, .linear_admission = true};
  // The concrete D4 pin is bound by make_d5_receipt() after an admitted parent is supplied.
  fixture_entry(cooked, EntryCategory::Catalog, "catalog.d5.resonant-ward.2", Semantic::DeclarativeOnly);
  fixture_entry(cooked, EntryCategory::Origin, "origin.latticewake.d5", Semantic::DeclarativeOnly);
  fixture_entry(cooked, EntryCategory::Lore, "lore.d5.resonant-ward", Semantic::DeclarativeOnly, {{"faction.resonant-wardens", EntryCategory::Faction}});
  fixture_entry(cooked, EntryCategory::Faction, "faction.resonant-wardens", Semantic::DeclarativeOnly, {{"lore.d5.resonant-ward", EntryCategory::Lore}});
  // This is the admitted semantic skeleton of the false-witness arc.  The
  // longer enemy-codex prose remains proposal-only; gameplay authority needs
  // only original stable identities, explicit counterplay/accessibility
  // semantics, and a closed reference graph.  Presentation localizes those
  // identities without becoming a second narrative authority.
  fixture_entry(cooked, EntryCategory::Lore, "lore.kindly-null-false-witness", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::AccessibilityCue,
                {{"faction.gloam-concord", EntryCategory::Faction}, {"tell.null-witness", EntryCategory::Tell}, {"echo.kindly-null-whisper", EntryCategory::Echo}});
  fixture_entry(cooked, EntryCategory::Faction, "faction.gloam-concord", Semantic::DeclarativeOnly | Semantic::Counterplay,
                {{"lore.kindly-null-false-witness", EntryCategory::Lore}});
  fixture_entry(cooked, EntryCategory::Tell, "tell.d5.route-lattice", Semantic::DeclarativeOnly | Semantic::AccessibilityCue);
  fixture_entry(cooked, EntryCategory::Tell, "tell.d5.warden-strike", Semantic::DeclarativeOnly | Semantic::AccessibilityCue);
  fixture_entry(cooked, EntryCategory::Tell, "tell.null-witness", Semantic::DeclarativeOnly | Semantic::AccessibilityCue | Semantic::Counterplay);
  fixture_entry(cooked, EntryCategory::Fallback, "fallback.d5.route-hold", Semantic::DeclarativeOnly | Semantic::Fallback | Semantic::BoundedAi);
  fixture_entry(cooked, EntryCategory::Ability, "ability.d5.route-hum", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback, {{"fallback.d5.route-hold", EntryCategory::Fallback}, {"tell.d5.route-lattice", EntryCategory::Tell}});
  fixture_entry(cooked, EntryCategory::Consumable, "consumable.d5.anchor-salve", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback, {{"fallback.d5.route-hold", EntryCategory::Fallback}, {"tell.d5.route-lattice", EntryCategory::Tell}});
  fixture_entry(cooked, EntryCategory::Season, "season.d5.first-resonance", Semantic::DeclarativeOnly | Semantic::Seasonal);
  fixture_entry(cooked, EntryCategory::Season, "season.d5.still-vigil", Semantic::DeclarativeOnly | Semantic::Seasonal);
  fixture_entry(cooked, EntryCategory::World, "world.d5.resonant-ward", Semantic::DeclarativeOnly | Semantic::D5AxisSemantics | Semantic::Seasonal, {{"season.d5.first-resonance", EntryCategory::Season}, {"season.d5.still-vigil", EntryCategory::Season}, {"faction.resonant-wardens", EntryCategory::Faction}});
  fixture_entry(cooked, EntryCategory::Route, "route.d5.helix-crossing", Semantic::DeclarativeOnly | Semantic::D5AxisSemantics | Semantic::RoutePreview | Semantic::AccessibilityCue | Semantic::Fallback, {{"tell.d5.route-lattice", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}});
  fixture_entry(cooked, EntryCategory::Route, "route.d5.shelter-arc", Semantic::DeclarativeOnly | Semantic::D5AxisSemantics | Semantic::RoutePreview | Semantic::AccessibilityCue | Semantic::Fallback, {{"tell.d5.route-lattice", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}});
  fixture_entry(cooked, EntryCategory::Fountain, "fountain.d5.resonance-well", Semantic::DeclarativeOnly | Semantic::AccessibilityCue | Semantic::Fallback, {{"tell.d5.route-lattice", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}});
  fixture_entry(cooked, EntryCategory::Champion, "champion.d5.ora-warden", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi, {{"tell.d5.route-lattice", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}, {"ability.d5.route-hum", EntryCategory::Ability}});
  fixture_entry(cooked, EntryCategory::Champion, "champion.d5.vesper-cartographer", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi, {{"tell.d5.route-lattice", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}, {"consumable.d5.anchor-salve", EntryCategory::Consumable}});
  fixture_entry(cooked, EntryCategory::Echo, "echo.d5.resonance-hunter", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi, {{"tell.d5.warden-strike", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}});
  fixture_entry(cooked, EntryCategory::Echo, "echo.kindly-null-whisper", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi,
                {{"tell.null-witness", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}, {"lore.kindly-null-false-witness", EntryCategory::Lore}});
  fixture_entry(cooked, EntryCategory::Boss, "boss.d5.resonance-warden", Semantic::DeclarativeOnly | Semantic::Counterplay | Semantic::Fallback | Semantic::BoundedAi | Semantic::BossPhases, {{"tell.d5.warden-strike", EntryCategory::Tell}, {"fallback.d5.route-hold", EntryCategory::Fallback}, {"route.d5.helix-crossing", EntryCategory::Route}, {"route.d5.shelter-arc", EntryCategory::Route}});
  fixture_entry(cooked, EntryCategory::Aftermath, "aftermath.d5.bind-the-ward", Semantic::DeclarativeOnly | Semantic::ExplicitAftermathChoice, {{"boss.d5.resonance-warden", EntryCategory::Boss}, {"faction.resonant-wardens", EntryCategory::Faction}});
  fixture_entry(cooked, EntryCategory::Aftermath, "aftermath.d5.release-the-ward", Semantic::DeclarativeOnly | Semantic::ExplicitAftermathChoice, {{"boss.d5.resonance-warden", EntryCategory::Boss}, {"faction.resonant-wardens", EntryCategory::Faction}});
  return cooked;
}

CookedOverlay make_d5_fixture() noexcept { return make_d5_product_overlay(); }

}  // namespace latticewake::content::overlay_v2
