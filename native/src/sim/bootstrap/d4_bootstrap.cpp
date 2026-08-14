#include "sim/bootstrap/d4_bootstrap.hpp"

#include <array>
#include <new>
#include <string_view>

#include "actors/generation/embodiment/embodiment_generator_v1.hpp"
#include "actors/population/population_lifecycle_v1.hpp"
#include "sim/actors/population/d4_population_admission_v1.hpp"
#include "sim/encounter/generation/enemy_roster_v1.hpp"

namespace latticewake::sim::bootstrap {
namespace {

using content::catalog::AdmittedEntry;
using content::catalog::Catalog;
using content::catalog::CanonicalBytes;
using content::catalog::EntryCategory;
namespace climate = gameplay::climate;
namespace contract = gameplay::climate::contract;
namespace embodiment_generation = ::latticewake::actors::generation::embodiment;
namespace population = ::latticewake::actors::population;
namespace population_admission = ::latticewake::sim::actors::population;
namespace roster_generation = ::latticewake::sim::encounter::generation;

constexpr std::uint64_t kFnvOffset = UINT64_C(1469598103934665603);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

// These numeric salts identify bootstrap-local derivation domains.  They are
// not content identities or runtime facts: every production identity below is
// read from the freshly constructed Simulation's pointer-free base-state
// export before a compact population witness is admitted.
constexpr std::uint64_t kPopulationSeedDomain = UINT64_C(0x4434504f50554c31);
constexpr std::uint64_t kWayfarerSeedDomain = UINT64_C(0x4434574159464152);
constexpr std::uint64_t kEchoSeedDomain = UINT64_C(0x44344543484f3031);

struct RequiredEntry final {
  EntryCategory category;
  std::string_view identity;
};

// This is the complete current D4 slice, not a loose category-count check.
// A content generation that replaces or removes one identity must receive a
// new bootstrap contract/table instead of accidentally selecting this slice.
constexpr std::array<RequiredEntry, kD4RequiredCatalogEntryCount> kRequiredEntries = {{
    {EntryCategory::Catalog, "catalog.slice-d4.1"},
    {EntryCategory::Origin, "origin.repository-original"},
    {EntryCategory::LoreRecord, "lore.route-song-fracture"},
    {EntryCategory::LoreRecord, "lore.unmoored-evacuation"},
    {EntryCategory::LoreRecord, "lore.echo-trail-debt"},
    {EntryCategory::LoreRecord, "lore.garden-heart-order"},
    {EntryCategory::LoreRecord, "lore.foldwardens-vow"},
    {EntryCategory::LoreRecord, "lore.prism-court-decree"},
    {EntryCategory::Faction, "faction.route-song"},
    {EntryCategory::Faction, "faction.unmoored-court"},
    {EntryCategory::Faction, "faction.foldwardens"},
    {EntryCategory::Faction, "faction.prism-court"},
    {EntryCategory::World, "world.d4.lattice-garden"},
    {EntryCategory::Season, "season.sprout"},
    {EntryCategory::Season, "season.glare"},
    {EntryCategory::Season, "season.drift"},
    {EntryCategory::Season, "season.quiet"},
    {EntryCategory::ClimateZone, "zone.fountain-ring"},
    {EntryCategory::ClimateZone, "zone.fold-grove"},
    {EntryCategory::Weather, "weather.glass-rain"},
    {EntryCategory::Weather, "weather.echo-dust"},
    {EntryCategory::Weather, "weather.counterfold-hail"},
    {EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4"},
    {EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4-return"},
    {EntryCategory::Anchor, "anchor.garden-gate"},
    {EntryCategory::Anchor, "anchor.garden-heart"},
    {EntryCategory::Ability, "ability.pathfinder.route-pulse"},
    {EntryCategory::Ability, "ability.pathfinder.spectral-strike"},
    {EntryCategory::Ability, "ability.foldwarden.counterfold"},
    {EntryCategory::Ability, "ability.prism-herald.route-shear"},
    {EntryCategory::Ability, "ability.choir-breaker.echo-lure"},
    {EntryCategory::Consumable, "consumable.causal-bandage"},
    {EntryCategory::Consumable, "consumable.foldwarden.kinetic-salve"},
    {EntryCategory::Consumable, "consumable.prism-court.salt"},
    {EntryCategory::FallbackPolicy, "fallback.pathfinder.route-pulse"},
    {EntryCategory::FallbackPolicy, "fallback.pathfinder.spectral-strike"},
    {EntryCategory::FallbackPolicy, "fallback.trailseeker"},
    {EntryCategory::FallbackPolicy, "fallback.anchor-colossus"},
    {EntryCategory::FallbackPolicy, "fallback.foldwarden"},
    {EntryCategory::FallbackPolicy, "fallback.prism-herald"},
    {EntryCategory::FallbackPolicy, "fallback.choir-breaker"},
    {EntryCategory::Champion, "champion.pathfinder"},
    {EntryCategory::Champion, "champion.rival.vesper"},
    {EntryCategory::Champion, "champion.foldwarden.ora"},
    {EntryCategory::Champion, "champion.enemy.prism-herald"},
    {EntryCategory::Champion, "champion.enemy.choir-breaker"},
    {EntryCategory::Ghost, "ghost.trailseeker"},
    {EntryCategory::Ghost, "ghost.counterfold"},
    {EntryCategory::Ghost, "ghost.choir-echo"},
    {EntryCategory::Boss, "boss.anchor-colossus"},
    {EntryCategory::Boss, "boss.counterfold.judge"},
    {EntryCategory::Encounter, "encounter.d4.garden-first-fold"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit"},
    {EntryCategory::Quest, "quest.route-song-restoration"},
    {EntryCategory::Quest, "quest.foldwarden-oath"},
    {EntryCategory::Quest, "quest.prism-court-reckoning"},
    {EntryCategory::Tell, "tell.route-pulse"},
    {EntryCategory::Tell, "tell.spectral-strike"},
    {EntryCategory::Tell, "tell.seam.preview"},
    {EntryCategory::Tell, "tell.trailseeker.track"},
    {EntryCategory::Tell, "tell.colossus.anchor-strike"},
    {EntryCategory::Tell, "tell.weather.glass-rain"},
    {EntryCategory::Tell, "tell.weather.echo-dust"},
    {EntryCategory::Tell, "tell.foldwarden.counterfold"},
    {EntryCategory::Tell, "tell.prism-herald.shear"},
    {EntryCategory::Tell, "tell.choir-breaker.lure"},
    {EntryCategory::Tell, "tell.weather.counterfold-hail"},
}};

struct RequiredRelationship final {
  EntryCategory source_category;
  std::string_view source;
  EntryCategory target_category;
  std::string_view target;
};

// These links prove the selected content has the live Pathfinder kit, weather
// disclosure, return route, and Counterfold encounter prerequisites; the
// catalog's own admission already proves every individual reference category.
constexpr std::array<RequiredRelationship, 25> kRequiredRelationships = {{
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Ability,
     "ability.pathfinder.spectral-strike"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Ability,
     "ability.pathfinder.route-pulse"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::Consumable,
     "consumable.causal-bandage"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::TraversalRule,
     "traversal.d4.garden-x1-x4"},
    {EntryCategory::Champion, "champion.pathfinder", EntryCategory::TraversalRule,
     "traversal.d4.garden-x1-x4-return"},
    {EntryCategory::Ability, "ability.pathfinder.route-pulse", EntryCategory::Tell,
     "tell.route-pulse"},
    {EntryCategory::Ability, "ability.pathfinder.spectral-strike", EntryCategory::Tell,
     "tell.spectral-strike"},
    {EntryCategory::Ability, "ability.pathfinder.spectral-strike",
     EntryCategory::FallbackPolicy, "fallback.pathfinder.spectral-strike"},
    {EntryCategory::Ability, "ability.pathfinder.route-pulse", EntryCategory::Weather,
     "weather.echo-dust"},
    {EntryCategory::Consumable, "consumable.causal-bandage",
     EntryCategory::FallbackPolicy, "fallback.pathfinder.route-pulse"},
    {EntryCategory::Weather, "weather.counterfold-hail", EntryCategory::Tell,
     "tell.weather.counterfold-hail"},
    {EntryCategory::Weather, "weather.counterfold-hail", EntryCategory::TraversalRule,
     "traversal.d4.garden-x1-x4-return"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit",
     EntryCategory::Champion, "champion.foldwarden.ora"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit",
     EntryCategory::Ghost, "ghost.counterfold"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit",
     EntryCategory::Champion, "champion.enemy.prism-herald"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit", EntryCategory::Boss,
     "boss.counterfold.judge"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit", EntryCategory::Quest,
     "quest.foldwarden-oath"},
    {EntryCategory::Encounter, "encounter.d4.counterfold-audit", EntryCategory::Weather,
     "weather.counterfold-hail"},
    {EntryCategory::Ghost, "ghost.counterfold", EntryCategory::FallbackPolicy,
     "fallback.prism-herald"},
    {EntryCategory::Boss, "boss.counterfold.judge", EntryCategory::Tell,
     "tell.colossus.anchor-strike"},
    {EntryCategory::Quest, "quest.foldwarden-oath", EntryCategory::Anchor,
     "anchor.garden-gate"},
    {EntryCategory::World, "world.d4.lattice-garden", EntryCategory::ClimateZone,
     "zone.fountain-ring"},
    {EntryCategory::World, "world.d4.lattice-garden", EntryCategory::Weather,
     "weather.counterfold-hail"},
    {EntryCategory::TraversalRule, "traversal.d4.garden-x1-x4", EntryCategory::Tell,
     "tell.seam.preview"},
    {EntryCategory::Anchor, "anchor.garden-gate", EntryCategory::World,
     "world.d4.lattice-garden"},
}};

[[nodiscard]] std::uint64_t digest(std::span<const std::byte> bytes) noexcept {
  std::uint64_t value = kFnvOffset;
  for (const std::byte byte : bytes) {
    value ^= std::to_integer<std::uint8_t>(byte);
    value *= kFnvPrime;
  }
  return value;
}

void write_u8(std::span<std::byte> output, std::size_t &cursor,
              std::uint8_t value) noexcept {
  output[cursor++] = static_cast<std::byte>(value);
}

void write_u32(std::span<std::byte> output, std::size_t &cursor,
               std::uint32_t value) noexcept {
  for (unsigned shift = 0; shift < 32U; shift += 8U)
    write_u8(output, cursor, static_cast<std::uint8_t>(value >> shift));
}

void write_u64(std::span<std::byte> output, std::size_t &cursor,
               std::uint64_t value) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U)
    write_u8(output, cursor, static_cast<std::uint8_t>(value >> shift));
}

[[nodiscard]] bool entry_references(const AdmittedEntry &source,
                                    std::uint8_t target) noexcept {
  if (source.reference_count > source.references.size()) return false;
  for (std::size_t index = 0; index < source.reference_count; ++index) {
    if (source.references[index] == target) return true;
  }
  return false;
}

[[nodiscard]] const AdmittedEntry *find_required(const Catalog &catalog,
                                                  EntryCategory category,
                                                  std::string_view identity,
                                                  std::uint8_t &index) noexcept {
  const auto *entry = content::catalog::find(catalog, category, identity);
  if (entry == nullptr) return nullptr;
  const auto candidate = static_cast<std::size_t>(entry - catalog.entries.data());
  if (candidate >= catalog.entry_count || candidate > UINT8_MAX) return nullptr;
  index = static_cast<std::uint8_t>(candidate);
  return entry;
}

[[nodiscard]] bool config_valid(const SimulationConfig &config) noexcept {
  return config.session_id != 0U && config.master_seed != 0U &&
         config.ruleset_generation != 0U &&
         config.content_compatibility_generation != 0U &&
         config.tick_pipeline_version == kTickPipelineVersion &&
         valid_d4_resident_profile(config.resident_profile) &&
         // This frozen bootstrap route admits the original two-resident D4
         // population only. MixedSeven remains schema-reserved until its
         // population, command, projection, and replay cutover is admitted.
         config.resident_profile == D4ResidentProfile::LegacyPair &&
         config.climate_setup.manifest == nullptr &&
         config.climate_setup.proposal.emitted_events.empty();
}

[[nodiscard]] D4ClimateHead climate_head(
    const contract::ClimateManifest &manifest,
    const climate::ClimateGameplayProposal &proposal) noexcept {
  return {.manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .proposal_input_digest = proposal.input_digest,
          .proposal_output_digest = proposal.output_digest,
          .proposal_universe_tick = proposal.universe_tick};
}

[[nodiscard]] contract::ClimateApplicationContext context_for(
    const contract::ClimateManifest &manifest) noexcept {
  return {.universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .universe_law_head = manifest.universe_law_head,
          .celestial_solution_head = manifest.celestial_solution_head,
          .topology_head = manifest.topology_head,
          .material_head = manifest.material_head,
          .field_head = manifest.field_head};
}

void fail(D4BootstrapResult &result, BootstrapStatus status) noexcept {
  result.receipt.status = status;
  result.binding = {};
  result.simulation_config = {};
  result.active_controls = {};
}

[[nodiscard]] const content::binding::RoleBinding *binding_role(
    const content::binding::BindingImage &binding,
    content::binding::SemanticRole role) noexcept {
  if (binding.role_count > binding.roles.size()) return nullptr;
  for (std::size_t index = 0U; index < binding.role_count; ++index) {
    if (binding.roles[index].role == role) return &binding.roles[index];
  }
  return nullptr;
}

[[nodiscard]] bool valid_binding_for_content(
    const content::binding::BindingImage &binding,
    const D4ContentHead &content_head) noexcept {
  using content::binding::Dimension;
  return binding.contract_version == content::binding::kBindingContractVersion &&
         binding.dimension == Dimension::D4 && binding.runtime_admissible &&
         binding.catalog_digest == content_head.catalog_digest &&
         binding.content_generation == content_head.content_generation &&
         binding.canonical_bytes == content_head.canonical_bytes &&
         binding.canonical_bytes != 0U &&
         binding.canonical_bytes <= binding.canonical.size() &&
         binding.sealed_mechanics_spec_digest ==
             content::binding::kD4SealedMechanicsSpecDigest;
}

[[nodiscard]] std::uint64_t population_seed(std::uint64_t master_seed,
                                             std::uint64_t catalog_digest,
                                             std::uint64_t domain) noexcept {
  std::uint64_t value = kFnvOffset;
  for (const auto part : {master_seed, catalog_digest, domain}) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      value ^= static_cast<std::uint8_t>(part >> shift);
      value *= kFnvPrime;
    }
  }
  return value == 0U ? 1U : value;
}

