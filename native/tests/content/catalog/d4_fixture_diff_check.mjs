// Source-level cooker seam check. Runtime intentionally has no JSON parser;
// this fails closed if the checked source-local D4 translation no longer has
// the identity, typed-reference, or semantic meaning of the authored catalog.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../../..');
const catalogPath = path.join(root, 'data/content/v1/slice_d4/catalog.json');
const source = JSON.parse(fs.readFileSync(catalogPath, 'utf8'));
const fixture = fs.readFileSync(path.join(root, 'native/src/content/catalog/d4_fixture.cpp'), 'utf8');
const {validateCatalog} = await import(pathToFileURL(path.join(root, 'tests/content/validate-d4-content.mjs')).href);
const categories = [
  ['catalog', 'Catalog'], ['origins', 'Origin'], ['lore_records', 'LoreRecord'], ['factions', 'Faction'], ['worlds', 'World'], ['seasons', 'Season'], ['climate_zones', 'ClimateZone'], ['weather', 'Weather'], ['traversal_rules', 'TraversalRule'], ['anchors', 'Anchor'], ['abilities', 'Ability'], ['consumables', 'Consumable'], ['fallback_policies', 'FallbackPolicy'], ['champions', 'Champion'], ['ghosts', 'Ghost'], ['bosses', 'Boss'], ['encounters', 'Encounter'], ['quests', 'Quest'], ['tells', 'Tell'],
];
const requiredAxes = ['x1', 'x2', 'x3', 'x4'];
const lawfulPlanes = new Set(['x1-x2', 'x1-x3', 'x1-x4', 'x2-x3', 'x2-x4', 'x3-x4']);
const requiredSlots = ['Q', 'W', 'E', 'R', 'D', 'F'];
const requiredModalities = ['text', 'shape', 'audio', 'haptic'];
const executableKeys = new Set(['script', 'code', 'command', 'eval', 'module', 'wasm', 'shader']);
const performanceCategories = new Set(['Anchor', 'Ability', 'Consumable', 'Champion', 'Ghost', 'Boss', 'Encounter', 'Quest', 'Weather']);
const aiCategories = new Set(['Ability', 'Consumable', 'Champion', 'Ghost', 'Boss', 'FallbackPolicy']);
const allBits = ['DeclarativeOnly', 'D4AxesAndPlanes', 'D4Traversal', 'CounterplayAndPreview', 'AllControlSlots', 'AccessibleTell', 'BoundedAiAndFallback', 'WeatherSeasonLinked', 'CausalQuest', 'PerformanceCap', 'LegalIntentBoundary'];
const expectedEntryCount = 67;

