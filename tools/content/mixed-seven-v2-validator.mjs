// Dependency-free authoring gate for the additive D4 MixedSeven profile.
// It deliberately produces no native fixture or runtime state; a future typed
// catalog binding is its only intended consumer.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const ID = /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/u;
const AXES = ['x1', 'x2', 'x3', 'x4'];
const REQUIRED_MODALITIES = ['text', 'shape', 'audio', 'haptic'];
const SEALED_PATHFINDER_PAIR = [
  ['Q', 'ability.pathfinder.spectral-strike', 'strike-observed-actor'],
  ['W', 'ability.pathfinder.route-pulse', 'observe-admitted-local-edges'],
];
const REQUIRED_ACTORS = new Set([
  'actor.pathfinder', 'actor.counterfold', 'actor.trailseeker', 'actor.ora',
  'actor.prism-herald', 'actor.choir-breaker', 'actor.garden-raider',
]);
const REJECTED_UNAUTHORED = new Set(['actor.mirrorwake', 'actor.quiet-bell']);

const object = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);
const readJson = (file) => JSON.parse(fs.readFileSync(file, 'utf8'));
const localized = (entry, localization, error) => {
  const presentation = entry?.presentation;
  for (const key of [presentation?.name_key, presentation?.summary_key]) {
    if (typeof key !== 'string' || typeof localization[key] !== 'string' || localization[key].length === 0) {
      error(`${entry?.id ?? 'entry'} has missing localization key: ${key}`);
    }
  }
};