[[nodiscard]] bool make_d4_population_witness(
    Simulation &simulation, const D4BootstrapResult &bootstrap_result) noexcept {
  // A climate-enabled simulation cannot export its resumable base image until
  // its first fixed tick has committed.  Population admission is startup-only,
  // so composition uses the public startup snapshot/preview and lets the
  // Simulation's import independently prove every derived fixed D4 binding.
  const auto snapshot = simulation.snapshot();
  const auto *manifest = bootstrap_result.simulation_config.climate_setup.manifest;
  if (snapshot.tick != 0U || snapshot.dimension != 4U ||
      snapshot.ghost_vitality_milliunits <= 0 || manifest == nullptr ||
      manifest->world_id == 0U || manifest->universe_law_head == 0U ||
      manifest->canonical_digest == 0U ||
      bootstrap_result.receipt.content.catalog_digest == 0U ||
      bootstrap_result.simulation_config.content_compatibility_generation == 0U ||
      bootstrap_result.simulation_config.ruleset_generation == 0U) {
    return false;
  }

  const actors::ActorId player_id{.slot = 0U, .generation = 1U};
  const actors::ActorId echo_id{.slot = 1U, .generation = 1U};
  const actors::StableActorIdentity player_identity{.universe_generation = 1U,
                                                    .spawn_serial = 1U};
  const actors::StableActorIdentity echo_identity{.universe_generation = 1U,
                                                  .spawn_serial = 2U};
  actors::ActorResources mirror_resources{};
  mirror_resources.vitality = {{1}, {1}};
  mirror_resources.stability = {{1}, {1}};
  mirror_resources.lattice_energy = {{1}, {1}};
  mirror_resources.supplies = {{1}, {1}};
  actors::ActorRoster actor_mirror(
      bootstrap_result.simulation_config.content_compatibility_generation);
  actors::ActorId mirror_player{};
  actors::ActorId mirror_echo{};
  const actors::ActorDefinition player_definition{
      .content_generation = bootstrap_result.simulation_config.content_compatibility_generation,
      .identity = player_identity,
      .archetype = {.classification = actors::ArchetypeClass::Player,
                    .stable_id = 1U,
                    .generation = bootstrap_result.simulation_config.content_compatibility_generation},
      .team = actors::Team::Player,
      .resources = mirror_resources};
  const actors::ActorDefinition echo_definition{
      .content_generation = bootstrap_result.simulation_config.content_compatibility_generation,
      .identity = echo_identity,
      .archetype = {.classification = actors::ArchetypeClass::Ghost,
                    .stable_id = 2U,
                    .generation = bootstrap_result.simulation_config.content_compatibility_generation},
      .team = actors::Team::Hostile,
      .resources = mirror_resources};
  if (actor_mirror.try_create(player_definition, mirror_player) !=
          actors::ActorAdmission::None ||
      actor_mirror.try_create(echo_definition, mirror_echo) !=
          actors::ActorAdmission::None ||
      mirror_player != player_id || mirror_echo != echo_id) {
    return false;
  }

  // Culture/faction/role/ethical receipts are explicit independent inputs,
  // deliberately not morphology-derived facts.
  const population::PopulationLawReceiptsV1 population_receipts{
      .law_generation_head = bootstrap_result.simulation_config.ruleset_generation,
      .habitat_receipt_id = manifest->world_id,
      .economy_receipt_id = bootstrap_result.receipt.content.catalog_digest,
      .campaign_receipt_id = manifest->universe_law_head};
  const ::latticewake::sim::actors::embodiment::LawHabitatReceiptV1 body_receipts{
      .law_generation_head = population_receipts.law_generation_head,
      .habitat_receipt_id = population_receipts.habitat_receipt_id,
      .material_receipt_id = bootstrap_result.receipt.content.catalog_digest,
      .climate_receipt_id = manifest->canonical_digest};
  const std::uint64_t culture_receipt = bootstrap_result.receipt.content.catalog_digest;
  const std::uint64_t faction_receipt = population_seed(
      bootstrap_result.receipt.content.catalog_digest, manifest->world_id,
      kPopulationSeedDomain);
  const std::uint64_t ethical_receipt = manifest->universe_law_head;
  auto make_resident = [&](const actors::StableActorIdentity &identity,
                           population::ResidentRoleV1 role,
                           std::uint64_t seed, std::uint64_t event_identity,
                           std::uint64_t commenced_time,
                           population::ResidentCandidateV1 &output) noexcept {
    embodiment_generation::GenerationRequestV1 request{
        .stable_identity = identity.spawn_serial,
        .explicit_seed = seed,
        .receipts = body_receipts,
        .culture_receipt_id = culture_receipt,
        .faction_receipt_id = faction_receipt,
        .role_receipt_id = role == population::ResidentRoleV1::WayfarerChampion
                               ? manifest->world_head
                               : manifest->topology_head,
        .ethical_disposition_receipt_id = ethical_receipt};
    embodiment_generation::GenerationResultV1 generated{};
    if (embodiment_generation::generate_embodiment(request, generated) !=
        ::latticewake::sim::actors::embodiment::EmbodimentStatus::Ready) return false;
    output = {.stable_identity = identity.spawn_serial,
              .embodiment = generated.manifest,
              .embodiment_admission = generated.admission,
              .origin = {.grammar = generated.manifest.origin,
                         .causal_event_identity = event_identity,
                         .habitat_receipt_id = population_receipts.habitat_receipt_id,
                         .commenced_proper_time = commenced_time,
                         .mature_after_proper_time = commenced_time + 1U,
                         .matter_cost_units = 10U,
                         .energy_cost_units = 10U},
              .culture_receipt_id = request.culture_receipt_id,
              .faction_receipt_id = request.faction_receipt_id,
              .role_receipt_id = request.role_receipt_id,
              .ethical_disposition_receipt_id = request.ethical_disposition_receipt_id,
              .role = role};
    return true;
  };

  population::ResidentCandidateV1 wayfarer{};
  population::ResidentCandidateV1 echo_resident{};
  if (!make_resident(player_identity, population::ResidentRoleV1::WayfarerChampion,
                     population_seed(bootstrap_result.simulation_config.master_seed,
                                     bootstrap_result.receipt.content.catalog_digest,
                                     kWayfarerSeedDomain),
                     1U, 1U, wayfarer) ||
      !make_resident(echo_identity, population::ResidentRoleV1::Echo,
                     population_seed(bootstrap_result.simulation_config.master_seed,
                                     bootstrap_result.receipt.content.catalog_digest,
                                     kEchoSeedDomain),
                     2U, 2U, echo_resident)) return false;

  roster_generation::EnemyRosterRequestV1 roster_request{
      .roster_identity = population_seed(bootstrap_result.receipt.content.catalog_digest,
                                         manifest->topology_head, kEchoSeedDomain),
      .explicit_seed = population_seed(bootstrap_result.simulation_config.master_seed,
          bootstrap_result.receipt.content.catalog_digest, kPopulationSeedDomain),
      .receipts = {.law_generation_head = population_receipts.law_generation_head,
                   .habitat_receipt_id = population_receipts.habitat_receipt_id,
                   .faction_receipt_id = echo_resident.faction_receipt_id,
                   .objective_receipt_id = manifest->world_head,
                   .doctrine_receipt_id = manifest->universe_law_head,
                   .dimensional_receipt_id = manifest->topology_head},
      .entry_count = 1U};
  roster_request.entries[0] = {
      .stable_enemy_identity = echo_resident.stable_identity,
      .embodiment = echo_resident.embodiment,
      .embodiment_admission = echo_resident.embodiment_admission,
      .tier = roster_generation::EnemyTierV1::Echo,
      .doctrine = roster_generation::EnemyDoctrineV1::Pursuit,
      .team_role = roster_generation::EnemyTeamRoleV1::Vanguard,
      .sensory_profile = roster_generation::SensoryProfileV1::Optical,
      .primary_counter = roster_generation::PlayerCounterClassV1::CoverAndOcclusion,
      .secondary_counter = roster_generation::PlayerCounterClassV1::MobilityAndPositioning,
      .field_interaction = roster_generation::FieldInteractionV1::None,
      .dimensional_strategy = roster_generation::DimensionalStrategyV1::LocalRoute};
  roster_generation::EnemyRosterGenerationResultV1 roster{};
  if (roster_generation::generate_enemy_roster(roster_request, roster) !=
      roster_generation::EnemyRosterStatusV1::Ready) return false;
  echo_resident.enemy_roster = {.roster = roster.roster, .admission = roster.admission};

  population::PopulationInitializeRequestV1 initialize{
      .population_identity = player_identity.universe_generation,
      .receipts = population_receipts,
      .initial_matter_units = 64U,
      .initial_energy_units = 64U};
  population::PopulationLifecycleStateV1 population_state{};
  if (population::initialize_population(initialize, population_state) !=
      population::PopulationStatusV1::Ready) return false;
  auto apply_event = [&](std::uint64_t identity, std::uint64_t sequence,
                         std::uint64_t proper_time, population::PopulationEventKindV1 kind,
                         std::uint64_t resident_identity,
                         const population::ResidentCandidateV1 *candidate) noexcept {
    population::PopulationEventV1 event{.event_identity = identity,
                                         .event_sequence = sequence,
                                         .proper_time = proper_time,
                                         .target_resident_identity = resident_identity,
                                         .kind = kind};
    if (candidate != nullptr) event.candidate = *candidate;
    population::PopulationLifecycleStateV1 next{};
    population::PopulationEventReceiptV1 receipt{};
    if (population::apply_population_event(population_state, event, next, receipt) !=
        population::PopulationStatusV1::Ready) return false;
    population_state = next;
    return true;
  };
  // A mature actor is only present after its explicit origin and later mature
  // event; bootstrap does not synthesize mature population records.
  if (!apply_event(1U, 1U, 1U, population::PopulationEventKindV1::BeginOrigin,
                   wayfarer.stable_identity, &wayfarer) ||
      !apply_event(2U, 2U, 2U, population::PopulationEventKindV1::BeginOrigin,
                   echo_resident.stable_identity, &echo_resident) ||
      !apply_event(3U, 3U, 3U, population::PopulationEventKindV1::Mature,
                   wayfarer.stable_identity, nullptr) ||
      !apply_event(4U, 4U, 4U, population::PopulationEventKindV1::Mature,
                   echo_resident.stable_identity, nullptr)) return false;

  population_admission::D4PopulationAdmissionRequestV1 admission_request{};
  admission_request.population = &population_state;
  admission_request.roster = &roster.roster;
  admission_request.roster_receipt = &roster.admission;
  admission_request.actor_roster = &actor_mirror;
  admission_request.binding_count = 2U;
  admission_request.lanes[0] = {player_id, player_identity,
                                 1U, 0U, {}};
  admission_request.lanes[1] = {echo_id, echo_identity,
                                 1U, 0U, {}};
  admission_request.bindings[0] = {0U, 0xffU, 0U, 0U, {}};
  admission_request.bindings[1] = {1U, 0U, 1U, 1U, {}};
  population_admission::D4PopulationAdmissionResultV1 admission{};
  if (population_admission::admit_d4_population(admission_request, admission) !=
          population_admission::D4PopulationAdmissionStatusV1::Ready ||
      population_admission::validate_d4_population_result(admission) !=
          population_admission::D4PopulationAdmissionStatusV1::Ready) return false;
  return simulation.import_d4_population_admission(admission) ==
         integration::D4PopulationAdmissionImportStatus::Imported;
}

