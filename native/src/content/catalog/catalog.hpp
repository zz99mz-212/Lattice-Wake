#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// Immutable, cooked content consumer.  This is deliberately not a JSON
// parser, a script host, or simulation state: the content cooker is the only
// future producer of CookedCatalog and the deterministic simulation remains
// the authority that resolves legal intents.
namespace latticewake::content::catalog {

constexpr std::size_t kMaximumEntries = 96;
constexpr std::size_t kMaximumReferencesPerEntry = 32;
constexpr std::size_t kMaximumIdBytes = 95;
// Admitted references are compact indexes, so 64 KiB is well above the
// maximum canonical encoding while keeping digest scratch below the resident
// catalog transport budget.
constexpr std::size_t kMaximumCanonicalBytes = 64U * 1024U;

enum class EntryCategory : std::uint8_t {
  Catalog,
  Origin,
  LoreRecord,
  Faction,
  World,
  Season,
  ClimateZone,
  Weather,
  TraversalRule,
  Anchor,
  Ability,
  Consumable,
  FallbackPolicy,
  Champion,
  Ghost,
  Boss,
  Encounter,
  Quest,
  Tell,
  Count,
  Unknown = 0xffU,
};

enum class Semantic : std::uint32_t {
  None = 0U,
  DeclarativeOnly = 1U << 0U,
  D4AxesAndPlanes = 1U << 1U,
  D4Traversal = 1U << 2U,
  CounterplayAndPreview = 1U << 3U,
  AllControlSlots = 1U << 4U,
  AccessibleTell = 1U << 5U,
  BoundedAiAndFallback = 1U << 6U,
  WeatherSeasonLinked = 1U << 7U,
  CausalQuest = 1U << 8U,
  PerformanceCap = 1U << 9U,
  LegalIntentBoundary = 1U << 10U,
};

constexpr Semantic operator|(Semantic left, Semantic right) noexcept {
  return static_cast<Semantic>(static_cast<std::uint32_t>(left) |
                               static_cast<std::uint32_t>(right));
}

constexpr bool has_all(Semantic value, Semantic required) noexcept {
  return (static_cast<std::uint32_t>(value) & static_cast<std::uint32_t>(required)) ==
         static_cast<std::uint32_t>(required);
}

struct FixedText {
  std::array<char, kMaximumIdBytes + 1U> bytes{};
  std::uint8_t size = 0;

  [[nodiscard]] std::string_view view() const noexcept {
    return {bytes.data(), size};
  }

  friend constexpr bool operator==(const FixedText&, const FixedText&) = default;
};

struct CookedReference {
  FixedText id{};
  EntryCategory expected_category = EntryCategory::Unknown;
};

// Every field is plain data and zero-initialized.  Entries and references past
// their count must remain all-zero; admission rejects dirty unused capacity.
struct CookedEntry {
  FixedText id{};
  FixedText origin_id{};
  EntryCategory category = EntryCategory::Unknown;
  Semantic semantic = Semantic::None;
  std::uint8_t reference_count = 0;
  std::array<CookedReference, kMaximumReferencesPerEntry> references{};
};

struct ResourceBudget {
  std::uint8_t max_entries = 0;
  std::uint8_t max_references_per_entry = 0;
  std::uint8_t max_active_actors = 0;
  std::uint8_t max_active_weather_events = 0;
  std::uint8_t max_active_tells = 0;
  bool linear_admission = false;
};

struct CookedHeader {
  FixedText schema_id{};
  FixedText catalog_id{};
  FixedText root_origin_id{};
  std::uint16_t schema_generation = 0;
  std::uint32_t content_generation = 0;
  std::uint32_t parent_content_generation = 0;
  std::uint64_t parent_catalog_digest = 0;
  std::uint8_t dimension = 0;
  std::array<FixedText, 4> axis_ids{};
  std::array<FixedText, 6> plane_ids{};
  ResourceBudget budget{};
};

struct CookedCatalog {
  CookedHeader header{};
  std::uint8_t entry_count = 0;
  std::array<CookedEntry, kMaximumEntries> entries{};
};

struct AdmittedEntry {
  FixedText id{};
  FixedText origin_id{};
  EntryCategory category = EntryCategory::Unknown;
  Semantic semantic = Semantic::None;
  std::uint8_t reference_count = 0;
  std::array<std::uint8_t, kMaximumReferencesPerEntry> references{};
};

// Read-only after admit().  It owns its compact index/string storage, has no
// allocator, and concurrent lookup is safe once publication is synchronized by
// the composing runtime.
struct Catalog {
  CookedHeader header{};
  std::uint8_t entry_count = 0;
  std::array<AdmittedEntry, kMaximumEntries> entries{};
  std::array<std::uint8_t, kMaximumEntries> by_identity{};
  std::array<std::uint8_t, kMaximumEntries> by_category_then_identity{};
};

struct CanonicalBytes {
  std::array<std::byte, kMaximumCanonicalBytes> bytes{};
  std::size_t size = 0;
};

enum class AdmissionStatus : std::uint8_t {
  Valid = 0,
  InvalidSchema,
  InvalidGenerationChain,
  InvalidHeader,
  InvalidBudget,
  EntryBudgetExceeded,
  UnknownCategory,
  MissingCategory,
  MalformedText,
  DirtyUnusedEntry,
  DirtyUnusedReference,
  DuplicateIdentity,
  DuplicateReference,
  CatalogIdentityMismatch,
  MissingOrigin,
  OriginCategoryMismatch,
  MissingReference,
  ReferenceCategoryMismatch,
  UnknownSemantic,
  MissingDeclarativeOnly,
  MissingD4Contract,
  MissingTraversalContract,
  MissingControlSlots,
  MissingAccessibilityContract,
  MissingAiContract,
  MissingWeatherContract,
  MissingCausalQuest,
  MissingPerformanceCap,
  CanonicalOverflow,
};

[[nodiscard]] bool set_text(FixedText& destination, std::string_view source) noexcept;
[[nodiscard]] bool is_zeroed(const FixedText& value) noexcept;
[[nodiscard]] AdmissionStatus admit(const CookedCatalog& cooked, Catalog& admitted) noexcept;
[[nodiscard]] const AdmittedEntry* find(const Catalog& catalog,
                                         std::string_view stable_id) noexcept;
[[nodiscard]] const AdmittedEntry* find(const Catalog& catalog, EntryCategory category,
                                         std::string_view stable_id) noexcept;
[[nodiscard]] AdmissionStatus encode_canonical(const Catalog& catalog,
                                                CanonicalBytes& destination) noexcept;
[[nodiscard]] std::uint64_t canonical_digest(const CanonicalBytes& bytes) noexcept;
[[nodiscard]] bool full_byte_equal(const CanonicalBytes& left,
                                   const CanonicalBytes& right) noexcept;

}  // namespace latticewake::content::catalog
