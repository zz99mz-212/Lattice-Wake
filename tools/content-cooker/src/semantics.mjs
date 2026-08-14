export const CATEGORY_TABLE = Object.freeze([
  ['catalog', 'Catalog', 0], ['origins', 'Origin', 1], ['lore_records', 'LoreRecord', 2],
  ['factions', 'Faction', 3], ['worlds', 'World', 4], ['seasons', 'Season', 5],
  ['climate_zones', 'ClimateZone', 6], ['weather', 'Weather', 7],
  ['traversal_rules', 'TraversalRule', 8], ['anchors', 'Anchor', 9],
  ['abilities', 'Ability', 10], ['consumables', 'Consumable', 11],
  ['fallback_policies', 'FallbackPolicy', 12], ['champions', 'Champion', 13],
  ['ghosts', 'Ghost', 14], ['bosses', 'Boss', 15], ['encounters', 'Encounter', 16],
  ['quests', 'Quest', 17], ['tells', 'Tell', 18],
]);

export const SEMANTIC_BITS = Object.freeze({
  DeclarativeOnly: 1 << 0,
  D4AxesAndPlanes: 1 << 1,
  D4Traversal: 1 << 2,
  CounterplayAndPreview: 1 << 3,
  AllControlSlots: 1 << 4,
  AccessibleTell: 1 << 5,
  BoundedAiAndFallback: 1 << 6,
  WeatherSeasonLinked: 1 << 7,
  CausalQuest: 1 << 8,
  PerformanceCap: 1 << 9,
  LegalIntentBoundary: 1 << 10,
});

const AXES = Object.freeze(['x1', 'x2', 'x3', 'x4']);
export const PLANES = Object.freeze(['x1-x2', 'x1-x3', 'x1-x4', 'x2-x3', 'x2-x4', 'x3-x4']);
const PLANE_SET = new Set(PLANES);
const SLOTS = Object.freeze(['Q', 'W', 'E', 'R', 'D', 'F']);
const MODALITIES = Object.freeze(['text', 'shape', 'audio', 'haptic']);
const EXECUTABLE_KEYS = new Set(['script', 'code', 'command', 'eval', 'module', 'wasm', 'shader']);
const PERFORMANCE = new Set(['Anchor', 'Ability', 'Consumable', 'Champion', 'Ghost', 'Boss', 'Encounter', 'Quest', 'Weather']);
const AI = new Set(['Ability', 'Consumable', 'Champion', 'Ghost', 'Boss', 'FallbackPolicy']);

const object = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);
const positive = (value) => Number.isSafeInteger(value) && value > 0;
const sameSet = (value, expected) => Array.isArray(value) && value.length === expected.length &&
  new Set(value).size === expected.length && expected.every((item) => value.includes(item));

export function containsExecutableField(value) {
  if (Array.isArray(value)) return value.some(containsExecutableField);
  if (!object(value)) return false;
  return Object.entries(value).some(([key, child]) => EXECUTABLE_KEYS.has(key.toLowerCase()) || containsExecutableField(child));
}

function lawfulAccess(access) {
  return object(access) && access.minimum_dimension === 4 && access.maximum_dimension === 4 &&
    sameSet(access.axis_ids, AXES) && access.no_illegal_traversal === true &&
    Array.isArray(access.traversal_rule_ids) && access.traversal_rule_ids.length > 0;
}

function boundedAi(entry) {
  const ai = entry.ai;
  return object(ai) && ai.legal_intents_only === true && typeof ai.observation_contract === 'string' &&
    !ai.observation_contract.includes('hidden') && typeof ai.fallback_id === 'string';
}

function fallback(entry) {
  return ['deterministic-priority', 'deterministic-phase-priority'].includes(entry.kind) &&
    entry.intent_boundary === 'legal-intents-only' && Array.isArray(entry.forbids) &&
    entry.forbids.includes('canonical-state-mutation-outside-command') && entry.forbids.includes('hidden-state-read');
}