function positive(value) { return Number.isSafeInteger(value) && value > 0; }
function sameSet(value, expected) { return Array.isArray(value) && value.length === expected.length && new Set(value).size === expected.length && expected.every((item) => value.includes(item)); }
function hasExecutable(value) {
  if (Array.isArray(value)) return value.some(hasExecutable);
  if (!value || typeof value !== 'object') return false;
  return Object.entries(value).some(([key, child]) => executableKeys.has(key.toLowerCase()) || hasExecutable(child));
}
function lawfulAccess(access) {
  return access && access.minimum_dimension === 4 && access.maximum_dimension === 4 &&
      sameSet(access.axis_ids, requiredAxes) && access.no_illegal_traversal === true &&
      Array.isArray(access.traversal_rule_ids) && access.traversal_rule_ids.length > 0;
}
function boundedAi(entry) {
  const ai = entry.ai;
  return ai && ai.legal_intents_only === true && typeof ai.observation_contract === 'string' &&
      !ai.observation_contract.includes('hidden') && typeof ai.fallback_id === 'string';
}
function fallback(entry) {
  return ['deterministic-priority', 'deterministic-phase-priority'].includes(entry.kind) &&
      entry.intent_boundary === 'legal-intents-only' && Array.isArray(entry.forbids) &&
      entry.forbids.includes('canonical-state-mutation-outside-command') && entry.forbids.includes('hidden-state-read');
}
function worldClimate(entry) {
  const climate = entry.climate;
  return entry.dimension === 4 && sameSet(entry.lawful_axes, requiredAxes) &&
      Array.isArray(entry.required_plane_ids) && entry.required_plane_ids.length > 0 &&
      entry.required_plane_ids.every((plane) => lawfulPlanes.has(plane)) && climate && climate.mode === 'seasonal' &&
      climate.forcing?.time_basis === 'universe' && positive(climate.forcing?.ticks_per_cycle) &&
      positive(climate.calendar?.phase_ticks) && Array.isArray(climate.calendar?.phases) && climate.calendar.phases.length > 0 &&
      Array.isArray(climate.zones) && climate.zones.length > 0 && Array.isArray(climate.weather_grammar) && climate.weather_grammar.length > 0 &&
      Array.isArray(climate.accessibility_tell_ids) && climate.accessibility_tell_ids.length > 0 &&
      positive(climate.forecast?.minimum_warning_ticks) &&
      climate.forecast?.canonical_source === 'universe-time-and-world-forcing' &&
      climate.cpu_fallback === 'route-overlay-with-identical-forecast-and-consequences';
}
function traversal(entry) {
  return lawfulPlanes.has(entry.plane_id) && entry.access === 'simulation-seam-only' && entry.requires_preview === true &&
      positive(entry.cost?.lattice_energy) && positive(entry.cost?.transit_ticks) && positive(entry.cost?.cooldown_ticks) &&
      entry.cost?.time_basis === 'proper' && entry.counterplay?.cancel_before_commit === true &&
      entry.counterplay?.return_route === 'exact-inverse' && Array.isArray(entry.tell_ids) && entry.tell_ids.length > 0;
}
function accessibleTell(entry) {
  return Array.isArray(entry.modalities) && requiredModalities.every((mode) => entry.modalities.includes(mode)) &&
      entry.color_only === false && Number.isSafeInteger(entry.timing?.lead_ticks) &&
      positive(entry.timing?.duration_ticks) && ['proper', 'universe'].includes(entry.timing?.time_basis);
}
function weather(entry) {
  return Array.isArray(entry.season_ids) && entry.season_ids.length > 0 && positive(entry.forecast?.minimum_warning_ticks) &&
      positive(entry.forecast?.maximum_duration_ticks) && entry.forecast?.time_basis === 'universe' &&
      entry.counterplay?.never_blocks_required_route === true && entry.consequences?.portal === 'preview-remains-available' &&
      typeof entry.consequences?.ai_observation === 'string' && !entry.consequences.ai_observation.includes('hidden') &&
      Array.isArray(entry.tell_ids) && entry.tell_ids.length > 0;
}
function causalQuest(entry) {
  return entry.kind === 'causal-route-restoration' && entry.causal_chain?.predecessor_requirement === 'admitted-capture-event' &&
      positive(entry.causal_chain?.earliest_effect_ticks) && entry.causal_chain?.time_basis === 'universe' && entry.causal_chain?.no_retcon === true;
}
function semanticFor(category, entry) {
  const flags = new Set();
  if (!hasExecutable(entry)) flags.add('DeclarativeOnly');
  if ((category === 'World' && worldClimate(entry)) ||
      ((category === 'Champion' || category === 'Ghost') && lawfulAccess(entry.lawful_dimensional_access))) flags.add('D4AxesAndPlanes');
  if (category === 'TraversalRule' && traversal(entry)) {
    flags.add('D4Traversal');
    flags.add('CounterplayAndPreview');
  }
  if (category === 'Champion' && entry.kit && requiredSlots.every((slot) => entry.kit[slot] && ['active', 'reserved'].includes(entry.kit[slot].state))) flags.add('AllControlSlots');
  if (category === 'Tell' && accessibleTell(entry)) flags.add('AccessibleTell');
  if (aiCategories.has(category) && (category === 'FallbackPolicy' ? fallback(entry) : boundedAi(entry))) {
    flags.add('BoundedAiAndFallback');
    flags.add('LegalIntentBoundary');
  }
  if ((category === 'World' && worldClimate(entry)) || (category === 'Weather' && weather(entry))) flags.add('WeatherSeasonLinked');
  if (category === 'Weather' && weather(entry)) flags.add('CounterplayAndPreview');
  if (category === 'Quest' && causalQuest(entry)) flags.add('CausalQuest');
  if (performanceCategories.has(category) && entry.performance_cost && typeof entry.performance_cost === 'object' && !Array.isArray(entry.performance_cost)) flags.add('PerformanceCap');
  return flags;
}

function entryCalls(text) {
  const calls = [];
  let start = 0;
  while ((start = text.indexOf('entry(catalog', start)) >= 0) {
    let cursor = start; let depth = 0; let inString = false; let escaped = false;
    for (; cursor < text.length; ++cursor) {
      const character = text[cursor];
      if (inString) { if (escaped) escaped = false; else if (character === '\\') escaped = true; else if (character === '"') inString = false; }
      else if (character === '"') inString = true;
      else if (character === '(') depth += 1;
      else if (character === ')' && --depth === 0) { cursor += 1; break; }
    }
    calls.push(text.slice(start, cursor)); start = cursor;
  }
  return calls;
}

const authoritative = new Map();
for (const [key, category] of categories) for (const entry of key === 'catalog' ? [source.catalog] : source[key]) authoritative.set(entry.id, {category, entry});
assert.equal(authoritative.size, expectedEntryCount,
             'source-derived D4 catalog must contain exactly 67 stable identities');
