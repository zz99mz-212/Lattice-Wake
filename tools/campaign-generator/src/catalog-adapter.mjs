import {createHash} from 'node:crypto';

/**
 * The Content Foundry is intentionally a proposal producer.  This adapter is
 * the only boundary at which authored D4 content enters the offline factory;
 * it copies values into immutable, sorted indexes and never returns a live
 * catalog reference.  The cooker and the native simulation remain outside of
 * this package.
 */

export const ADAPTER_SCHEMA = 'latticewake/content-foundry-adapter/v2';
export const AUTHORED_CATALOG_SCHEMA = 'latticewake/content-catalog/v1';
export const LOCALIZATION_LOCALE = 'en-US';
// Adapter authority is process-local object identity.  Nothing enumerable,
// reflective, serializable, or copyable is stored on the adapter itself.
const AUTHORED_ADAPTERS = new WeakSet();

const CATEGORIES = Object.freeze([
  'origins', 'lore_records', 'factions', 'worlds', 'seasons', 'climate_zones',
  'weather', 'traversal_rules', 'anchors', 'abilities', 'consumables',
  'fallback_policies', 'champions', 'ghosts', 'bosses', 'encounters',
  'quests', 'tells',
]);
const ID_PATTERN = /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/u;
const ACTOR_COLLECTIONS = Object.freeze(['champions', 'ghosts', 'bosses']);
const REQUIRED_SLOTS = Object.freeze(['Q', 'W', 'E', 'R', 'D', 'F']);
const REQUIRED_MODALITIES = Object.freeze(['text', 'shape', 'audio', 'haptic']);
const MAX_CATALOG_BYTES = 512 * 1024;
const MAX_LOCALIZATION_BYTES = 256 * 1024;

export class CatalogAdapterError extends Error {
  constructor(code, message, details = undefined) {
    super(message);
    this.name = 'CatalogAdapterError';
    this.code = code;
    this.details = details;
  }
}

function fail(condition, code, message, details = undefined) {
  if (!condition) throw new CatalogAdapterError(code, message, details);
}

function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function clone(value) {
  return structuredClone(value);
}

function deepFreeze(value) {
  if (value !== null && typeof value === 'object' && !Object.isFrozen(value)) {
    for (const child of Object.values(value)) deepFreeze(child);
    Object.freeze(value);
  }
  return value;
}

/** Canonical JSON used for content-addressed adapter pins and receipts. */
export function canonicalJson(value) {
  // Match JSON's deterministic treatment of optional proposal fields: an
  // undefined object member is omitted, while an undefined array member is a
  // null placeholder.  This keeps source objects with optional authored
  // fields hashable without turning optional state into executable authority.
  if (value === undefined) return 'null';
  if (value === null || typeof value === 'boolean' || typeof value === 'string') return JSON.stringify(value);
  if (typeof value === 'number') {
    fail(Number.isFinite(value), 'invalid-number', 'catalog values cannot contain non-finite numbers');
    return JSON.stringify(value);
  }
  if (Array.isArray(value)) return `[${value.map(canonicalJson).join(',')}]`;
  fail(object(value), 'invalid-value', `cannot canonicalize ${typeof value}`);
  return `{${Object.keys(value).filter((key) => value[key] !== undefined).sort().map((key) => `${JSON.stringify(key)}:${canonicalJson(value[key])}`).join(',')}}`;
}

export function sha256(value) {
  return createHash('sha256').update(typeof value === 'string' || Buffer.isBuffer(value) ? value : canonicalJson(value)).digest('hex');
}

export function isTrustedAuthoredAdapter(value) {
  return value?.schema === ADAPTER_SCHEMA && AUTHORED_ADAPTERS.has(value);
}

function sorted(values) {
  return [...values].sort((left, right) => String(left.id).localeCompare(String(right.id), 'en-US'));
}

function checkBytes(value, limit, code, message) {
  const bytes = Buffer.isBuffer(value) ? value.length : Buffer.byteLength(canonicalJson(value));
  fail(bytes <= limit, code, message, {bytes, limit});
  return bytes;
}

function checkEntry(entry, collection, ids, categories, localization) {
  fail(object(entry) && typeof entry.id === 'string' && ID_PATTERN.test(entry.id), 'invalid-entry-id', `${collection} contains an invalid stable id`);
  fail(!ids.has(entry.id), 'duplicate-entry-id', `duplicate authored identity ${entry.id}`);
  ids.add(entry.id);
  categories.set(entry.id, collection);
  fail(typeof entry.origin_id === 'string', 'missing-provenance', `${entry.id} must pin origin_id`);
  fail(object(entry.presentation), 'missing-presentation', `${entry.id} must declare presentation metadata`);
  for (const key of ['name_key', 'summary_key']) {
    const localizationKey = entry.presentation[key];
    fail(typeof localizationKey === 'string' && typeof localization[localizationKey] === 'string',
      'missing-localization', `${entry.id} references missing localization key ${localizationKey}`);
  }
  return entry;
}

