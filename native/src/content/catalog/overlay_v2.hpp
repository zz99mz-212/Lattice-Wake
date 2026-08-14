#pragma once

#include "content/catalog/catalog.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// D5 overlay v2 is an additive, immutable content contract.  It consumes an
// already-admitted D4 catalog only as evidence; neither this overlay nor its
// loader becomes simulation, progression, or world-generation authority.
namespace latticewake::content::overlay_v2 {

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_D5_PRODUCT_OVERLAY_INTERNAL_VISIBILITY \
  __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_D5_PRODUCT_OVERLAY_INTERNAL_VISIBILITY
#endif

constexpr std::size_t kMaximumEntries = 96U;
constexpr std::size_t kMaximumReferencesPerEntry = 16U;
constexpr std::size_t kMaximumIdBytes = 95U;
constexpr std::size_t kMaximumCanonicalBytes = 64U * 1024U;

enum class EntryCategory : std::uint8_t {
  Catalog,
  Origin,
  Lore,
  Faction,
  World,
  Season,
  Route,
  Fountain,
  Ability,
  Consumable,
  Fallback,
  Champion,
  Echo,
  Boss,
  Aftermath,
  Tell,
  Count,
  Unknown = 0xffU,
};

enum class Semantic : std::uint32_t {
  None = 0U,
  DeclarativeOnly = 1U << 0U,
  D5AxisSemantics = 1U << 1U,
  RoutePreview = 1U << 2U,
  AccessibilityCue = 1U << 3U,
  Counterplay = 1U << 4U,
  Fallback = 1U << 5U,
  ExplicitAftermathChoice = 1U << 6U,
  Seasonal = 1U << 7U,
  BossPhases = 1U << 8U,
  BoundedAi = 1U << 9U,
};

constexpr Semantic operator|(Semantic left, Semantic right) noexcept {
  return static_cast<Semantic>(static_cast<std::uint32_t>(left) |
                               static_cast<std::uint32_t>(right));
}

constexpr bool has_all(Semantic value, Semantic required) noexcept {
  return (static_cast<std::uint32_t>(value) & static_cast<std::uint32_t>(required)) ==
         static_cast<std::uint32_t>(required);
}

struct FixedText final {
  std::array<char, kMaximumIdBytes + 1U> bytes{};
  std::uint8_t size = 0U;

  [[nodiscard]] std::string_view view() const noexcept { return {bytes.data(), size}; }
  friend constexpr bool operator==(const FixedText&, const FixedText&) = default;
};

struct CookedReference final {
  FixedText id{};
  EntryCategory expected_category = EntryCategory::Unknown;
};

struct CookedEntry final {
  FixedText id{};
  FixedText origin_id{};
  EntryCategory category = EntryCategory::Unknown;
  Semantic semantic = Semantic::None;
  std::uint8_t reference_count = 0U;
  std::array<CookedReference, kMaximumReferencesPerEntry> references{};
};

struct ResourceBudget final {
  std::uint8_t max_entries = 0U;
  std::uint8_t max_references_per_entry = 0U;
  std::uint8_t max_active_actors = 0U;
  std::uint8_t max_active_tells = 0U;
  bool linear_admission = false;
};

// This pin names the exact D4 content head.  ParentEvidence supplies the
// matching bytes; admission recomputes them from the admitted D4 catalog.
struct D4ParentPin final {
  std::uint32_t content_generation = 0U;
  std::uint64_t catalog_digest = 0U;
  std::uint32_t canonical_size = 0U;
  friend constexpr bool operator==(const D4ParentPin&, const D4ParentPin&) = default;
};

struct D4ParentEvidence final {
  D4ParentPin pin{};
  catalog::CanonicalBytes canonical{};
};

struct CookedHeader final {
  FixedText schema_id{};
  FixedText catalog_id{};
  FixedText root_origin_id{};
  FixedText x5_gameplay_meaning{};
  std::uint16_t schema_generation = 0U;
  std::uint32_t content_generation = 0U;
  std::uint8_t dimension = 0U;
  std::array<FixedText, 5U> axis_ids{};
  ResourceBudget budget{};
  D4ParentPin parent{};
};

struct CookedOverlay final {
  CookedHeader header{};
  std::uint8_t entry_count = 0U;
  std::array<CookedEntry, kMaximumEntries> entries{};
};

struct AdmittedEntry final {
  FixedText id{};
  FixedText origin_id{};
  EntryCategory category = EntryCategory::Unknown;
  Semantic semantic = Semantic::None;
  std::uint8_t reference_count = 0U;
  std::array<std::uint8_t, kMaximumReferencesPerEntry> references{};
};

struct Overlay final {
  CookedHeader header{};
  std::uint8_t entry_count = 0U;
  std::array<AdmittedEntry, kMaximumEntries> entries{};
  std::array<std::uint8_t, kMaximumEntries> by_identity{};
};

struct CanonicalBytes final {
  std::array<std::byte, kMaximumCanonicalBytes> bytes{};
  std::size_t size = 0U;
};

enum class AdmissionStatus : std::uint8_t {
  Valid = 0U,
  InvalidSchema,
  InvalidHeader,
  InvalidBudget,
  ParentGenerationMismatch,
  ParentDigestMismatch,
  ParentSizeMismatch,
  ParentBytesMismatch,
  EntryBudgetExceeded,
  UnknownCategory,
  MissingCategory,
  MalformedText,
  RestrictedIdentity,
  DirtyUnusedEntry,
  DirtyUnusedReference,
  DuplicateIdentity,
  DuplicateReference,
  MissingOrigin,
  OriginCategoryMismatch,
  MissingReference,
  ReferenceCategoryMismatch,
  UnknownSemantic,
  MissingD5Contract,
  MissingAccessibilityContract,
  MissingCounterplayContract,
  MissingFallbackContract,
  InvalidRouteBinding,
  InvalidAftermathBinding,
  CanonicalOverflow,
  CanonicalMalformed,
};

[[nodiscard]] bool set_text(FixedText& destination, std::string_view source) noexcept;
[[nodiscard]] bool is_zeroed(const FixedText& value) noexcept;
[[nodiscard]] AdmissionStatus admit(const CookedOverlay& cooked,
                                    const catalog::Catalog& admitted_d4_parent,
                                    const D4ParentEvidence& parent_evidence,
                                    Overlay& admitted) noexcept;
[[nodiscard]] const AdmittedEntry* find(const Overlay& overlay,
                                         std::string_view stable_id) noexcept;
[[nodiscard]] AdmissionStatus encode_canonical(const CookedOverlay& cooked,
                                                CanonicalBytes& destination) noexcept;
[[nodiscard]] AdmissionStatus decode_canonical(std::span<const std::byte> source,
                                                CookedOverlay& cooked) noexcept;
[[nodiscard]] std::uint64_t canonical_digest(const CanonicalBytes& bytes) noexcept;
[[nodiscard]] bool full_byte_equal(const CanonicalBytes& left,
                                   const CanonicalBytes& right) noexcept;
// Source-authored immutable D5 product overlay. Its parent pin is supplied by
// the exact admitted D4 product catalog at composition time.
[[nodiscard]] LATTICEWAKE_D5_PRODUCT_OVERLAY_INTERNAL_VISIBILITY CookedOverlay
make_d5_product_overlay() noexcept;
// Compatibility name retained for focused catalog tests.
[[nodiscard]] CookedOverlay make_d5_fixture() noexcept;

}  // namespace latticewake::content::overlay_v2

#undef LATTICEWAKE_D5_PRODUCT_OVERLAY_INTERNAL_VISIBILITY