function worldClimate(entry) {
  const climate = entry.climate;
  return entry.dimension === 4 && sameSet(entry.lawful_axes, AXES) &&
    Array.isArray(entry.required_plane_ids) && entry.required_plane_ids.length > 0 &&
    entry.required_plane_ids.every((plane) => PLANE_SET.has(plane)) && object(climate) && climate.mode === 'seasonal' &&
    climate.forcing?.time_basis === 'universe' && positive(climate.forcing?.ticks_per_cycle) &&
    positive(climate.calendar?.phase_ticks) && Array.isArray(climate.calendar?.phases) && climate.calendar.phases.length > 0 &&
    Array.isArray(climate.zones) && climate.zones.length > 0 &&
    Array.isArray(climate.weather_grammar) && climate.weather_grammar.length > 0 &&
    Array.isArray(climate.accessibility_tell_ids) && climate.accessibility_tell_ids.length > 0 &&
    positive(climate.forecast?.minimum_warning_ticks) &&
    climate.forecast?.canonical_source === 'universe-time-and-world-forcing' &&
    climate.cpu_fallback === 'route-overlay-with-identical-forecast-and-consequences';
}

function traversal(entry) {
  return PLANE_SET.has(entry.plane_id) && entry.access === 'simulation-seam-only' && entry.requires_preview === true &&
    positive(entry.cost?.lattice_energy) && positive(entry.cost?.transit_ticks) && positive(entry.cost?.cooldown_ticks) &&
    entry.cost?.time_basis === 'proper' && entry.counterplay?.cancel_before_commit === true &&
    entry.counterplay?.return_route === 'exact-inverse' && Array.isArray(entry.tell_ids) && entry.tell_ids.length > 0;
}

function accessibleTell(entry) {
  return Array.isArray(entry.modalities) && MODALITIES.every((mode) => entry.modalities.includes(mode)) &&
    entry.color_only === false && Number.isSafeInteger(entry.timing?.lead_ticks) &&
    positive(entry.timing?.duration_ticks) && ['proper', 'universe'].includes(entry.timing?.time_basis);
}

function weather(entry) {
  return Array.isArray(entry.season_ids) && entry.season_ids.length > 0 &&
    positive(entry.forecast?.minimum_warning_ticks) && positive(entry.forecast?.maximum_duration_ticks) &&
    entry.forecast?.time_basis === 'universe' && entry.counterplay?.never_blocks_required_route === true &&
    entry.consequences?.portal === 'preview-remains-available' && typeof entry.consequences?.ai_observation === 'string' &&
    !entry.consequences.ai_observation.includes('hidden') && Array.isArray(entry.tell_ids) && entry.tell_ids.length > 0;
}

function causalQuest(entry) {
  return entry.kind === 'causal-route-restoration' &&
    entry.causal_chain?.predecessor_requirement === 'admitted-capture-event' &&
    positive(entry.causal_chain?.earliest_effect_ticks) && entry.causal_chain?.time_basis === 'universe' &&
    entry.causal_chain?.no_retcon === true;
}

export function deriveSemantics(category, entry) {
  const names = [];
  if (!containsExecutableField(entry)) names.push('DeclarativeOnly');
  if ((category === 'World' && worldClimate(entry)) ||
      (['Champion', 'Ghost'].includes(category) && lawfulAccess(entry.lawful_dimensional_access))) names.push('D4AxesAndPlanes');
  if (category === 'TraversalRule' && traversal(entry)) names.push('D4Traversal', 'CounterplayAndPreview');
  if (category === 'Champion' && object(entry.kit) &&
      SLOTS.every((slot) => object(entry.kit[slot]) && ['active', 'reserved'].includes(entry.kit[slot].state))) names.push('AllControlSlots');
  if (category === 'Tell' && accessibleTell(entry)) names.push('AccessibleTell');
  if (AI.has(category) && (category === 'FallbackPolicy' ? fallback(entry) : boundedAi(entry))) {
    names.push('BoundedAiAndFallback', 'LegalIntentBoundary');
  }
  if ((category === 'World' && worldClimate(entry)) || (category === 'Weather' && weather(entry))) names.push('WeatherSeasonLinked');
  if (category === 'Weather' && weather(entry)) names.push('CounterplayAndPreview');
  if (category === 'Quest' && causalQuest(entry)) names.push('CausalQuest');
  if (PERFORMANCE.has(category) && object(entry.performance_cost)) names.push('PerformanceCap');
  names.sort();
  return {names, bits: names.reduce((bits, name) => bits | SEMANTIC_BITS[name], 0) >>> 0};
}