function requireRef(value, idSet, categories, expected, where) {
  fail(typeof value === 'string' && idSet.has(value), 'missing-reference', `${where} references missing identity ${value}`);
  if (expected) fail(categories.get(value) === expected, 'wrong-reference-kind', `${where} expected ${expected}, got ${categories.get(value)}`);
}

function requireRefs(values, idSet, categories, expected, where) {
  fail(Array.isArray(values), 'invalid-reference-list', `${where} must be an array`);
  for (const value of values) requireRef(value, idSet, categories, expected, where);
}

function validateD4Semantics(catalog, ids, categories) {
  const metadata = catalog.catalog;
  fail(object(metadata) && typeof metadata.id === 'string' && Number.isSafeInteger(metadata.generation) && metadata.generation > 0,
    'invalid-catalog-pin', 'catalog metadata must carry a positive generation');
  const dimensions = metadata.dimensions;
  fail(object(dimensions) && dimensions.minimum === 4 && dimensions.maximum === 4 &&
    JSON.stringify(dimensions.axis_ids) === JSON.stringify(['x1', 'x2', 'x3', 'x4']) && Array.isArray(dimensions.plane_ids),
  'invalid-d4-envelope', 'the authored adapter accepts exactly the D4 axis envelope');
  fail(object(metadata.resource_budget) && metadata.resource_budget.validation_complexity === 'O(entries+references)',
    'nonlinear-catalog', 'authored catalog must declare the linear semantic validation budget');

  for (const entry of catalog.lore_records) {
    requireRef(entry.faction_id, ids, categories, 'factions', `${entry.id}.faction_id`);
    fail(typeof entry.origin_fact === 'string' && typeof entry.doctrine === 'string' && typeof entry.contradiction === 'string',
      'incomplete-lore', `${entry.id} must declare origin_fact, doctrine, and contradiction`);
  }
  for (const world of catalog.worlds) {
    fail(world.dimension === 4 && Array.isArray(world.lawful_axes) && world.lawful_axes.includes('x4'), 'invalid-world-law', `${world.id} is not lawful D4 content`);
    requireRefs(world.faction_ids, ids, categories, 'factions', `${world.id}.faction_ids`);
    const climate = world.climate;
    fail(object(climate) && climate.mode === 'seasonal' && object(climate.forcing) && climate.forcing.time_basis === 'universe' &&
      object(climate.calendar) && Array.isArray(climate.calendar.phases) && climate.calendar.phases.length > 0,
    'invalid-season-clock', `${world.id} must use a universe-time seasonal clock`);
    requireRefs(climate.calendar.phases, ids, categories, 'seasons', `${world.id}.climate.calendar.phases`);
    requireRefs(climate.weather_grammar, ids, categories, 'weather', `${world.id}.climate.weather_grammar`);
    requireRefs(climate.accessibility_tell_ids, ids, categories, 'tells', `${world.id}.climate.accessibility_tell_ids`);
  }
  for (const season of catalog.seasons) {
    requireRef(season.world_id, ids, categories, 'worlds', `${season.id}.world_id`);
    fail(season.time_basis === 'universe' && Number.isSafeInteger(season.ordinal) && season.ordinal >= 0,
      'invalid-season-clock', `${season.id} must be ordered universe-time content`);
  }
  for (const tell of catalog.tells) {
    fail(Array.isArray(tell.modalities) && REQUIRED_MODALITIES.every((mode) => tell.modalities.includes(mode)) && tell.color_only === false,
      'inaccessible-tell', `${tell.id} must provide text, shape, audio, and haptic tells`);
  }
  for (const ability of catalog.abilities) {
    requireRefs(ability.tell_ids, ids, categories, 'tells', `${ability.id}.tell_ids`);
    requireRefs(ability.counterplay_refs, ids, categories, undefined, `${ability.id}.counterplay_refs`);
    fail(object(ability.ai) && ability.ai.legal_intents_only === true && typeof ability.ai.observation_contract === 'string',
      'hidden-ai-contract', `${ability.id} must declare a bounded legal-intent AI contract`);
  }
  for (const item of catalog.consumables) {
    requireRefs(item.tell_ids, ids, categories, 'tells', `${item.id}.tell_ids`);
    requireRefs(item.counterplay_refs, ids, categories, undefined, `${item.id}.counterplay_refs`);
    fail(item.slot === 'D' && item.commit_boundary === 'simulation-command-resolution', 'invalid-consumable', `${item.id} is not a command-boundary consumable`);
  }
  for (const policy of catalog.fallback_policies) {
    fail(policy.intent_boundary === 'legal-intents-only' && Array.isArray(policy.forbids) &&
      policy.forbids.includes('hidden-state-read') && policy.forbids.includes('canonical-state-mutation-outside-command'),
    'hidden-ai-contract', `${policy.id} is not a bounded deterministic fallback`);
  }
  for (const collection of ACTOR_COLLECTIONS) {
    for (const actor of catalog[collection]) {
      requireRef(actor.lore_record_id, ids, categories, 'lore_records', `${actor.id}.lore_record_id`);
      requireRefs(actor.tell_ids ?? [], ids, categories, 'tells', `${actor.id}.tell_ids`);
      if (collection !== 'champions') requireRefs(actor.counters ?? [], ids, categories, undefined, `${actor.id}.counters`);
      fail(object(actor.ai) && actor.ai.legal_intents_only === true && typeof actor.ai.fallback_id === 'string',
        'hidden-ai-contract', `${actor.id} must pin a legal-intent fallback`);
      requireRef(actor.ai.fallback_id, ids, categories, 'fallback_policies', `${actor.id}.ai.fallback_id`);
      if (collection === 'champions') {
        fail(object(actor.kit) && REQUIRED_SLOTS.every((slot) => object(actor.kit[slot])), 'incomplete-kit', `${actor.id} must declare Q/W/E/R/D/F`);
        for (const slot of REQUIRED_SLOTS) {
          const definition = actor.kit[slot];
          if (definition.state === 'active') requireRef(definition.content_id, ids, categories, slot === 'D' ? 'consumables' : 'abilities', `${actor.id}.${slot}`);
        }
      }
    }
  }
  for (const boss of catalog.bosses) {
    requireRef(boss.world_id, ids, categories, 'worlds', `${boss.id}.world_id`);
    requireRef(boss.anchor_id, ids, categories, 'anchors', `${boss.id}.anchor_id`);
    requireRefs(boss.tell_ids ?? [], ids, categories, 'tells', `${boss.id}.tell_ids`);
    requireRefs(boss.counters ?? [], ids, categories, undefined, `${boss.id}.counters`);
    fail(object(boss.damage_window) && boss.damage_window.hidden_axis_guessing === false, 'hidden-boss-window', `${boss.id} cannot use hidden-axis damage windows`);
  }
  for (const quest of catalog.quests) {
    requireRef(quest.world_id, ids, categories, 'worlds', `${quest.id}.world_id`);
    requireRefs(quest.preconditions ?? [], ids, categories, undefined, `${quest.id}.preconditions`);
    requireRefs(quest.counterplay_refs ?? [], ids, categories, undefined, `${quest.id}.counterplay_refs`);
    fail(object(quest.causal_chain) && quest.causal_chain.time_basis === 'universe' && quest.causal_chain.no_retcon === true,
      'invalid-causality', `${quest.id} must declare a universe-time no-retcon causal chain`);
  }
  for (const weather of catalog.weather) {
    requireRef(weather.world_id, ids, categories, 'worlds', `${weather.id}.world_id`);
    requireRefs(weather.season_ids ?? [], ids, categories, 'seasons', `${weather.id}.season_ids`);
    requireRefs(weather.tell_ids ?? [], ids, categories, 'tells', `${weather.id}.tell_ids`);
    requireRef(weather.counterplay?.shelter_anchor_id, ids, categories, 'anchors', `${weather.id}.counterplay.shelter_anchor_id`);
    requireRef(weather.counterplay?.recovery_route_id, ids, categories, 'traversal_rules', `${weather.id}.counterplay.recovery_route_id`);
    fail(weather.counterplay?.never_blocks_required_route === true && weather.consequences?.portal === 'preview-remains-available',
      'uncounterable-weather', `${weather.id} must preserve a forecasted recovery route`);
  }
}

