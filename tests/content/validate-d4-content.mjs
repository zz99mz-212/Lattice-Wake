#!/usr/bin/env node
// Dependency-free E1 content contract validator.  It is deliberately not a
// runtime loader: it rejects malformed authoring inputs before they reach a
// future simulation command boundary.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const CATEGORY_NAMES = [
  'origins', 'lore_records', 'factions', 'worlds', 'seasons', 'climate_zones', 'weather',
  'traversal_rules', 'anchors', 'abilities', 'consumables', 'fallback_policies',
  'champions', 'ghosts', 'bosses', 'encounters', 'quests', 'tells',
];
const ID_PATTERN = /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/;
const REQUIRED_SLOTS = ['Q', 'W', 'E', 'R', 'D', 'F'];
const REQUIRED_MODALITIES = ['text', 'shape', 'audio', 'haptic'];
const DISALLOWED_EXECUTABLE_KEYS = new Set(['script', 'code', 'command', 'eval', 'module', 'wasm', 'shader']);

function isObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function positiveInteger(value) {
  return Number.isSafeInteger(value) && value > 0;
}

function deepClone(value) {
  return JSON.parse(JSON.stringify(value));
}

function readJson(file) {
  return JSON.parse(fs.readFileSync(file, 'utf8'));
}

export function validateCatalog(catalog, localization) {
  const errors = [];
  const error = (message) => errors.push(message);
  const index = new Map();
  const category = new Map();
  let entryCount = 0;

  if (!isObject(catalog) || catalog.schema !== 'latticewake/content-catalog/v1') {
    return ['catalog.schema must equal latticewake/content-catalog/v1'];
  }
  if (!isObject(localization) || localization.locale !== 'en-US') {
    error('localization.locale must be en-US for this bounded fixture');
  }
  if (!isObject(catalog.catalog) || !isObject(catalog.catalog.resource_budget)) {
    return [...errors, 'catalog metadata and resource_budget are required'];
  }

  const addEntry = (entry, collection) => {
    entryCount += 1;
    if (!isObject(entry) || typeof entry.id !== 'string' || !ID_PATTERN.test(entry.id)) {
      error(`${collection} has an invalid stable id`);
      return;
    }
    if (index.has(entry.id)) error(`duplicate stable id: ${entry.id}`);
    index.set(entry.id, entry);
    category.set(entry.id, collection);
  };
  addEntry(catalog.catalog, 'catalog');
  for (const name of CATEGORY_NAMES) {
    if (!Array.isArray(catalog[name])) {
      error(`${name} must be an array`);
      continue;
    }
    for (const entry of catalog[name]) addEntry(entry, name);
  }
  const budget = catalog.catalog.resource_budget;
  if (!positiveInteger(budget.max_entries) || entryCount > budget.max_entries) {
    error(`entry budget exceeded or invalid: ${entryCount}/${budget.max_entries}`);
  }
  if (!positiveInteger(budget.max_references_per_entry) || !positiveInteger(budget.max_active_actors) ||
      !positiveInteger(budget.max_active_weather_events) || !positiveInteger(budget.max_active_tells) ||
      budget.validation_complexity !== 'O(entries+references)') {
    error('catalog resource budget is incomplete or not linear');
  }

  const reference = (id, expectedCategory, where) => {
    if (typeof id !== 'string' || !index.has(id)) {
      error(`${where} references missing identity: ${id}`);
    } else if (expectedCategory && category.get(id) !== expectedCategory) {
      error(`${where} expected ${expectedCategory} reference, got ${category.get(id)}: ${id}`);
    }
  };
  const references = (ids, expectedCategory, where) => {
    if (!Array.isArray(ids)) {
      error(`${where} must be an array of references`);
      return;
    }
    if (ids.length > budget.max_references_per_entry) error(`${where} exceeds reference budget`);
    for (const id of ids) reference(id, expectedCategory, where);
  };
  const hasLocalized = (key, where) => {
    if (typeof key !== 'string' || !Object.hasOwn(localization, key) || typeof localization[key] !== 'string') {
      error(`${where} has missing localization key: ${key}`);
    }
  };
  const checkNoExecutable = (value, where) => {
    if (Array.isArray(value)) {
      value.forEach((child, index) => checkNoExecutable(child, `${where}[${index}]`));
    } else if (isObject(value)) {
      for (const [key, child] of Object.entries(value)) {
        if (DISALLOWED_EXECUTABLE_KEYS.has(key.toLowerCase())) error(`${where} contains prohibited executable field: ${key}`);
        checkNoExecutable(child, `${where}.${key}`);
      }
    }
  };

  for (const name of ['catalog', ...CATEGORY_NAMES]) {
    const entries = name === 'catalog' ? [catalog.catalog] : catalog[name] ?? [];
    for (const entry of entries) {
      if (!isObject(entry)) continue;
      if (typeof entry.origin_id !== 'string') error(`${entry.id} has no origin_id`);
      else reference(entry.origin_id, 'origins', `${entry.id}.origin_id`);
      if (!isObject(entry.presentation)) {
        error(`${entry.id} has no separate presentation metadata`);
      } else {
        hasLocalized(entry.presentation.name_key, `${entry.id}.presentation.name_key`);
        hasLocalized(entry.presentation.summary_key, `${entry.id}.presentation.summary_key`);
      }
      checkNoExecutable(entry, entry.id ?? name);
    }
  }

  const dimensions = catalog.catalog.dimensions;
  const canonicalAxes = ['x1', 'x2', 'x3', 'x4'];
  const canonicalPlanes = new Set(['x1-x2', 'x1-x3', 'x1-x4', 'x2-x3', 'x2-x4', 'x3-x4']);
  if (!isObject(dimensions) || dimensions.minimum !== 4 || dimensions.maximum !== 4 ||
      JSON.stringify(dimensions.axis_ids) !== JSON.stringify(canonicalAxes) ||
      !Array.isArray(dimensions.plane_ids) || dimensions.plane_ids.length !== 6 ||
      dimensions.plane_ids.some((id) => !canonicalPlanes.has(id))) {
    error('catalog must declare exactly the lawful D4 axes and six planes');
  }

  for (const faction of catalog.factions ?? []) {
    requireLore(faction, 'faction');
    if (typeof faction.role !== 'string' || !isObject(faction.persistence)) error(`${faction.id} needs role and persistence`);
  }
  for (const lore of catalog.lore_records ?? []) {
    reference(lore.faction_id, 'factions', `${lore.id}.faction_id`);
    if (typeof lore.origin_fact !== 'string' || typeof lore.doctrine !== 'string' ||
        typeof lore.contradiction !== 'string' || !['committed-history', 'admitted-evidence-only'].includes(lore.causal_status)) {
      error(`${lore.id} must declare a causal lore origin, faction, doctrine, and contradiction`);
    }
  }
  for (const world of catalog.worlds ?? []) {
    if (world.dimension !== 4 || !sameSet(world.lawful_axes, canonicalAxes) || !Array.isArray(world.required_plane_ids) ||
        world.required_plane_ids.length === 0 ||
        world.required_plane_ids.some((plane) => !canonicalPlanes.has(plane))) error(`${world.id} has illegal D4 access`);
    references(world.faction_ids, 'factions', `${world.id}.faction_ids`);
    const climate = world.climate;
    if (!isObject(climate) || climate.mode !== 'seasonal' || !isObject(climate.forcing) ||
        climate.forcing.time_basis !== 'universe' || !positiveInteger(climate.forcing.ticks_per_cycle) ||
        !isObject(climate.calendar) || !positiveInteger(climate.calendar.phase_ticks) ||
        climate.cpu_fallback !== 'route-overlay-with-identical-forecast-and-consequences') {
      error(`${world.id} climate must be canonical universe-time seasonal data with CPU fallback`);
    } else {
      references(climate.calendar.phases, 'seasons', `${world.id}.climate.calendar.phases`);
      references(climate.zones, 'climate_zones', `${world.id}.climate.zones`);
      references(climate.weather_grammar, 'weather', `${world.id}.climate.weather_grammar`);
      references(climate.accessibility_tell_ids, 'tells', `${world.id}.climate.accessibility_tell_ids`);
      if (!isObject(climate.forecast) || !positiveInteger(climate.forecast.minimum_warning_ticks) ||
          climate.forecast.canonical_source !== 'universe-time-and-world-forcing') error(`${world.id} climate forecast is invalid`);
    }
  }
  for (const season of catalog.seasons ?? []) {
    reference(season.world_id, 'worlds', `${season.id}.world_id`);
    if (!Number.isInteger(season.ordinal) || season.ordinal < 0 || season.time_basis !== 'universe') error(`${season.id} is not a canonical season`);
  }
  for (const zone of catalog.climate_zones ?? []) reference(zone.world_id, 'worlds', `${zone.id}.world_id`);
  for (const anchor of catalog.anchors ?? []) {
    reference(anchor.world_id, 'worlds', `${anchor.id}.world_id`);
    reference(anchor.faction_id, 'factions', `${anchor.id}.faction_id`);
    if (!isObject(anchor.authoring) || anchor.authoring.kind !== 'authored-landmark' || anchor.authoring.replaceable_by_generator !== false) {
      error(`${anchor.id} must be an authored, non-replaceable anchor`);
    }
    checkPerformance(anchor, ['resident_nodes', 'active_tells']);
  }
  for (const rule of catalog.traversal_rules ?? []) {
    reference(rule.world_id, 'worlds', `${rule.id}.world_id`);
    reference(rule.source_anchor_id, 'anchors', `${rule.id}.source_anchor_id`);
    reference(rule.destination_anchor_id, 'anchors', `${rule.id}.destination_anchor_id`);
    reference(rule.inverse_rule_id, 'traversal_rules', `${rule.id}.inverse_rule_id`);
    references(rule.tell_ids, 'tells', `${rule.id}.tell_ids`);
    if (!Array.isArray(rule.tell_ids) || rule.tell_ids.length === 0) error(`${rule.id} must declare at least one traversal tell`);
    if (!canonicalPlanes.has(rule.plane_id) || rule.access !== 'simulation-seam-only' || rule.requires_preview !== true ||
        !isObject(rule.cost) || !positiveInteger(rule.cost.lattice_energy) || !positiveInteger(rule.cost.transit_ticks) ||
        !positiveInteger(rule.cost.cooldown_ticks) || rule.cost.time_basis !== 'proper' || !isObject(rule.counterplay) ||
        rule.counterplay.cancel_before_commit !== true || rule.counterplay.return_route !== 'exact-inverse') error(`${rule.id} has an illegal or uncounterable traversal declaration`);
  }
  for (const rule of catalog.traversal_rules ?? []) {
    const inverse = index.get(rule.inverse_rule_id);
    if (!inverse || inverse.inverse_rule_id !== rule.id || inverse.plane_id !== rule.plane_id) error(`${rule.id} lacks an exact declared inverse`);
  }
  for (const tell of catalog.tells ?? []) {
    if (!Array.isArray(tell.modalities) || REQUIRED_MODALITIES.some((mode) => !tell.modalities.includes(mode)) ||
        tell.color_only !== false || !isObject(tell.timing) || !Number.isSafeInteger(tell.timing.lead_ticks) ||
        !positiveInteger(tell.timing.duration_ticks) || !['proper', 'universe'].includes(tell.timing.time_basis)) error(`${tell.id} is not an accessible multi-modal tell`);
  }
  for (const ability of catalog.abilities ?? []) {
    if (!['Q', 'W'].includes(ability.slot)) error(`${ability.id} is outside the D4 Q/W active ability scope`);
    if (ability.id === 'ability.pathfinder.route-pulse' && ability.slot !== 'W') {
      error(`${ability.id} must remain the Pathfinder W observation ability`);
    } else if (ability.id !== 'ability.pathfinder.route-pulse' && ability.slot !== 'Q') {
      error(`${ability.id} is not an authored D4 Q combat ability`);
    }
    checkAction(ability, 'ability');
    if (ability.hidden_state_policy !== 'observed-edges-only' || !sameSet(ability.axes_used, canonicalAxes)) error(`${ability.id} may expose hidden state or illegal axes`);
  }
  for (const item of catalog.consumables ?? []) {
    if (item.slot !== 'D' || !positiveInteger(item.stack_cap) || item.commit_boundary !== 'simulation-command-resolution') error(`${item.id} is outside the D4 D-only consumable scope`);
    checkAction(item, 'consumable');
  }
  for (const policy of catalog.fallback_policies ?? []) {
    if (!['deterministic-priority', 'deterministic-phase-priority'].includes(policy.kind) || policy.intent_boundary !== 'legal-intents-only' ||
        !Array.isArray(policy.forbids) || !policy.forbids.includes('canonical-state-mutation-outside-command') || !policy.forbids.includes('hidden-state-read')) error(`${policy.id} is not a legal deterministic AI fallback`);
  }
  for (const actor of [...(catalog.champions ?? []), ...(catalog.ghosts ?? [])]) {
    requireLore(actor, actor.id.startsWith('champion.') ? 'champion' : 'ghost');
    checkLawfulAccess(actor);
    checkAi(actor);
    references(actor.tell_ids ?? [], 'tells', `${actor.id}.tell_ids`);
    references(actor.counters ?? [], null, `${actor.id}.counters`);
    checkPerformance(actor, actor.id.startsWith('ghost.')
      ? ['max_active_instances', 'max_trail_events_examined', 'max_tells']
      : ['max_active_instances', 'max_observation_edges', 'max_tells']);
  }
  for (const champion of catalog.champions ?? []) {
    reference(champion.faction_id, 'factions', `${champion.id}.faction_id`);
    if (!isObject(champion.kit) || Object.keys(champion.kit).length !== REQUIRED_SLOTS.length || REQUIRED_SLOTS.some((slot) => !isObject(champion.kit[slot]))) {
      error(`${champion.id} must explicitly declare all Q/W/E/R/D/F slots`);
    } else {
      for (const slot of REQUIRED_SLOTS) {
        const definition = champion.kit[slot];
        if (!['active', 'reserved'].includes(definition.state)) error(`${champion.id}.${slot} has invalid authored state`);
        if (definition.state === 'active') {
          if (!['Q', 'W', 'D'].includes(slot)) error(`${champion.id}.${slot} exceeds slice active-slot budget`);
          const expectedCategory = slot === 'D' ? 'consumables' : 'abilities';
          reference(definition.content_id, expectedCategory, `${champion.id}.${slot}`);
          const content = index.get(definition.content_id);
          if (content && slot !== 'D' && content.slot !== slot) {
            error(`${champion.id}.${slot} content ${definition.content_id} does not match declared slot ${slot}`);
          }
        } else if (Object.hasOwn(definition, 'content_id')) error(`${champion.id}.${slot} reserved slot cannot point at unauthored content`);
      }
    }
    if (champion.id === 'champion.pathfinder' &&
        (champion.kit?.Q?.state !== 'active' || champion.kit?.Q?.content_id !== 'ability.pathfinder.spectral-strike' ||
         champion.kit?.W?.state !== 'active' || champion.kit?.W?.content_id !== 'ability.pathfinder.route-pulse' ||
         champion.kit?.D?.state !== 'active' || champion.kit?.D?.content_id !== 'consumable.causal-bandage')) {
      error('Pathfinder must carry Q Spectral Strike, W Route Pulse, and D Causal Bandage');
    }
  }
  for (const boss of catalog.bosses ?? []) {
    requireLore(boss, 'boss');
    reference(boss.world_id, 'worlds', `${boss.id}.world_id`);
    reference(boss.anchor_id, 'anchors', `${boss.id}.anchor_id`);
    references(boss.counters, null, `${boss.id}.counters`);
    references(boss.tell_ids, 'tells', `${boss.id}.tell_ids`);
    checkAi(boss);
    if (!isObject(boss.damage_window) || boss.damage_window.hidden_axis_guessing !== false) error(`${boss.id} damage window cannot be hidden-axis guessing`);
    checkPerformance(boss, ['max_active_instances', 'max_phase_events', 'max_tells']);
  }
  for (const weather of catalog.weather ?? []) {
    reference(weather.world_id, 'worlds', `${weather.id}.world_id`);
    references(weather.season_ids, 'seasons', `${weather.id}.season_ids`);
    if (!Array.isArray(weather.season_ids) || weather.season_ids.length === 0) error(`${weather.id} must declare at least one season`);
    references(weather.tell_ids, 'tells', `${weather.id}.tell_ids`);
    if (!isObject(weather.forecast) || !positiveInteger(weather.forecast.minimum_warning_ticks) || !positiveInteger(weather.forecast.maximum_duration_ticks) ||
        weather.forecast.time_basis !== 'universe' || !isObject(weather.counterplay) || weather.counterplay.never_blocks_required_route !== true ||
        !isObject(weather.consequences) || weather.consequences.portal !== 'preview-remains-available' ||
        typeof weather.consequences.ai_observation !== 'string' || weather.consequences.ai_observation.includes('hidden')) error(`${weather.id} has unforecast, illegal, or hidden-state weather effects`);
    reference(weather.counterplay.shelter_anchor_id, 'anchors', `${weather.id}.counterplay.shelter_anchor_id`);
    reference(weather.counterplay.recovery_route_id, 'traversal_rules', `${weather.id}.counterplay.recovery_route_id`);
    checkPerformance(weather, ['max_active_regions', 'max_affected_routes', 'particle_authority']);
  }
  for (const encounter of catalog.encounters ?? []) {
    reference(encounter.world_id, 'worlds', `${encounter.id}.world_id`);
    references(encounter.actor_ids, null, `${encounter.id}.actor_ids`);
    references(encounter.required_traversal_rule_ids, 'traversal_rules', `${encounter.id}.required_traversal_rule_ids`);
    reference(encounter.objective_id, 'quests', `${encounter.id}.objective_id`);
    if (!positiveInteger(encounter.active_actor_budget) || encounter.active_actor_budget > budget.max_active_actors) error(`${encounter.id} exceeds active actor budget`);
    checkPerformance(encounter, ['max_active_actors', 'max_active_weather_events', 'max_tells']);
  }
  for (const quest of catalog.quests ?? []) {
    reference(quest.world_id, 'worlds', `${quest.id}.world_id`);
    references(quest.preconditions, null, `${quest.id}.preconditions`);
    references(quest.counterplay_refs, null, `${quest.id}.counterplay_refs`);
    if (quest.kind !== 'causal-route-restoration' || !isObject(quest.causal_chain) || quest.causal_chain.predecessor_requirement !== 'admitted-capture-event' ||
        !positiveInteger(quest.causal_chain.earliest_effect_ticks) || quest.causal_chain.time_basis !== 'universe' || quest.causal_chain.no_retcon !== true) error(`${quest.id} is not a lawful causal quest`);
    checkPerformance(quest, ['max_pending_causal_effects', 'max_objectives', 'max_tells']);
  }
  return errors;

  function requireLore(entry, kind) {
    if (!isObject(entry?.lore) || typeof entry.lore.origin_fact !== 'string' || typeof entry.lore.doctrine !== 'string' || typeof entry.lore.contradiction !== 'string' || typeof entry.role !== 'string') error(`${entry?.id ?? kind} must declare lore origin, doctrine, contradiction, and role`);
    reference(entry?.lore_record_id, 'lore_records', `${entry?.id ?? kind}.lore_record_id`);
  }
  function checkLawfulAccess(actor) {
    const access = actor.lawful_dimensional_access;
    if (!isObject(access) || access.minimum_dimension !== 4 || access.maximum_dimension !== 4 || !sameSet(access.axis_ids, canonicalAxes) || access.no_illegal_traversal !== true) error(`${actor.id} lacks lawful D4 access`);
    else references(access.traversal_rule_ids, 'traversal_rules', `${actor.id}.lawful_dimensional_access.traversal_rule_ids`);
  }
  function checkAi(entry) {
    const ai = entry.ai;
    if (!isObject(ai) || ai.legal_intents_only !== true || typeof ai.observation_contract !== 'string' || ai.observation_contract.includes('hidden')) error(`${entry.id} lacks a bounded observable AI contract`);
    else reference(ai.fallback_id, 'fallback_policies', `${entry.id}.ai.fallback_id`);
  }
  function checkAction(entry, type) {
    if (!Array.isArray(entry.legal_intents) || entry.legal_intents.length === 0 || !isObject(entry.cost) || !positiveInteger(entry.cost.cooldown_ticks) ||
        entry.cost.time_basis !== 'proper' || !Array.isArray(entry.counterplay_refs) || entry.counterplay_refs.length === 0) error(`${entry.id} ${type} lacks legal intent, counter, cost, cooldown, or proper-time basis`);
    references(entry.counterplay_refs, null, `${entry.id}.counterplay_refs`);
    references(entry.tell_ids, 'tells', `${entry.id}.tell_ids`);
    checkAi(entry);
    checkPerformance(entry, type === 'ability'
      ? ['max_observed_edges', 'max_tells', 'cpu_reference']
      : ['max_status_changes', 'max_tells', 'cpu_reference']);
  }
  function checkPerformance(entry, requiredKeys) {
    if (!isObject(entry.performance_cost) || requiredKeys.some((key) => !Object.hasOwn(entry.performance_cost, key))) {
      error(`${entry.id} lacks a bounded performance cost declaration`);
    }
  }
}

function sameSet(value, expected) {
  return Array.isArray(value) && value.length === expected.length && new Set(value).size === expected.length && expected.every((item) => value.includes(item));
}

export function loadSlice(root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..')) {
  const directory = path.join(root, 'data/content/v1/slice_d4');
  return {
    catalog: readJson(path.join(directory, 'catalog.json')),
    localization: readJson(path.join(directory, 'localization/en-US.json')),
  };
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const expectInvalid = process.argv.includes('--expect-invalid');
  const supplied = process.argv.find((argument) => argument.endsWith('.json'));
  const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
  const { catalog, localization } = supplied
    ? { catalog: readJson(supplied), localization: loadSlice(root).localization }
    : loadSlice(root);
  const errors = validateCatalog(deepClone(catalog), deepClone(localization));
  const valid = errors.length === 0;
  if ((expectInvalid && valid) || (!expectInvalid && !valid)) {
    console.error(errors.length ? errors.join('\n') : 'expected invalid content but validation succeeded');
    process.exitCode = 1;
  } else {
    console.log(expectInvalid ? 'invalid catalog rejected as expected' : 'content catalog validation passed');
  }
}