export function validateMixedSeven(catalog, localization) {
  const errors = [];
  const error = (message) => errors.push(message);
  if (!object(catalog) || catalog.schema !== 'latticewake/d4-mixed-seven/v2') {
    return ['catalog.schema must equal latticewake/d4-mixed-seven/v2'];
  }
  if (!object(localization) || localization.locale !== 'en-US') error('localization.locale must be en-US');
  const profile = catalog.profile;
  if (!object(profile) || profile.id !== 'profile.d4.mixed-seven' || profile.generation !== 2 ||
      profile.profile_kind !== 'MixedSeven' || profile.dimension !== 4 || profile.active_actor_count !== 7 ||
      profile.active_actor_capacity !== 8 || profile.encounter_lane_count !== 7) {
    error('MixedSeven profile must declare D4, seven active lanes, and capacity eight');
  }
  const budget = profile?.resource_budget;
  if (!object(budget) || budget.max_actor_records !== 7 || budget.reserved_actor_slots !== 1 ||
      !Number.isSafeInteger(budget.max_tells_per_actor) || !Number.isSafeInteger(budget.max_actions_per_actor) ||
      budget.validation_complexity !== 'O(entries+references)') error('MixedSeven resource budget is incomplete or untruthful');
  if (!Array.isArray(profile?.hardware_tiers) || profile.hardware_tiers.length < 2 ||
      profile.hardware_tiers.some((tier) => !object(tier) || tier.gameplay_contract !== 'all-seven-lanes-and-consequences-identical')) {
    error('hardware tier must never remove gameplay');
  }

  const collections = ['factions', 'abilities', 'tells', 'actors', 'bosses', 'lore_records'];
  const indexes = Object.fromEntries(collections.map((name) => [name, new Map()]));
  const allIds = new Set();
  for (const name of collections) {
    if (!Array.isArray(catalog[name])) {
      error(`${name} must be an array`);
      continue;
    }
    for (const entry of catalog[name]) {
      if (!object(entry) || typeof entry.id !== 'string' || !ID.test(entry.id)) {
        error(`${name} has invalid stable id`);
        continue;
      }
      if (allIds.has(entry.id)) error(`duplicate stable id: ${entry.id}`);
      allIds.add(entry.id);
      indexes[name].set(entry.id, entry);
      localized(entry, localization, error);
    }
  }
  const present = (id, collection, where) => {
    if (typeof id !== 'string' || !indexes[collection].has(id)) error(`${where} references missing ${collection}: ${id}`);
  };

  const factionCatalog = catalog.faction_catalog;
  if (!object(factionCatalog) || factionCatalog.id !== 'faction-catalog.d4.common' || factionCatalog.generation !== 2) {
    error('common faction catalog must be generation 2');
  }
  for (const faction of catalog.factions ?? []) {
    if (faction.catalog_id !== factionCatalog?.id || faction.catalog_generation !== 2 ||
        typeof faction.doctrine !== 'string' || typeof faction.contradiction !== 'string' ||
        faction.doctrine === faction.contradiction) error(`${faction.id} lacks common faction generation, doctrine, or contradiction`);
  }
  for (const tell of catalog.tells ?? []) {
    if (!Array.isArray(tell.modalities) || REQUIRED_MODALITIES.some((mode) => !tell.modalities.includes(mode)) || tell.color_only !== false) {
      error(`${tell.id} is not an accessible multi-modal tell`);
    }
  }
  for (const ability of catalog.abilities ?? []) {
    if (!['Q', 'W'].includes(ability.slot) || ability.time_basis !== 'proper' || !Array.isArray(ability.legal_actions) ||
        ability.legal_actions.length !== 1 || !Array.isArray(ability.tell_ids) || ability.tell_ids.length !== 1) {
      error(`${ability.id} lacks one bounded D4 legal action, tell, slot, or proper-time basis`);
    }
    for (const tellId of ability.tell_ids ?? []) present(tellId, 'tells', `${ability.id}.tell_ids`);
  }
  for (const [slot, id, action] of SEALED_PATHFINDER_PAIR) {
    const ability = indexes.abilities.get(id);
    if (!ability || ability.slot !== slot || ability.legal_actions?.[0] !== action) {
      error(`Pathfinder ${slot} sealed ability is not preserved: ${id}`);
    }
  }

  const actorIds = new Set((catalog.actors ?? []).map((actor) => actor?.id));
  if (actorIds.size !== 7 || [...REQUIRED_ACTORS].some((id) => !actorIds.has(id)) ||
      [...REJECTED_UNAUTHORED].some((id) => actorIds.has(id))) error('MixedSeven actor roster is not the exact authored seven');
  const roles = new Set();
  let ordinaryHostiles = 0;
  for (const actor of catalog.actors ?? []) {
    if (roles.has(actor.role)) error(`duplicate actor role: ${actor.role}`);
    roles.add(actor.role);
    if (actor.family === 'ordinary-hostile') ordinaryHostiles += 1;
    if (!['champion', 'Echo', 'ordinary-hostile'].includes(actor.family) || typeof actor.archetype !== 'string' ||
        typeof actor.morphology !== 'string' || actor.faction_catalog_generation !== 2 || typeof actor.doctrine !== 'string') {
      error(`${actor.id} lacks actor identity, family, morphology, faction generation, or doctrine`);
    }
    present(actor.faction_id, 'factions', `${actor.id}.faction_id`);
    if (!Array.isArray(actor.tell_ids) || actor.tell_ids.length < 1 || actor.tell_ids.length > budget?.max_tells_per_actor) {
      error(`${actor.id} exceeds tell lane budget`);
    }
    for (const tellId of actor.tell_ids ?? []) present(tellId, 'tells', `${actor.id}.tell_ids`);
    if (!Array.isArray(actor.legal_actions) || actor.legal_actions.length < 1 || actor.legal_actions.length > budget?.max_actions_per_actor) {
      error(`${actor.id} exceeds legal action lane budget`);
    }
    for (const actionId of actor.legal_actions ?? []) present(actionId, 'abilities', `${actor.id}.legal_actions`);
    const training = actor.training_contract;
    if (!object(training) || typeof training.observation !== 'string' || training.legal_intents_only !== true ||
        typeof training.fallback !== 'string' || !Array.isArray(training.forbids) ||
        !training.forbids.includes('hidden-state-read') || !training.forbids.includes('canonical-state-mutation-outside-command')) {
      error(`${actor.id} has no bounded legal training contract`);
    }
    const heads = actor.heads;
    if (!object(heads) || !['content', 'law', 'habitat'].every((name) => typeof heads[name] === 'string') ||
        !object(actor.lawful_access) || actor.lawful_access.dimension !== 4 || actor.lawful_access.preview_required !== true ||
        JSON.stringify(actor.lawful_access.axes) !== JSON.stringify(AXES) || typeof actor.habitat_id !== 'string') {
      error(`${actor.id} lacks content/law/habitat heads or lawful D4 habitat access`);
    }
  }
  if (ordinaryHostiles !== 1) error('MixedSeven must include exactly one ordinary hostile');
  if (indexes.actors.get('actor.counterfold')?.family !== 'Echo' || indexes.actors.get('actor.trailseeker')?.family !== 'Echo') {
    error('Counterfold and Trailseeker must be authored as public Echo actors');
  }

  for (const boss of catalog.bosses ?? []) {
    if (boss.parent_encounter_id !== 'encounter.d4.counterfold-judge') error(`${boss.id} must bind its authored encounter identity`);
    if (!Array.isArray(boss.components) || boss.components.length !== 2 || new Set(boss.components.map((component) => component?.phase)).size !== 2) {
      error(`${boss.id} must declare a parent and two operational phases`);
    }
    for (const component of boss.components ?? []) {
      if (!object(component) || !ID.test(component.id ?? '') || typeof component.phase !== 'string') error(`${boss.id} has malformed boss component`);
      present(component?.operational_action, 'abilities', `${boss.id}.components.operational_action`);
    }
  }
  const components = new Set((catalog.bosses ?? []).flatMap((boss) => (boss.components ?? []).map((component) => component.id)));
  const requiredRoster = ['Wayfarer', 'AlliedChampion', 'OrdinaryHostile', 'EnemyChampion', 'Echo', 'BossComponentA', 'BossComponentB'];
  const roster = catalog.encounter_roster;
  if (!Array.isArray(roster) || roster.length !== 8 || new Set(roster.map((lane) => lane?.lane)).size !== 8 ||
      roster.some((lane, index) => lane?.lane !== index) || roster.slice(0, 7).some((lane) => lane?.state !== 'active') ||
      roster[7]?.state !== 'reserved' || roster[7]?.role !== 'Reserved' ||
      JSON.stringify(roster.slice(0, 7).map((lane) => lane.role)) !== JSON.stringify(requiredRoster)) {
    error('MixedSeven encounter roster must own exactly seven active lanes 0-6 and reserved lane 7');
  } else {
    for (const lane of roster.slice(0, 5)) present(lane.actor_id, 'actors', `encounter roster lane ${lane.lane}`);
    for (const lane of roster.slice(5, 7)) if (!components.has(lane.boss_component_id)) error(`encounter roster lane ${lane.lane} references missing boss component`);
    const expectedLaneActors = [
      ['actor.pathfinder', 'champion'], ['actor.ora', 'champion'], ['actor.garden-raider', 'ordinary-hostile'],
      ['actor.prism-herald', 'champion'], ['actor.counterfold', 'Echo'],
    ];
    for (const [lane, laneRecord] of roster.slice(0, 5).entries()) {
      const [actorId, family] = expectedLaneActors[lane];
      const actor = indexes.actors.get(laneRecord.actor_id);
      if (laneRecord.actor_id !== actorId || actor?.family !== family) error(`encounter roster lane ${lane} has the wrong authored role authority`);
    }
    if (roster.slice(0, 5).some((lane) => lane.boss_component_id) || roster.slice(5, 7).some((lane) => lane.actor_id) ||
        Object.hasOwn(roster[7], 'actor_id') || Object.hasOwn(roster[7], 'boss_component_id')) error('reserved lane and boss lanes cannot create extra active authorities');
  }
  for (const lore of catalog.lore_records ?? []) {
    present(lore.faction_id, 'factions', `${lore.id}.faction_id`);
    for (const field of ['fact', 'claim', 'perspective', 'unreliable_evidence', 'contradiction']) {
      if (typeof lore[field] !== 'string' || lore[field].length < 12) error(`${lore.id} lacks deep original lore ${field}`);
    }
  }
  const migration = catalog.migration;
  if (!object(migration) || migration.from_profile !== 'LegacyPair' ||
      JSON.stringify(migration.preserved_legacy_pair) !== JSON.stringify(SEALED_PATHFINDER_PAIR.map(([, id]) => id)) ||
      !Array.isArray(migration.rejected_unauthored_ids) || [...REJECTED_UNAUTHORED].some((id) => !migration.rejected_unauthored_ids.includes(id))) {
    error('LegacyPair migration or rejected unauthored actor policy is invalid');
  }
  const aliases = migration?.echo_aliases;
  if (!Array.isArray(aliases) || aliases.length !== 2) error('Echo migration aliases are incomplete');
  for (const alias of aliases ?? []) {
    if (alias.public_term !== 'Echo' || alias.alias_version !== 1 || !/^ghost\./u.test(alias.legacy_alias ?? '')) {
      error('Echo aliases must preserve a versioned legacy ghost alias');
    }
    present(alias.actor_id, 'actors', 'migration.echo_aliases.actor_id');
    if (indexes.actors.get(alias.actor_id)?.family !== 'Echo') error('legacy ghost alias must resolve to an Echo actor');
  }
  return errors;
}

export function loadMixedSeven(root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..')) {
  const directory = path.join(root, 'data/content/v2/slice_d4_mixed_seven');
  return {catalog: readJson(path.join(directory, 'catalog.json')), localization: readJson(path.join(directory, 'localization/en-US.json'))};
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const {catalog, localization} = loadMixedSeven();
  const errors = validateMixedSeven(catalog, localization);
  if (errors.length) {
    console.error(errors.join('\n'));
    process.exitCode = 1;
  } else console.log('D4 MixedSeven content profile validation passed');
}
