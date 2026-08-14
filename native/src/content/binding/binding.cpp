#include "content/binding/binding.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace latticewake::content::binding {
namespace {

using catalog::AdmittedEntry;
using catalog::Catalog;
using catalog::EntryCategory;

constexpr std::uint8_t kNoEntry = 0xffU;
constexpr std::size_t kIdentityTableSize = 193U;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct RequiredEntry final {
  SemanticRole role;
  Feature feature;
  EntryCategory category;
  std::string_view identity;
};

struct RequiredRelationship final {
  EntryCategory source_category;
  std::string_view source;
  EntryCategory target_category;
  std::string_view target;
  bool fallback = false;
};

// D4's playable base is intentionally smaller than the catalog: Pathfinder's
// Q/W/D kit, Ora, Vesper, Trailseeker, and the Anchor Colossus are mandatory.
// Prism/Choir is a single all-or-nothing post-slice capability below.
constexpr std::array<RequiredEntry, 26U> kBaseEntries = {{
    {SemanticRole::Player, Feature::Player, EntryCategory::Champion,
     "champion.pathfinder"},
    {SemanticRole::AlliedChampion, Feature::AlliedChampions,
     EntryCategory::Champion, "champion.foldwarden.ora"},
    {SemanticRole::EnemyChampion, Feature::Player, EntryCategory::Champion,
     "champion.rival.vesper"},
    {SemanticRole::Ghost, Feature::Ghosts, EntryCategory::Ghost,
     "ghost.trailseeker"},
    {SemanticRole::Boss, Feature::Bosses, EntryCategory::Boss,
     "boss.anchor-colossus"},
    {SemanticRole::AbilityQ, Feature::AbilityQ, EntryCategory::Ability,
     "ability.pathfinder.spectral-strike"},
    {SemanticRole::AbilityW, Feature::AbilityW, EntryCategory::Ability,
     "ability.pathfinder.route-pulse"},
    {SemanticRole::ConsumableD, Feature::ConsumableD, EntryCategory::Consumable,
     "consumable.causal-bandage"},
    {SemanticRole::Season, Feature::Seasons, EntryCategory::Season,
     "season.sprout"},
    {SemanticRole::Season, Feature::Seasons, EntryCategory::Season,
     "season.glare"},
    {SemanticRole::Season, Feature::Seasons, EntryCategory::Season,
     "season.drift"},
    {SemanticRole::Season, Feature::Seasons, EntryCategory::Season,
     "season.quiet"},
    {SemanticRole::Weather, Feature::Weather, EntryCategory::Weather,
     "weather.glass-rain"},
    {SemanticRole::Weather, Feature::Weather, EntryCategory::Weather,
     "weather.echo-dust"},
    {SemanticRole::Weather, Feature::Weather, EntryCategory::Weather,
     "weather.counterfold-hail"},
    {SemanticRole::Quest, Feature::Quests, EntryCategory::Quest,
     "quest.route-song-restoration"},
    {SemanticRole::Quest, Feature::Quests, EntryCategory::Quest,
     "quest.foldwarden-oath"},
    {SemanticRole::Fountain, Feature::Fountains, EntryCategory::Anchor,
     "anchor.garden-gate"},
    {SemanticRole::Portal, Feature::Portals, EntryCategory::TraversalRule,
     "traversal.d4.garden-x1-x4"},
    {SemanticRole::Portal, Feature::Portals, EntryCategory::TraversalRule,
     "traversal.d4.garden-x1-x4-return"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.route-pulse"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.spectral-strike"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.seam.preview"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.trailseeker.track"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.colossus.anchor-strike"},
    {SemanticRole::Tell, Feature::AccessibleTells, EntryCategory::Tell,
     "tell.foldwarden.counterfold"},
}};

constexpr std::array<RequiredEntry, 7U> kOptionalPrismChoirEntries = {{
    {SemanticRole::EnemyChampion, Feature::EnemyChampions,
     EntryCategory::Champion, "champion.enemy.prism-herald"},
    {SemanticRole::EnemyChampion, Feature::EnemyChampions,
     EntryCategory::Champion, "champion.enemy.choir-breaker"},
    {SemanticRole::AbilityE, Feature::EnemyChampions, EntryCategory::Ability,
     "ability.prism-herald.route-shear"},
    {SemanticRole::AbilityR, Feature::EnemyChampions, EntryCategory::Ability,
     "ability.choir-breaker.echo-lure"},
    {SemanticRole::ConsumableF, Feature::EnemyChampions,
     EntryCategory::Consumable, "consumable.prism-court.salt"},
    {SemanticRole::Tell, Feature::EnemyChampions, EntryCategory::Tell,
     "tell.prism-herald.shear"},
    {SemanticRole::Tell, Feature::EnemyChampions, EntryCategory::Tell,
     "tell.choir-breaker.lure"},
}};

constexpr std::array<RequiredRelationship, 32U> kBaseRelationships = {{
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Ability,
     "ability.pathfinder.spectral-strike"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Ability,
     "ability.pathfinder.route-pulse"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Consumable,
     "consumable.causal-bandage"},
    {EntryCategory::Champion, "champion.pathfinder",
     EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4"},
    {EntryCategory::Champion, "champion.pathfinder",
     EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4-return"},
    {EntryCategory::Ability, "ability.pathfinder.spectral-strike",
     EntryCategory::FallbackPolicy, "fallback.pathfinder.spectral-strike",
     true},
    {EntryCategory::Ability, "ability.pathfinder.spectral-strike",
     EntryCategory::Tell, "tell.spectral-strike"},
    {EntryCategory::Ability, "ability.pathfinder.route-pulse",
     EntryCategory::FallbackPolicy, "fallback.pathfinder.route-pulse", true},
    {EntryCategory::Ability, "ability.pathfinder.route-pulse",
     EntryCategory::Tell, "tell.route-pulse"},
    {EntryCategory::Consumable, "consumable.causal-bandage",
     EntryCategory::FallbackPolicy, "fallback.pathfinder.route-pulse", true},
    {EntryCategory::Champion, "champion.foldwarden.ora", EntryCategory::Ability,
     "ability.foldwarden.counterfold"},
    {EntryCategory::Champion, "champion.foldwarden.ora",
     EntryCategory::Consumable, "consumable.foldwarden.kinetic-salve"},
    {EntryCategory::Ability, "ability.foldwarden.counterfold",
     EntryCategory::FallbackPolicy, "fallback.foldwarden", true},
    {EntryCategory::Ability, "ability.foldwarden.counterfold",
     EntryCategory::Tell, "tell.foldwarden.counterfold"},
    {EntryCategory::Consumable, "consumable.foldwarden.kinetic-salve",
     EntryCategory::FallbackPolicy, "fallback.foldwarden", true},
    {EntryCategory::Champion, "champion.rival.vesper", EntryCategory::Anchor,
     "anchor.garden-heart"},
    {EntryCategory::Champion, "champion.rival.vesper",
     EntryCategory::FallbackPolicy, "fallback.anchor-colossus", true},
    {EntryCategory::Ghost, "ghost.trailseeker", EntryCategory::FallbackPolicy,
     "fallback.trailseeker", true},
    {EntryCategory::Ghost, "ghost.trailseeker", EntryCategory::Tell,
     "tell.trailseeker.track"},
    {EntryCategory::Boss, "boss.anchor-colossus", EntryCategory::FallbackPolicy,
     "fallback.anchor-colossus", true},
    {EntryCategory::Boss, "boss.anchor-colossus", EntryCategory::Tell,
     "tell.colossus.anchor-strike"},
    {EntryCategory::Season, "season.sprout", EntryCategory::World,
     "world.d4.lattice-garden"},
    {EntryCategory::Season, "season.glare", EntryCategory::World,
     "world.d4.lattice-garden"},
    {EntryCategory::Season, "season.drift", EntryCategory::World,
     "world.d4.lattice-garden"},
    {EntryCategory::Season, "season.quiet", EntryCategory::World,
     "world.d4.lattice-garden"},
    {EntryCategory::Weather, "weather.glass-rain", EntryCategory::Tell,
     "tell.weather.glass-rain"},
    {EntryCategory::Weather, "weather.echo-dust", EntryCategory::Tell,
     "tell.weather.echo-dust"},
    {EntryCategory::Weather, "weather.counterfold-hail", EntryCategory::Tell,
     "tell.weather.counterfold-hail"},
    {EntryCategory::Anchor, "anchor.garden-gate", EntryCategory::World,
     "world.d4.lattice-garden"},
    {EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4",
     EntryCategory::Tell, "tell.seam.preview"},
    {EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4-return",
     EntryCategory::Tell, "tell.seam.preview"},
    {EntryCategory::Champion, "champion.foldwarden.ora", EntryCategory::Quest,
     "quest.foldwarden-oath"},
}};

constexpr std::array<RequiredRelationship, 10U>
    kOptionalPrismChoirRelationships = {{
        {EntryCategory::Champion, "champion.enemy.prism-herald",
         EntryCategory::Ability, "ability.prism-herald.route-shear"},
        {EntryCategory::Champion, "champion.enemy.prism-herald",
         EntryCategory::Consumable, "consumable.prism-court.salt"},
        {EntryCategory::Champion, "champion.enemy.prism-herald",
         EntryCategory::FallbackPolicy, "fallback.prism-herald", true},
        {EntryCategory::Ability, "ability.prism-herald.route-shear",
         EntryCategory::FallbackPolicy, "fallback.prism-herald", true},
        {EntryCategory::Ability, "ability.prism-herald.route-shear",
         EntryCategory::Tell, "tell.prism-herald.shear"},
        {EntryCategory::Champion, "champion.enemy.choir-breaker",
         EntryCategory::Ability, "ability.choir-breaker.echo-lure"},
        {EntryCategory::Champion, "champion.enemy.choir-breaker",
         EntryCategory::Consumable, "consumable.prism-court.salt"},
        {EntryCategory::Champion, "champion.enemy.choir-breaker",
         EntryCategory::FallbackPolicy, "fallback.choir-breaker", true},
        {EntryCategory::Ability, "ability.choir-breaker.echo-lure",
         EntryCategory::FallbackPolicy, "fallback.choir-breaker", true},
        {EntryCategory::Ability, "ability.choir-breaker.echo-lure",
         EntryCategory::Tell, "tell.choir-breaker.lure"},
    }};

constexpr std::uint64_t hash_text(std::string_view text) noexcept {
  std::uint64_t value = kFnvOffset;
  for (const char character : text) {
    value ^= static_cast<std::uint8_t>(character);
    value *= kFnvPrime;
  }
  return value;
}

struct Lookup final {
  const AdmittedEntry *entry = nullptr;
  std::uint8_t index = kNoEntry;
  bool wrong_category = false;
};

[[nodiscard]] Lookup lookup(const Catalog &catalog, EntryCategory category,
                            std::string_view identity) noexcept {
  Lookup result{};
  for (std::size_t index = 0U; index < catalog.entry_count; ++index) {
    const auto &candidate = catalog.entries[index];
    if (candidate.id.view() != identity)
      continue;
    if (candidate.category != category) {
      result.wrong_category = true;
      continue;
    }
    result.entry = &candidate;
    result.index = static_cast<std::uint8_t>(index);
    return result;
  }
  return result;
}

[[nodiscard]] bool references(const AdmittedEntry &source,
                              std::uint8_t target) noexcept {
  if (source.reference_count > source.references.size())
    return false;
  for (std::size_t index = 0U; index < source.reference_count; ++index) {
    if (source.references[index] == target)
      return true;
  }
  return false;
}

void initialize_capabilities(BindingImage &image) noexcept {
  for (std::size_t index = 0U; index < image.capabilities.size(); ++index) {
    image.capabilities[index].feature = static_cast<Feature>(index);
    image.capabilities[index].available = false;
    image.capabilities[index].dormant_reason = DormantReason::NotAuthoredForD4;
  }
}

void set_available(BindingImage &image, Feature feature) noexcept {
  auto &capability = image.capabilities[static_cast<std::size_t>(feature)];
  capability.available = true;
  capability.dormant_reason = DormantReason::None;
}

[[nodiscard]] bool valid_unique_identities(const Catalog &catalog) noexcept {
  std::array<std::uint8_t, kIdentityTableSize> table{};
  table.fill(kNoEntry);
  for (std::size_t index = 0U; index < catalog.entry_count; ++index) {
    const auto identity = catalog.entries[index].id.view();
    if (identity.empty())
      return false;
    std::size_t slot =
        static_cast<std::size_t>(hash_text(identity) % table.size());
    for (std::size_t probe = 0U; probe < table.size(); ++probe) {
      const auto prior = table[slot];
      if (prior == kNoEntry) {
        table[slot] = static_cast<std::uint8_t>(index);
        break;
      }
      if (catalog.entries[prior].id.view() == identity)
        return false;
      slot = (slot + 1U) % table.size();
      if (probe + 1U == table.size())
        return false;
    }
  }
  return true;
}

void include_closure(const Catalog &catalog, BindingImage &image,
                     std::uint8_t seed, BindingResult &result) noexcept {
  std::array<std::uint8_t, catalog::kMaximumEntries> queue{};
  std::size_t first = 0U;
  std::size_t last = 0U;
  queue[last++] = seed;
  while (first < last) {
    const auto entry_index = queue[first++];
    if (entry_index >= catalog.entry_count)
      continue;
    const auto word = entry_index / 64U;
    const auto bit = UINT64_C(1) << (entry_index % 64U);
    if ((image.closure.closure_entries[word] & bit) != 0U)
      continue;
    const auto &entry = catalog.entries[entry_index];
    ++image.closure.examined_entries;
    ++result.examined_entries;
    image.closure.closure_entries[word] |= bit;
    for (std::size_t reference = 0U; reference < entry.reference_count;
         ++reference) {
      const auto target = entry.references[reference];
      ++image.closure.examined_references;
      ++result.examined_references;
      if (target < catalog.entry_count && last < queue.size())
        queue[last++] = target;
    }
  }
}

void finalize_closure(BindingImage &image) noexcept {
  std::uint64_t digest = kFnvOffset;
  for (const std::uint64_t word : image.closure.closure_entries) {
    for (std::uint8_t shift = 0U; shift < 64U; shift += 8U) {
      digest ^= (word >> shift) & UINT64_C(0xff);
      digest *= kFnvPrime;
    }
  }
  for (const auto &relationship : image.closure.required_relationships) {
    digest ^= relationship.source_entry;
    digest *= kFnvPrime;
    digest ^= relationship.target_entry;
    digest *= kFnvPrime;
  }
  image.closure.closure_digest = digest;
}

void fail(BindingResult &result, BindStatus status) noexcept {
  result.status = status;
  result.d4 = {};
  result.d5 = {};
}

template <std::size_t Count>
[[nodiscard]] bool bind_entries(const Catalog &catalog, BindingImage &image,
                                BindingResult &result,
                                const std::array<RequiredEntry, Count> &entries,
                                BindStatus missing_status) noexcept {
  for (const auto &requirement : entries) {
    const auto found =
        lookup(catalog, requirement.category, requirement.identity);
    if (found.entry == nullptr) {
      fail(result,
           found.wrong_category ? BindStatus::WrongCategory : missing_status);
      return false;
    }
    if (image.role_count == image.roles.size()) {
      fail(result, BindStatus::BindingImageTooLarge);
      return false;
    }
    for (std::size_t prior = 0U; prior < image.role_count; ++prior) {
      if (image.roles[prior].entry == found.index) {
        fail(result, BindStatus::DuplicateRoleEntry);
        return false;
      }
    }
    image.roles[image.role_count++] = {.role = requirement.role,
                                       .category = requirement.category,
                                       .entry = found.index};
    set_available(image, requirement.feature);
    include_closure(catalog, image, found.index, result);
  }
  return true;
}

template <std::size_t Count>
[[nodiscard]] bool bind_relationships(
    const Catalog &catalog, BindingImage &image, BindingResult &result,
    const std::array<RequiredRelationship, Count> &relationships) noexcept {
  for (const auto &requirement : relationships) {
    const auto source =
        lookup(catalog, requirement.source_category, requirement.source);
    const auto target =
        lookup(catalog, requirement.target_category, requirement.target);
    if (source.entry == nullptr || target.entry == nullptr) {
      fail(result, requirement.fallback
                       ? BindStatus::MissingDeterministicFallback
                       : BindStatus::MissingTypedReference);
      return false;
    }
    if (!references(*source.entry, target.index)) {
      fail(result, requirement.fallback
                       ? BindStatus::MissingDeterministicFallback
                       : BindStatus::MissingTypedReference);
      return false;
    }
    if (image.closure.required_relationship_count ==
        image.closure.required_relationships.size()) {
      fail(result, BindStatus::BindingImageTooLarge);
      return false;
    }
    image.closure
        .required_relationships[image.closure.required_relationship_count++] = {
        .source_entry = source.index, .target_entry = target.index};
  }
  return true;
}

[[nodiscard]] bool accessible_tells(const Catalog &catalog,
                                    const BindingImage &image) noexcept {
  for (std::size_t index = 0U; index < image.role_count; ++index) {
    const auto &binding = image.roles[index];
    if (binding.category != EntryCategory::Tell)
      continue;
    if (binding.entry >= catalog.entry_count ||
        !catalog::has_all(catalog.entries[binding.entry].semantic,
                          catalog::Semantic::AccessibleTell))
      return false;
  }
  return true;
}

} // namespace

BindingResult bind(const BindingRequest &request) noexcept {
  BindingResult result{};
  if (request.catalog == nullptr)
    return result;
  const Catalog &catalog = *request.catalog;
  if (request.runtime_selection != RuntimeSelection::D4 ||
      catalog.header.dimension != 4U ||
      catalog.header.catalog_id.view() != "catalog.slice-d4.1") {
    fail(result, BindStatus::D5CandidateCannotBeRuntime);
    return result;
  }
  if (!valid_unique_identities(catalog)) {
    fail(result, BindStatus::DuplicateIdentity);
    return result;
  }

  catalog::CanonicalBytes canonical{};
  if (catalog::encode_canonical(catalog, canonical) !=
          catalog::AdmissionStatus::Valid ||
      canonical.size == 0U) {
    fail(result, BindStatus::CanonicalEncodingRejected);
    return result;
  }
  if (canonical.size > kMaximumBindingCanonicalBytes) {
    fail(result, BindStatus::BindingImageTooLarge);
    return result;
  }
  const auto digest = catalog::canonical_digest(canonical);
  if (request.receipt.contract_version != kBindingContractVersion ||
      request.receipt.catalog_digest != digest || digest == 0U) {
    fail(result, BindStatus::ForeignReceipt);
    return result;
  }
  if (request.receipt.content_generation != catalog.header.content_generation ||
      catalog.header.content_generation == 0U) {
    fail(result, BindStatus::StaleReceipt);
    return result;
  }
  if (!catalog::full_byte_equal(canonical, request.receipt.canonical)) {
    fail(result, BindStatus::CanonicalBytesMismatch);
    return result;
  }

  BindingImage image{};
  image.contract_version = kBindingContractVersion;
  image.dimension = Dimension::D4;
  image.catalog_digest = digest;
  image.content_generation = catalog.header.content_generation;
  image.canonical_bytes = static_cast<std::uint32_t>(canonical.size);
  image.sealed_mechanics_spec_digest = kD4SealedMechanicsSpecDigest;
  for (std::size_t index = 0U; index < canonical.size; ++index)
    image.canonical[index] = canonical.bytes[index];
  initialize_capabilities(image);

  if (!bind_entries(catalog, image, result, kBaseEntries,
                    BindStatus::MissingEntry)) {
    return result;
  }
  if (!accessible_tells(catalog, image)) {
    fail(result, BindStatus::InaccessibleTell);
    return result;
  }
  if (!bind_relationships(catalog, image, result, kBaseRelationships)) {
    return result;
  }

  const bool prism_present =
      lookup(catalog, EntryCategory::Champion, "champion.enemy.prism-herald")
          .entry != nullptr;
  const bool choir_present =
      lookup(catalog, EntryCategory::Champion, "champion.enemy.choir-breaker")
          .entry != nullptr;
  if (prism_present || choir_present) {
    if (!bind_entries(catalog, image, result, kOptionalPrismChoirEntries,
                      BindStatus::PartialOptionalCapability)) {
      return result;
    }
    if (!accessible_tells(catalog, image)) {
      fail(result, BindStatus::InaccessibleTell);
      return result;
    }
    if (!bind_relationships(catalog, image, result,
                            kOptionalPrismChoirRelationships)) {
      return result;
    }
  }

  image.closure.closure_entry_count = 0U;
  for (const std::uint64_t word : image.closure.closure_entries) {
    std::uint64_t remaining = word;
    while (remaining != 0U) {
      ++image.closure.closure_entry_count;
      remaining &= remaining - 1U;
    }
  }
  finalize_closure(image);
  image.runtime_admissible = true;
  result.status = BindStatus::Valid;
  result.d4 = image;
  return result;
}

} // namespace latticewake::content::binding