[[nodiscard]] bool binding_control_matches(
    const content::binding::BindingImage &binding,
    content::binding::SemanticRole role, EntryCategory category,
    std::uint8_t entry) noexcept {
  const auto *bound = binding_role(binding, role);
  return bound != nullptr && bound->category == category &&
         bound->entry == entry;
}

} // namespace

D4BootstrapResult make_d4_bootstrap(const D4BootstrapRequest &request) noexcept {
  D4BootstrapResult result{};
  if (request.catalog == nullptr) {
    fail(result, BootstrapStatus::MissingCatalog);
    return result;
  }
  if (request.climate_manifest == nullptr) {
    fail(result, BootstrapStatus::MissingClimateManifest);
    return result;
  }
  if (!config_valid(request.base_config)) {
    fail(result, BootstrapStatus::InvalidConfiguration);
    return result;
  }
  if ((request.requested_control_mask & ~kD4SupportedControlMask) != 0U ||
      request.requested_control_mask != kD4SupportedControlMask) {
    fail(result, BootstrapStatus::UnsupportedRequestedKit);
    return result;
  }

  CanonicalBytes canonical{};
  result.receipt.catalog_status =
      content::catalog::encode_canonical(*request.catalog, canonical);
  if (result.receipt.catalog_status != content::catalog::AdmissionStatus::Valid ||
      canonical.size == 0U || canonical.size > canonical.bytes.size()) {
    fail(result, BootstrapStatus::CatalogEncodingRejected);
    return result;
  }
  result.receipt.content = {
      .catalog_digest = content::catalog::canonical_digest(canonical),
      .content_generation = request.catalog->header.content_generation,
      .canonical_bytes = static_cast<std::uint32_t>(canonical.size)};
  if (result.receipt.content.catalog_digest == 0U ||
      result.receipt.content.content_generation == 0U ||
      result.receipt.content != request.expected_content) {
    fail(result, BootstrapStatus::ForeignContentHead);
    return result;
  }
  if (request.catalog->header.catalog_id.view() != "catalog.slice-d4.1" ||
      request.catalog->header.dimension != 4U ||
      request.catalog->entry_count != kD4RequiredCatalogEntryCount ||
      request.base_config.content_compatibility_generation !=
          result.receipt.content.content_generation) {
    fail(result, BootstrapStatus::CatalogIdentityMismatch);
    return result;
  }

  const content::binding::CatalogReceipt binding_receipt{
      .contract_version = content::binding::kBindingContractVersion,
      .catalog_digest = result.receipt.content.catalog_digest,
      .content_generation = result.receipt.content.content_generation,
      .canonical = canonical};
  const auto bound = content::binding::bind(
      {.catalog = request.catalog,
       .receipt = binding_receipt,
       .runtime_selection = content::binding::RuntimeSelection::D4});
  result.receipt.binding_status = bound.status;
  if (bound.status != content::binding::BindStatus::Valid ||
      !valid_binding_for_content(bound.d4, result.receipt.content)) {
    fail(result, BootstrapStatus::BindingImageRejected);
    return result;
  }

  for (const RequiredEntry &required : kRequiredEntries) {
    std::uint8_t ignored = 0;
    if (find_required(*request.catalog, required.category, required.identity, ignored) ==
        nullptr) {
      fail(result, BootstrapStatus::CatalogRequirementMissing);
      return result;
    }
    ++result.receipt.examined_catalog_entries;
  }
  for (const RequiredRelationship &relationship : kRequiredRelationships) {
    std::uint8_t source_index = 0;
    std::uint8_t target_index = 0;
    const auto *source = find_required(*request.catalog, relationship.source_category,
                                       relationship.source, source_index);
    if (source == nullptr ||
        find_required(*request.catalog, relationship.target_category,
                      relationship.target, target_index) == nullptr ||
        !entry_references(*source, target_index)) {
      fail(result, BootstrapStatus::CatalogRelationshipMissing);
      return result;
    }
    ++result.receipt.examined_relationships;
  }

  const auto &manifest = *request.climate_manifest;
  result.receipt.climate = climate_head(manifest, request.climate_proposal);
  if (manifest.schema_version != contract::kClimateManifestSchemaVersionV2 ||
      manifest.canonical_digest == 0U || manifest.universe_id == 0U ||
      manifest.world_id == 0U ||
      manifest.resident_budget.maximum_active_events >
          kD4MaximumBootstrapWeatherEvents) {
    fail(result, BootstrapStatus::InvalidClimateManifest);
    return result;
  }
  if (result.receipt.climate != request.expected_climate) {
    fail(result, BootstrapStatus::ForeignClimateHead);
    return result;
  }
  const auto context = context_for(manifest);
  if (contract::validate_climate_context(manifest, context) !=
      contract::ContextStatus::Valid) {
    fail(result, BootstrapStatus::ClimateContextMismatch);
    return result;
  }
  const auto &proposal = request.climate_proposal;
  if (proposal.evolution_contract_version !=
          climate::evolution::kClimateEvolutionContractVersion ||
      !proposal.scalar_cpu_fallback_complete || proposal.manifest_digest != manifest.canonical_digest ||
      proposal.input_digest == 0U || proposal.output_digest == 0U ||
      proposal.deterministic_seed == 0U) {
    fail(result, BootstrapStatus::ProposalNotCpuAuthoritative);
    return result;
  }
  if (proposal.emitted_events.size() > kD4MaximumBootstrapWeatherEvents ||
      proposal.emitted_events.size() > manifest.resident_budget.maximum_active_events) {
    fail(result, BootstrapStatus::ProposalTooLarge);
    return result;
  }
  const auto weather = contract::validate_weather_event_batch(
      manifest, context, proposal.emitted_events);
  result.receipt.weather_status = weather.status;
  result.receipt.examined_weather_events =
      static_cast<std::uint32_t>(weather.examined_events);
  if (weather.status != contract::WeatherEventStatus::Valid) {
    fail(result, BootstrapStatus::InvalidWeatherProposal);
    return result;
  }

  const auto *q =
      binding_role(bound.d4, content::binding::SemanticRole::AbilityQ);
  const auto *w =
      binding_role(bound.d4, content::binding::SemanticRole::AbilityW);
  const auto *d =
      binding_role(bound.d4, content::binding::SemanticRole::ConsumableD);
  if (q == nullptr || w == nullptr || d == nullptr ||
      q->category != EntryCategory::Ability ||
      w->category != EntryCategory::Ability ||
      d->category != EntryCategory::Consumable) {
    fail(result, BootstrapStatus::BindingImageRejected);
    return result;
  }

  result.binding = bound.d4;
  result.simulation_config = request.base_config;
  result.simulation_config.content_setup = {
      .contract_version = kD4ContentSetupContractVersion,
      .catalog_digest = result.receipt.content.catalog_digest,
      .content_generation = result.receipt.content.content_generation,
      .canonical_bytes = result.receipt.content.canonical_bytes,
      .active_controls = {{
          {.control = D4ContentControl::Q,
           .action = ActionKind::TargetedQStrike,
           .content_entry = q->entry},
          {.control = D4ContentControl::W,
           .action = ActionKind::RoutePulse,
           .content_entry = w->entry},
          {.control = D4ContentControl::D,
           .action = ActionKind::CausalBandage,
           .content_entry = d->entry},
      }}};
  result.simulation_config.climate_setup = {.manifest = &manifest,
                                              .proposal = proposal};
  result.active_controls = {{
      {.control = D4Control::Q,
       .kit = D4ActiveKit::SpectralStrike,
       .action = ActionKind::TargetedQStrike,
       .content_entry = q->entry},
      {.control = D4Control::W,
       .kit = D4ActiveKit::RoutePulse,
       .action = ActionKind::RoutePulse,
       .content_entry = w->entry},
      {.control = D4Control::D,
       .kit = D4ActiveKit::CausalBandage,
       .action = ActionKind::CausalBandage,
       .content_entry = d->entry},
  }};
  result.receipt.status = BootstrapStatus::Ready;
  return result;
}