function localized(entry, localization) {
  return {
    id: entry.id,
    name_key: entry.presentation.name_key,
    summary_key: entry.presentation.summary_key,
    name: localization[entry.presentation.name_key],
    summary: localization[entry.presentation.summary_key],
  };
}

function actorClass(collection, id) {
  if (collection === 'ghosts') return 'ghost';
  if (collection === 'bosses') return 'boss';
  return id.startsWith('champion.enemy.') || id.startsWith('champion.rival.') ? 'enemy' : 'allied';
}

function copyWithLocalization(entries, localization) {
  return sorted(entries).map((entry) => ({...clone(entry), presentation: localized(entry, localization)}));
}

/**
 * Validate and adapt the authored D4 catalog.  `catalogBytes` and
 * `localizationBytes`, when supplied, are the exact files whose hashes are
 * pinned.  Without bytes the adapter hashes canonical JSON, which keeps unit
 * tests and callers with parsed values deterministic.
 */
export function adaptAuthoredCatalog({catalog, localization, catalogBytes = undefined, localizationBytes = undefined} = {}) {
  fail(object(catalog), 'invalid-catalog', 'an authored catalog object is required');
  fail(object(localization) && localization.locale === LOCALIZATION_LOCALE, 'invalid-localization', 'en-US localization is required');
  checkBytes(catalogBytes ?? catalog, MAX_CATALOG_BYTES, 'catalog-budget', 'authored catalog exceeds the adapter byte budget');
  checkBytes(localizationBytes ?? localization, MAX_LOCALIZATION_BYTES, 'localization-budget', 'localization exceeds the adapter byte budget');
  fail(catalog.schema === AUTHORED_CATALOG_SCHEMA, 'unsupported-catalog', `catalog schema must be ${AUTHORED_CATALOG_SCHEMA}`);
  const ids = new Set();
  const categories = new Map();
  checkEntry(catalog.catalog, 'catalog', ids, categories, localization);
  for (const category of CATEGORIES) {
    fail(Array.isArray(catalog[category]), 'missing-catalog-category', `${category} must be an authored array`);
    for (const entry of catalog[category]) checkEntry(entry, category, ids, categories, localization);
  }
  for (const entry of [catalog.catalog, ...CATEGORIES.flatMap((category) => catalog[category])]) {
    requireRef(entry.origin_id, ids, categories, 'origins', `${entry.id}.origin_id`);
  }
  validateD4Semantics(catalog, ids, categories);

  const catalogDigest = sha256(catalogBytes ?? catalog);
  const localizationDigest = sha256(localizationBytes ?? localization);
  const indexes = {
    lore_motifs: copyWithLocalization(catalog.lore_records, localization),
    factions: copyWithLocalization(catalog.factions, localization),
    worlds: copyWithLocalization(catalog.worlds, localization),
    seasons: copyWithLocalization(catalog.seasons, localization),
    climate_zones: copyWithLocalization(catalog.climate_zones, localization),
    weather: copyWithLocalization(catalog.weather, localization),
    traversals: copyWithLocalization(catalog.traversal_rules, localization),
    anchors: copyWithLocalization(catalog.anchors, localization),
    tells: copyWithLocalization(catalog.tells, localization),
    abilities: copyWithLocalization(catalog.abilities, localization),
    consumables: copyWithLocalization(catalog.consumables, localization),
    fallbacks: copyWithLocalization(catalog.fallback_policies, localization),
    champions: copyWithLocalization(catalog.champions, localization),
    ghosts: copyWithLocalization(catalog.ghosts, localization),
    bosses: copyWithLocalization(catalog.bosses, localization),
    encounters: copyWithLocalization(catalog.encounters, localization),
    quests: copyWithLocalization(catalog.quests, localization),
  };
  indexes.actors = sorted([...indexes.champions, ...indexes.ghosts, ...indexes.bosses]).map((entry) => ({
    ...entry,
    actor_class: actorClass(categories.get(entry.id), entry.id),
  }));
  const adapted = deepFreeze({
    schema: ADAPTER_SCHEMA,
    authority: 'authored-catalog-only',
    catalog_pin: Object.freeze({id: catalog.catalog.id, generation: catalog.catalog.generation, digest: catalogDigest, localization_digest: localizationDigest}),
    dimensions: clone(catalog.catalog.dimensions),
    resource_budget: clone(catalog.catalog.resource_budget),
    provenance: {origins: copyWithLocalization(catalog.origins, localization).map((origin) => ({
      id: origin.id, origin_id: origin.origin_id, source_kind: origin.source_kind, license: origin.license, adaptation: origin.adaptation,
      // This is the digest of the exact authored origin record, not a claim
      // about an external repository.  Foundry requests must carry it as
      // evidence that their source/license pin is bound to this adapter.
      digest: sha256(catalog.origins.find((entry) => entry.id === origin.id)),
    }))},
    indexes,
    source_counts: {entries: ids.size, localization_keys: Object.keys(localization).filter((key) => key !== 'locale').length},
  });
  AUTHORED_ADAPTERS.add(adapted);
  return adapted;
}

export const internalForTests = Object.freeze({actorClass, categories: CATEGORIES, requiredSlots: REQUIRED_SLOTS});