const mapped = new Map();
for (const call of entryCalls(fixture)) {
  const category = /EntryCategory::([A-Za-z]+)/.exec(call)?.[1];
  const strings = [...call.matchAll(/"([^"\\]*(?:\\.[^"\\]*)*)"/g)].map((match) => match[1]);
  assert.ok(category && strings.length > 0, 'fixture entry must declare category and identity');
  const semanticText = /EntryCategory::[A-Za-z]+,\s*"[^"\\]+",\s*([\s\S]*?)(?:,\s*\{\{|\)$)/.exec(call)?.[1];
  assert.ok(semanticText, `fixture entry must declare semantic predicates for ${strings[0]}`);
  const flags = new Set([...semanticText.matchAll(/Semantic::([A-Za-z0-9]+)/g)].map((match) => match[1]));
  if (semanticText.includes('kBase') || semanticText.includes('kPerformance') || semanticText.includes('kAi')) flags.add('DeclarativeOnly');
  if (semanticText.includes('kPerformance')) flags.add('PerformanceCap');
  if (semanticText.includes('kAi')) { flags.add('BoundedAiAndFallback'); flags.add('LegalIntentBoundary'); }
  const references = new Map([...call.matchAll(/\{"([^"\\]+)", EntryCategory::([A-Za-z]+)\}/g)]
      .filter((match) => authoritative.has(match[1])).map((match) => [match[1], match[2]]));
  mapped.set(strings[0], {category, flags, references});
}

assert.ok(positive(source.catalog.generation), 'catalog generation must be positive before a native generation contract can admit it');
const fixtureGeneration = /catalog\.header\.content_generation\s*=\s*(\d+)\s*;/.exec(fixture)?.[1];
assert.equal(Number(fixtureGeneration), source.catalog.generation,
             'fixture content generation must be translated from the authored catalog generation');
assert.equal(mapped.size, expectedEntryCount, 'fixture must map exactly 67 authored stable identities');
assert.equal(allBits.length, 11, 'fixture diff must cover all 11 semantic predicates');
for (const id of mapped.keys()) assert.ok(authoritative.has(id), `fixture added unknown stable identity ${id}`);
for (const [id, {category, entry}] of authoritative) {
  const cooked = mapped.get(id);
  assert.ok(cooked, `fixture omitted ${id}`);
  assert.equal(cooked.category, category, `fixture category drifted for ${id}`);
  assert.deepEqual([...cooked.flags].sort(), [...semanticFor(category, entry)].sort(), `fixture semantic drifted for ${id}`);
  const references = new Set();
  const walk = (value, key = '') => {
    if (typeof value === 'string') { if (key !== 'id' && key !== 'origin_id' && value !== id && authoritative.has(value)) references.add(value); }
    else if (Array.isArray(value)) for (const item of value) walk(item);
    else if (value && typeof value === 'object') for (const [childKey, child] of Object.entries(value)) walk(child, childKey);
  };
  walk(entry);
  assert.equal(cooked.references.size, references.size, `fixture reference set drifted for ${id}`);
  for (const reference of references) assert.equal(cooked.references.get(reference), authoritative.get(reference).category, `fixture omitted or mistyped ${id} -> ${reference}`);
}

const budgetMatch = /catalog\.header\.budget\s*=\s*\{\.max_entries\s*=\s*(\d+),\s*\.max_references_per_entry\s*=\s*(\d+)/u.exec(fixture);
assert.ok(budgetMatch, 'fixture must declare source-derived entry and reference budgets');
assert.equal(Number(budgetMatch[1]), source.catalog.resource_budget.max_entries,
             'fixture max entry budget drifted from authored catalog');
assert.equal(Number(budgetMatch[2]), source.catalog.resource_budget.max_references_per_entry,
             'fixture max reference budget drifted from authored catalog');

const hostileTell = structuredClone(source);
hostileTell.tells.find((entry) => entry.id === 'tell.route-pulse').modalities = ['text', 'shape', 'audio'];
assert.ok(validateCatalog(hostileTell, structuredClone(JSON.parse(fs.readFileSync(path.join(root, 'data/content/v1/slice_d4/localization/en-US.json'), 'utf8')))).length > 0,
          'schema-invalid tell.route-pulse must fail authored validation');
assert.ok(!semanticFor('Tell', hostileTell.tells.find((entry) => entry.id === 'tell.route-pulse')).has('AccessibleTell'),
          'schema-invalid tell.route-pulse cannot generate native accessibility admission');
const hostileWeather = structuredClone(source);
hostileWeather.weather[0].season_ids = [];
assert.ok(!semanticFor('Weather', hostileWeather.weather[0]).has('WeatherSeasonLinked'),
          'weather without a declared season cannot generate native weather admission');
const hostileWorld = structuredClone(source);
hostileWorld.worlds[0].required_plane_ids = [];
assert.ok(!semanticFor('World', hostileWorld.worlds[0]).has('D4AxesAndPlanes'),
          'world without required D4 planes cannot generate native D4 admission');
console.log(`D4 fixture diff check passed (${mapped.size} identities; ${allBits.length} semantic predicates)`);