std::optional<Simulation>
make_d4_bootstrap_simulation(const D4BootstrapResult &result) noexcept {
  if (result.receipt.contract_version != kD4BootstrapContractVersion ||
      result.receipt.status != BootstrapStatus::Ready ||
      result.receipt.binding_status != content::binding::BindStatus::Valid ||
      !valid_binding_for_content(result.binding, result.receipt.content) ||
      !valid_d4_content_setup(result.simulation_config.content_setup) ||
      result.simulation_config.content_setup.catalog_digest !=
          result.receipt.content.catalog_digest ||
      result.simulation_config.content_setup.content_generation !=
          result.receipt.content.content_generation ||
      result.simulation_config.content_setup.canonical_bytes !=
          result.receipt.content.canonical_bytes ||
      result.simulation_config.content_setup.content_generation !=
          result.simulation_config.content_compatibility_generation ||
      result.simulation_config.climate_setup.manifest == nullptr ||
      result.simulation_config.climate_setup.proposal.universe_tick != 1U)
    return std::nullopt;
  for (std::size_t index = 0;
       index < result.simulation_config.content_setup.active_controls.size();
       ++index) {
    const auto &setup = result.simulation_config.content_setup.active_controls[index];
    const auto &declared = result.active_controls[index];
    if (static_cast<std::uint8_t>(setup.control) !=
            static_cast<std::uint8_t>(declared.control) ||
        setup.action != declared.action || setup.content_entry != declared.content_entry)
      return std::nullopt;
  }
  if (!binding_control_matches(result.binding,
                               content::binding::SemanticRole::AbilityQ,
                               EntryCategory::Ability,
                               result.simulation_config.content_setup
                                   .active_controls[0]
                                   .content_entry) ||
      !binding_control_matches(result.binding,
                               content::binding::SemanticRole::AbilityW,
                               EntryCategory::Ability,
                               result.simulation_config.content_setup
                                   .active_controls[1]
                                   .content_entry) ||
      !binding_control_matches(result.binding,
                               content::binding::SemanticRole::ConsumableD,
                               EntryCategory::Consumable,
                               result.simulation_config.content_setup
                                   .active_controls[2]
                                   .content_entry))
    return std::nullopt;
  try {
    std::optional<Simulation> candidate{std::in_place, result.simulation_config};
    if (!make_d4_population_witness(*candidate, result)) return std::nullopt;
    return candidate;
  } catch (const std::bad_alloc &) {
    return std::nullopt;
  }
}

