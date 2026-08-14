#include "content/catalog/d4_fixture.hpp"

#include <initializer_list>

namespace latticewake::content::catalog {
namespace {

void reference(CookedReference& destination, std::string_view id,
               EntryCategory category) noexcept {
  (void)set_text(destination.id, id);
  destination.expected_category = category;
}

void entry(CookedCatalog& catalog, EntryCategory category, std::string_view id,
           Semantic semantic,
           std::initializer_list<std::pair<std::string_view, EntryCategory>> references = {}) noexcept {
  auto& destination = catalog.entries[catalog.entry_count++];
  (void)set_text(destination.id, id);
  (void)set_text(destination.origin_id, "origin.repository-original");
  destination.category = category;
  destination.semantic = semantic;
  for (const auto& [reference_id, expected_category] : references) {
    reference(destination.references[destination.reference_count++], reference_id, expected_category);
  }
}

}  // namespace

CookedCatalog make_d4_fixture() noexcept {
  CookedCatalog catalog{};
  (void)set_text(catalog.header.schema_id, "latticewake/content-catalog/v1");
  (void)set_text(catalog.header.catalog_id, "catalog.slice-d4.1");
  (void)set_text(catalog.header.root_origin_id, "origin.repository-original");
  catalog.header.schema_generation = 1;
  catalog.header.content_generation = 1;
  catalog.header.dimension = 4;
  for (std::size_t index = 0; index < catalog.header.axis_ids.size(); ++index) {
    (void)set_text(catalog.header.axis_ids[index], std::array<std::string_view, 4>{"x1", "x2", "x3", "x4"}[index]);
  }
  constexpr std::array<std::string_view, 6> planes = {
      "x1-x2", "x1-x3", "x1-x4", "x2-x3", "x2-x4", "x3-x4"};
  for (std::size_t index = 0; index < planes.size(); ++index) (void)set_text(catalog.header.plane_ids[index], planes[index]);
  catalog.header.budget = {.max_entries = 96, .max_references_per_entry = 32,
                           .max_active_actors = 4, .max_active_weather_events = 1,
                           .max_active_tells = 8, .linear_admission = true};

  entry(catalog, EntryCategory::Catalog, "catalog.slice-d4.1", Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Origin, "origin.repository-original", Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::LoreRecord, "lore.route-song-fracture", Semantic::DeclarativeOnly,
        {{"faction.route-song", EntryCategory::Faction}});
  entry(catalog, EntryCategory::LoreRecord, "lore.unmoored-evacuation", Semantic::DeclarativeOnly,
        {{"faction.unmoored-court", EntryCategory::Faction}});
  entry(catalog, EntryCategory::LoreRecord, "lore.echo-trail-debt", Semantic::DeclarativeOnly,
        {{"faction.route-song", EntryCategory::Faction}});
  entry(catalog, EntryCategory::LoreRecord, "lore.garden-heart-order", Semantic::DeclarativeOnly,
        {{"faction.unmoored-court", EntryCategory::Faction}});
  entry(catalog, EntryCategory::LoreRecord, "lore.foldwardens-vow", Semantic::DeclarativeOnly,
        {{"faction.foldwardens", EntryCategory::Faction}});
  entry(catalog, EntryCategory::LoreRecord, "lore.prism-court-decree", Semantic::DeclarativeOnly,
        {{"faction.prism-court", EntryCategory::Faction}});
  entry(catalog, EntryCategory::Faction, "faction.route-song", Semantic::DeclarativeOnly,
        {{"lore.route-song-fracture", EntryCategory::LoreRecord}});
  entry(catalog, EntryCategory::Faction, "faction.unmoored-court", Semantic::DeclarativeOnly,
        {{"lore.unmoored-evacuation", EntryCategory::LoreRecord}});
  entry(catalog, EntryCategory::Faction, "faction.foldwardens", Semantic::DeclarativeOnly,
        {{"lore.foldwardens-vow", EntryCategory::LoreRecord}});
  entry(catalog, EntryCategory::Faction, "faction.prism-court", Semantic::DeclarativeOnly,
        {{"lore.prism-court-decree", EntryCategory::LoreRecord}});
  entry(catalog, EntryCategory::World, "world.d4.lattice-garden", Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::WeatherSeasonLinked,
        {{"anchor.garden-heart", EntryCategory::Anchor}, {"faction.foldwardens", EntryCategory::Faction}, {"faction.prism-court", EntryCategory::Faction}, {"faction.route-song", EntryCategory::Faction}, {"faction.unmoored-court", EntryCategory::Faction}, {"season.drift", EntryCategory::Season}, {"season.glare", EntryCategory::Season}, {"season.quiet", EntryCategory::Season}, {"season.sprout", EntryCategory::Season}, {"tell.weather.counterfold-hail", EntryCategory::Tell}, {"tell.weather.echo-dust", EntryCategory::Tell}, {"tell.weather.glass-rain", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"zone.fold-grove", EntryCategory::ClimateZone}, {"zone.fountain-ring", EntryCategory::ClimateZone}});
  entry(catalog, EntryCategory::Season, "season.sprout", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Season, "season.glare", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Season, "season.drift", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Season, "season.quiet", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::ClimateZone, "zone.fountain-ring", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::ClimateZone, "zone.fold-grove", Semantic::DeclarativeOnly,
        {{"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Weather, "weather.glass-rain", Semantic::CounterplayAndPreview | Semantic::DeclarativeOnly | Semantic::PerformanceCap | Semantic::WeatherSeasonLinked,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"season.drift", EntryCategory::Season}, {"season.glare", EntryCategory::Season}, {"tell.weather.glass-rain", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"world.d4.lattice-garden", EntryCategory::World}, {"zone.fold-grove", EntryCategory::ClimateZone}});
  entry(catalog, EntryCategory::Weather, "weather.echo-dust", Semantic::CounterplayAndPreview | Semantic::DeclarativeOnly | Semantic::PerformanceCap | Semantic::WeatherSeasonLinked,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"season.quiet", EntryCategory::Season}, {"tell.weather.echo-dust", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"world.d4.lattice-garden", EntryCategory::World}, {"zone.fold-grove", EntryCategory::ClimateZone}});
  entry(catalog, EntryCategory::Weather, "weather.counterfold-hail", Semantic::CounterplayAndPreview | Semantic::DeclarativeOnly | Semantic::PerformanceCap | Semantic::WeatherSeasonLinked,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"season.drift", EntryCategory::Season}, {"season.glare", EntryCategory::Season}, {"season.quiet", EntryCategory::Season}, {"tell.weather.counterfold-hail", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"world.d4.lattice-garden", EntryCategory::World}, {"zone.fold-grove", EntryCategory::ClimateZone}});
  entry(catalog, EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4", Semantic::CounterplayAndPreview | Semantic::D4Traversal | Semantic::DeclarativeOnly,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"anchor.garden-heart", EntryCategory::Anchor}, {"tell.seam.preview", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4-return", Semantic::CounterplayAndPreview | Semantic::D4Traversal | Semantic::DeclarativeOnly,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"anchor.garden-heart", EntryCategory::Anchor}, {"tell.seam.preview", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Anchor, "anchor.garden-gate", Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"faction.route-song", EntryCategory::Faction}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Anchor, "anchor.garden-heart", Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"faction.unmoored-court", EntryCategory::Faction}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Ability, "ability.pathfinder.route-pulse", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"consumable.causal-bandage", EntryCategory::Consumable}, {"fallback.pathfinder.route-pulse", EntryCategory::FallbackPolicy}, {"tell.route-pulse", EntryCategory::Tell}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ability, "ability.pathfinder.spectral-strike", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"fallback.pathfinder.spectral-strike", EntryCategory::FallbackPolicy}, {"tell.spectral-strike", EntryCategory::Tell}, {"weather.echo-dust", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ability, "ability.foldwarden.counterfold", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"fallback.foldwarden", EntryCategory::FallbackPolicy}, {"tell.foldwarden.counterfold", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ability, "ability.prism-herald.route-shear", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"consumable.foldwarden.kinetic-salve", EntryCategory::Consumable}, {"fallback.prism-herald", EntryCategory::FallbackPolicy}, {"tell.prism-herald.shear", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ability, "ability.choir-breaker.echo-lure", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"consumable.prism-court.salt", EntryCategory::Consumable}, {"fallback.choir-breaker", EntryCategory::FallbackPolicy}, {"tell.choir-breaker.lure", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Consumable, "consumable.causal-bandage", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"fallback.pathfinder.route-pulse", EntryCategory::FallbackPolicy}, {"ghost.trailseeker", EntryCategory::Ghost}, {"tell.route-pulse", EntryCategory::Tell}, {"weather.glass-rain", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Consumable, "consumable.foldwarden.kinetic-salve", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.prism-herald.route-shear", EntryCategory::Ability}, {"fallback.foldwarden", EntryCategory::FallbackPolicy}, {"ghost.counterfold", EntryCategory::Ghost}, {"tell.foldwarden.counterfold", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Consumable, "consumable.prism-court.salt", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"fallback.prism-herald", EntryCategory::FallbackPolicy}, {"ghost.choir-echo", EntryCategory::Ghost}, {"tell.prism-herald.shear", EntryCategory::Tell}, {"weather.counterfold-hail", EntryCategory::Weather}});
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.pathfinder.route-pulse", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.pathfinder.spectral-strike", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.trailseeker", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.anchor-colossus", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.foldwarden", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.prism-herald", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::FallbackPolicy, "fallback.choir-breaker", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary);
  entry(catalog, EntryCategory::Champion, "champion.pathfinder", Semantic::AllControlSlots | Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"ability.pathfinder.spectral-strike", EntryCategory::Ability}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"faction.route-song", EntryCategory::Faction}, {"fallback.pathfinder.route-pulse", EntryCategory::FallbackPolicy}, {"lore.route-song-fracture", EntryCategory::LoreRecord}, {"quest.route-song-restoration", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.echo-dust", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Champion, "champion.rival.vesper", Semantic::AllControlSlots | Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"anchor.garden-heart", EntryCategory::Anchor}, {"faction.unmoored-court", EntryCategory::Faction}, {"fallback.anchor-colossus", EntryCategory::FallbackPolicy}, {"lore.unmoored-evacuation", EntryCategory::LoreRecord}, {"quest.route-song-restoration", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.glass-rain", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Champion, "champion.foldwarden.ora", Semantic::AllControlSlots | Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"consumable.foldwarden.kinetic-salve", EntryCategory::Consumable}, {"faction.foldwardens", EntryCategory::Faction}, {"fallback.foldwarden", EntryCategory::FallbackPolicy}, {"lore.foldwardens-vow", EntryCategory::LoreRecord}, {"quest.foldwarden-oath", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Champion, "champion.enemy.prism-herald", Semantic::AllControlSlots | Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.prism-herald.route-shear", EntryCategory::Ability}, {"consumable.prism-court.salt", EntryCategory::Consumable}, {"faction.prism-court", EntryCategory::Faction}, {"fallback.prism-herald", EntryCategory::FallbackPolicy}, {"lore.prism-court-decree", EntryCategory::LoreRecord}, {"quest.prism-court-reckoning", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Champion, "champion.enemy.choir-breaker", Semantic::AllControlSlots | Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.choir-breaker.echo-lure", EntryCategory::Ability}, {"consumable.prism-court.salt", EntryCategory::Consumable}, {"faction.prism-court", EntryCategory::Faction}, {"fallback.choir-breaker", EntryCategory::FallbackPolicy}, {"lore.prism-court-decree", EntryCategory::LoreRecord}, {"quest.prism-court-reckoning", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ghost, "ghost.trailseeker", Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"anchor.garden-gate", EntryCategory::Anchor}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"fallback.trailseeker", EntryCategory::FallbackPolicy}, {"lore.echo-trail-debt", EntryCategory::LoreRecord}, {"tell.trailseeker.track", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ghost, "ghost.counterfold", Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"anchor.garden-gate", EntryCategory::Anchor}, {"fallback.prism-herald", EntryCategory::FallbackPolicy}, {"lore.prism-court-decree", EntryCategory::LoreRecord}, {"tell.weather.counterfold-hail", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Ghost, "ghost.choir-echo", Semantic::BoundedAiAndFallback | Semantic::D4AxesAndPlanes | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"fallback.choir-breaker", EntryCategory::FallbackPolicy}, {"lore.echo-trail-debt", EntryCategory::LoreRecord}, {"tell.trailseeker.track", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}});
  entry(catalog, EntryCategory::Boss, "boss.anchor-colossus", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"anchor.garden-heart", EntryCategory::Anchor}, {"fallback.anchor-colossus", EntryCategory::FallbackPolicy}, {"lore.garden-heart-order", EntryCategory::LoreRecord}, {"tell.colossus.anchor-strike", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Boss, "boss.counterfold.judge", Semantic::BoundedAiAndFallback | Semantic::DeclarativeOnly | Semantic::LegalIntentBoundary | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"anchor.garden-heart", EntryCategory::Anchor}, {"fallback.prism-herald", EntryCategory::FallbackPolicy}, {"lore.prism-court-decree", EntryCategory::LoreRecord}, {"tell.colossus.anchor-strike", EntryCategory::Tell}, {"tell.weather.counterfold-hail", EntryCategory::Tell}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Encounter, "encounter.d4.garden-first-fold", Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"boss.anchor-colossus", EntryCategory::Boss}, {"champion.pathfinder", EntryCategory::Champion}, {"champion.rival.vesper", EntryCategory::Champion}, {"ghost.trailseeker", EntryCategory::Ghost}, {"quest.route-song-restoration", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"weather.echo-dust", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Encounter, "encounter.d4.counterfold-audit", Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"boss.counterfold.judge", EntryCategory::Boss}, {"champion.enemy.prism-herald", EntryCategory::Champion}, {"champion.foldwarden.ora", EntryCategory::Champion}, {"ghost.counterfold", EntryCategory::Ghost}, {"quest.foldwarden-oath", EntryCategory::Quest}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Quest, "quest.route-song-restoration", Semantic::CausalQuest | Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"ability.pathfinder.route-pulse", EntryCategory::Ability}, {"anchor.garden-gate", EntryCategory::Anchor}, {"champion.rival.vesper", EntryCategory::Champion}, {"consumable.causal-bandage", EntryCategory::Consumable}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"weather.echo-dust", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Quest, "quest.foldwarden-oath", Semantic::CausalQuest | Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"anchor.garden-gate", EntryCategory::Anchor}, {"champion.foldwarden.ora", EntryCategory::Champion}, {"consumable.foldwarden.kinetic-salve", EntryCategory::Consumable}, {"faction.foldwardens", EntryCategory::Faction}, {"traversal.d4.garden-x1-x4-return", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.glass-rain", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Quest, "quest.prism-court-reckoning", Semantic::CausalQuest | Semantic::DeclarativeOnly | Semantic::PerformanceCap,
        {{"ability.foldwarden.counterfold", EntryCategory::Ability}, {"ability.prism-herald.route-shear", EntryCategory::Ability}, {"anchor.garden-heart", EntryCategory::Anchor}, {"champion.enemy.choir-breaker", EntryCategory::Champion}, {"champion.enemy.prism-herald", EntryCategory::Champion}, {"consumable.prism-court.salt", EntryCategory::Consumable}, {"faction.prism-court", EntryCategory::Faction}, {"traversal.d4.garden-x1-x4", EntryCategory::TraversalRule}, {"weather.counterfold-hail", EntryCategory::Weather}, {"weather.echo-dust", EntryCategory::Weather}, {"world.d4.lattice-garden", EntryCategory::World}});
  entry(catalog, EntryCategory::Tell, "tell.route-pulse", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.spectral-strike", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.seam.preview", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.trailseeker.track", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.colossus.anchor-strike", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.weather.glass-rain", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.weather.echo-dust", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.foldwarden.counterfold", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.prism-herald.shear", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.choir-breaker.lure", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  entry(catalog, EntryCategory::Tell, "tell.weather.counterfold-hail", Semantic::AccessibleTell | Semantic::DeclarativeOnly);
  return catalog;
}

}  // namespace latticewake::content::catalog
