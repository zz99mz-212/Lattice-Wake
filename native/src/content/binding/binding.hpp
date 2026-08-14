#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "content/catalog/catalog.hpp"

// Immutable setup-time interpretation of an admitted cooked catalog.  This
// does not load authored JSON, execute content, or own simulation state.  It
// resolves the current D4 semantic roles from stable identities and typed
// catalog references so bootstrap, simulation, AI, and presentation can
// consume the same bounded image without composing identities independently.
namespace latticewake::content::binding {

constexpr std::uint32_t kBindingContractVersion = 1U;
constexpr std::size_t kMaximumBoundRoleEntries = 48U;
constexpr std::size_t kMaximumBindingCanonicalBytes = 60U * 1024U;
constexpr std::size_t kSealedMechanicsSpecDigestBytes = 32U;

// SHA-256 of docs/clean-room/mechanics/latticewake-d4-vertical-slice-v1.md.
// The specification remains requirements-only; this pin identifies the rules
// this setup-time interpretation was written against, not executable content.
constexpr std::array<std::uint8_t, kSealedMechanicsSpecDigestBytes>
    kD4SealedMechanicsSpecDigest = {
        0x20U, 0x6eU, 0xf6U, 0xf2U, 0x57U, 0x62U, 0x57U, 0xb3U,
        0xcdU, 0x53U, 0xd9U, 0x90U, 0x9bU, 0x46U, 0x96U, 0x17U,
        0xabU, 0xcbU, 0x66U, 0x71U, 0x26U, 0x5eU, 0xf1U, 0xc2U,
        0xd4U, 0x6fU, 0x07U, 0xebU, 0x8bU, 0xe7U, 0xe0U, 0x75U,
};

enum class Dimension : std::uint8_t { D4 = 4U, D5 = 5U };

enum class RuntimeSelection : std::uint8_t { D4 = 4U, D5 = 5U };

enum class SemanticRole : std::uint8_t {
  Player,
  AlliedChampion,
  Ghost,
  EnemyChampion,
  Boss,
  AbilityQ,
  AbilityW,
  AbilityE,
  AbilityR,
  ConsumableD,
  ConsumableF,
  Season,
  Weather,
  Quest,
  Fountain,
  Portal,
  Tell,
};

enum class Feature : std::uint8_t {
  Player,
  AlliedChampions,
  Ghosts,
  EnemyChampions,
  Bosses,
  AbilityQ,
  AbilityW,
  AbilityE,
  AbilityR,
  ConsumableD,
  ConsumableF,
  Seasons,
  Weather,
  Quests,
  Fountains,
  Portals,
  AccessibleTells,
  Count,
};

constexpr std::size_t kFeatureCount = static_cast<std::size_t>(Feature::Count);

enum class DormantReason : std::uint8_t {
  None = 0,
  NotAuthoredForD4,
  D5CandidateNotCooked,
  D5RequiresMigrationAndMandatoryAxisAdmission,
};

enum class BindStatus : std::uint8_t {
  Valid = 0,
  NullCatalog,
  ForeignReceipt,
  StaleReceipt,
  CanonicalEncodingRejected,
  CanonicalBytesMismatch,
  BindingImageTooLarge,
  DuplicateIdentity,
  DuplicateRoleEntry,
  MissingEntry,
  WrongCategory,
  MissingTypedReference,
  InaccessibleTell,
  MissingDeterministicFallback,
  PartialOptionalCapability,
  UnsupportedActionMapping,
  D5CandidateCannotBeRuntime,
};

struct CatalogReceipt final {
  std::uint32_t contract_version = kBindingContractVersion;
  std::uint64_t catalog_digest = 0U;
  std::uint32_t content_generation = 0U;
  catalog::CanonicalBytes canonical{};
};

struct RoleBinding final {
  SemanticRole role = SemanticRole::Player;
  catalog::EntryCategory category = catalog::EntryCategory::Unknown;
  std::uint8_t entry = 0xffU;
};

struct FeatureCapability final {
  Feature feature = Feature::Player;
  bool available = false;
  DormantReason dormant_reason = DormantReason::None;
};

// The direct relationships selected as semantic requirements.  The complete
// transitive closure is represented separately by `closure_entries`; this
// receipt makes the required typed edges individually auditable.
struct RelationshipReceipt final {
  std::uint8_t source_entry = 0xffU;
  std::uint8_t target_entry = 0xffU;
};

constexpr std::size_t kMaximumRequiredRelationships = 48U;

struct DependencyClosureReceipt final {
  std::uint16_t examined_entries = 0U;
  std::uint16_t examined_references = 0U;
  std::uint16_t closure_entry_count = 0U;
  std::uint16_t required_relationship_count = 0U;
  std::array<std::uint64_t, 2U> closure_entries{};
  std::array<RelationshipReceipt, kMaximumRequiredRelationships>
      required_relationships{};
  std::uint64_t closure_digest = 0U;
};

struct BindingImage final {
  std::uint32_t contract_version = kBindingContractVersion;
  Dimension dimension = Dimension::D4;
  bool runtime_admissible = false;
  std::uint64_t catalog_digest = 0U;
  std::uint32_t content_generation = 0U;
  std::uint32_t canonical_bytes = 0U;
  std::array<std::uint8_t, kSealedMechanicsSpecDigestBytes>
      sealed_mechanics_spec_digest{};
  std::array<std::byte, kMaximumBindingCanonicalBytes> canonical{};
  std::uint8_t role_count = 0U;
  std::array<RoleBinding, kMaximumBoundRoleEntries> roles{};
  std::array<FeatureCapability, kFeatureCount> capabilities{};
  DependencyClosureReceipt closure{};
};

static_assert(
    sizeof(BindingImage) <= 64U * 1024U,
    "a binding image must remain within the fixed 64 KiB setup budget");

struct BindingRequest final {
  const catalog::Catalog *catalog = nullptr;
  CatalogReceipt receipt{};
  RuntimeSelection runtime_selection = RuntimeSelection::D4;
};

struct BindingResult final {
  BindStatus status = BindStatus::NullCatalog;
  std::uint32_t examined_entries = 0U;
  std::uint32_t examined_references = 0U;
  BindingImage d4{};
  BindingImage d5{};
};

// Complexity is O(entries + references) after the catalog's own immutable
// lookup indexes are admitted.  No allocation, I/O, JSON parsing, tick work,
// or mutation occurs.  On failure `d4` and `d5` remain zeroed candidate images.
[[nodiscard]] BindingResult bind(const BindingRequest &request) noexcept;

} // namespace latticewake::content::binding