ReceiptEncoding encode_d4_bootstrap_receipt_le(const D4BootstrapReceipt &receipt,
                                                std::span<std::byte> output) noexcept {
  if (output.size() < kD4BootstrapReceiptBytes)
    return {.status = ReceiptEncodingStatus::BufferTooSmall};
  if (receipt.contract_version != kD4BootstrapContractVersion ||
      receipt.status == BootstrapStatus::MissingCatalog ||
      receipt.content.catalog_digest == 0U || receipt.content.content_generation == 0U ||
      receipt.climate.manifest_id == 0U || receipt.climate.manifest_generation == 0U ||
      receipt.climate.manifest_digest == 0U) {
    return {.status = ReceiptEncodingStatus::InvalidReceipt};
  }
  std::array<std::byte, kD4BootstrapReceiptBytes> staged{};
  std::size_t cursor = 0;
  write_u32(staged, cursor, receipt.contract_version);
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.status));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.catalog_status));
  write_u8(staged, cursor, static_cast<std::uint8_t>(receipt.weather_status));
  // This is reserved in the V1 replay-admission record. Binding diagnostics
  // stay in the transient bootstrap result so this setup integration does not
  // revise an existing save/replay byte contract.
  write_u8(staged, cursor, 0U);
  write_u32(staged, cursor, receipt.examined_catalog_entries);
  write_u32(staged, cursor, receipt.examined_relationships);
  write_u32(staged, cursor, receipt.examined_weather_events);
  write_u32(staged, cursor, receipt.content.content_generation);
  write_u32(staged, cursor, receipt.content.canonical_bytes);
  write_u64(staged, cursor, receipt.content.catalog_digest);
  write_u64(staged, cursor, receipt.climate.manifest_id);
  write_u64(staged, cursor, receipt.climate.manifest_generation);
  write_u64(staged, cursor, receipt.climate.manifest_digest);
  write_u64(staged, cursor, receipt.climate.proposal_input_digest);
  write_u64(staged, cursor, receipt.climate.proposal_output_digest);
  write_u64(staged, cursor, receipt.climate.proposal_universe_tick);
  while (cursor < staged.size()) write_u8(staged, cursor, 0U);
  for (std::size_t index = 0; index < staged.size(); ++index) output[index] = staged[index];
  return {.status = ReceiptEncodingStatus::Ready,
          .bytes_written = staged.size(),
          .digest = digest(staged)};
}

} // namespace latticewake::sim::bootstrap
