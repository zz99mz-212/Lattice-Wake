#!/usr/bin/env node
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
export const defaultCodexPath = resolve(here, '../../data/content/v2/latticewake_roster_codex_v1/codex.json');
export const defaultSchemaPath = resolve(here, '../../schemas/content/v2/latticewake-roster-codex-v1.schema.json');

const championRoles = new Map([
  ['pathfinder', 'scouting_route_rescue'], ['bulwark', 'frontline_fountain_defense'],
  ['riftstriker', 'close_combat_disruption'], ['choruskeeper', 'support_causal_recovery'],
  ['warden', 'territory_crafting_conversion'], ['ledgerblade', 'duelist_counter_intent'],
  ['hearthrunner', 'survival_supply_rescue'], ['horizon_seer', 'dimensional_information']
]);
const championNames = new Map([
  ['pathfinder', 'Pathfinder'], ['bulwark', 'Bulwark'], ['riftstriker', 'Riftstriker'], ['choruskeeper', 'Choruskeeper'],
  ['warden', 'Warden'], ['ledgerblade', 'Ledgerblade'], ['hearthrunner', 'Hearthrunner'], ['horizon_seer', 'Horizon Seer']
]);
const enemyRoles = new Set(['seam_denial', 'resource_raid', 'record_disruption', 'fountain_siege', 'escort_hunt', 'time_window_control', 'anchor_sabotage', 'cutset_flank']);
const loreTruth = new Map([['fact', 'verified'], ['claim', 'contested'], ['perspective', 'situated'], ['unreliable', 'unverified']]);
const forbiddenKeys = new Set(['$ref', 'ref', 'reference', 'references', 'alias', 'aliases', 'localization', 'localizations', 'locale', 'locales']);
const requiredTellChannels = ['visual', 'pattern', 'text', 'audio', 'haptic'];

function readJson(path) {
  try { return JSON.parse(readFileSync(path, 'utf8')); }
  catch (error) { throw new Error(`cannot parse JSON at ${path}: ${error.message}`); }
}

function fail(errors, message) { errors.push(message); }
function isObject(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }
function sameSet(actual, expected) { return actual.length === expected.length && actual.every((value) => expected.includes(value)); }

function rejectIndirections(value, location, errors) {
  if (Array.isArray(value)) value.forEach((child, index) => rejectIndirections(child, `${location}[${index}]`, errors));
  else if (isObject(value)) {
    for (const [key, child] of Object.entries(value)) {
      if (forbiddenKeys.has(key.toLowerCase())) fail(errors, `${location}.${key}: references, aliases, and localization indirections are forbidden`);
      rejectIndirections(child, `${location}.${key}`, errors);
    }
  } else if (typeof value === 'string' && /(?:https?|file|data):\/\//i.test(value)) {
    fail(errors, `${location}: external URI indirection is forbidden`);
  }
}

function ids(records, label, errors) {
  if (!Array.isArray(records)) { fail(errors, `${label}: expected array`); return []; }
  const found = [];
  for (const [index, record] of records.entries()) {
    if (!isObject(record) || !/^[a-z][a-z0-9_]{2,63}$/.test(record.id ?? '')) fail(errors, `${label}[${index}]: stable snake_case id required`);
    else found.push(record.id);
  }
  if (new Set(found).size !== found.length) fail(errors, `${label}: duplicate ids`);
  return found;
}

function checkTells(record, location, errors) {
  if (!isObject(record.tells)) return fail(errors, `${location}: accessible tells required`);
  for (const channel of requiredTellChannels) if (typeof record.tells[channel] !== 'string' || record.tells[channel].trim() === '') fail(errors, `${location}.tells.${channel}: non-empty accessible tell required`);
}

function checkDimensions(dimensions, errors) {
  if (!Array.isArray(dimensions) || dimensions.length !== 9) return fail(errors, 'dimensions: D4-D12 catalog required');
  for (let index = 0; index < 9; index += 1) {
    const record = dimensions[index]; const d = index + 4;
    if (!isObject(record) || record.dimension !== d) { fail(errors, `dimensions[${index}]: expected D${d}`); continue; }
    const axes = Array.from({ length: d }, (_, axis) => `x${axis + 1}`);
    if (!Array.isArray(record.axes) || !sameSet(record.axes, axes)) fail(errors, `D${d}: ordered literal axes x1..x${d} required`);
    if (record.plane_count !== (d * (d - 1)) / 2) fail(errors, `D${d}: wrong coordinate-plane count`);
    if (record.new_axis !== `x${d}` || typeof record.operational_consequence !== 'string' || record.operational_consequence.length < 32) fail(errors, `D${d}: operational new-axis consequence required`);
  }
}

function checkTraining(codex, entitySets, errors) {
  const contracts = codex.training_contracts;
  if (!Array.isArray(contracts) || contracts.length !== 34) return fail(errors, 'training_contracts: exact 34 contracts required');
  const expected = [];
  for (const [kind, entities] of Object.entries(entitySets)) for (const id of entities) expected.push(`${kind}:${id}`);
  const seen = new Set();
  for (const [index, contract] of contracts.entries()) {
    if (!isObject(contract)) { fail(errors, `training_contracts[${index}]: object required`); continue; }
    const key = `${contract.actor_kind}:${contract.entity_id}`;
    if (!expected.includes(key) || seen.has(key)) fail(errors, `training_contracts[${index}]: unknown or duplicate actor contract ${key}`);
    seen.add(key);
    const prefix = `training.${contract.actor_kind}.${contract.entity_id}.v1`;
    const fallback = `fallback.${contract.actor_kind}.${contract.entity_id}.v1`;
    if (contract.training_label !== prefix || contract.fallback_policy !== fallback) fail(errors, `training_contracts[${index}]: exact training label and deterministic fallback required`);
    if (contract.observation_contract !== 'bounded_observation_v1' || contract.action_contract !== 'legal_intent_v1') fail(errors, `training_contracts[${index}]: bounded observation and legal intent contracts required`);
  }
  if (seen.size !== expected.length) fail(errors, 'training_contracts: every authored actor needs one exact fallback contract');
}

export function validateCodex(codex, schema = undefined) {
  const errors = [];
  if (!isObject(codex)) return { ok: false, errors: ['codex: root object required'] };
  rejectIndirections(codex, 'codex', errors);
  if (schema !== undefined) {
    if (!isObject(schema) || schema.title !== 'Latticewake Roster Codex V1') fail(errors, 'schema: expected roster codex schema identity');
    rejectIndirections({...schema, $schema: undefined}, 'schema', errors);
  }
  const rootKeys = ['content_id', 'schema_version', 'runtime_authority', 'authoring', 'fixed_limits', 'control_contract', 'encounter_accessibility', 'training_contracts', 'dimensions', 'factions', 'champions', 'echo_types', 'enemy_lineages', 'world_bosses', 'lore'];
  if (!sameSet(Object.keys(codex).sort(), rootKeys.sort())) fail(errors, 'codex: unknown or missing root field');
  if (codex.content_id !== 'latticewake-roster-codex-v1' || codex.schema_version !== 'latticewake-roster-codex-v1') fail(errors, 'codex: immutable content and schema identity required');
  if (codex.runtime_authority !== false) fail(errors, 'codex: runtime_authority must remain false');
  if (codex.authoring?.evidence_level !== 'E1') fail(errors, 'authoring: this package is E1 only');
  if (codex.authoring?.resource_budget?.max_decision_observation_nodes !== 2048 || codex.authoring?.resource_budget?.max_serialized_observation_bytes !== 65536 || codex.authoring?.resource_budget?.max_search_expansions !== 8192 || codex.authoring?.resource_budget?.fallback_deadline_ticks !== 2) fail(errors, 'authoring: fixed AI resource budget required');
  const limits = { dimensions: 9, factions: 5, champions: 8, echo_types: 12, enemy_lineages: 8, world_bosses: 6, training_contracts: 34, abilities_per_champion: 4, consumable_slots: 2, minimum_boss_components: 3 };
  for (const [key, expected] of Object.entries(limits)) if (codex.fixed_limits?.[key] !== expected) fail(errors, `fixed_limits.${key}: expected ${expected}`);
  if (!sameSet(codex.control_contract?.abilities ?? [], ['Q', 'W', 'E', 'R']) || !sameSet(codex.control_contract?.consumables ?? [], ['D', 'F']) || !Array.isArray(codex.control_contract?.movement?.default_keyboard) || codex.control_contract.movement.default_keyboard.join('|') !== 'ArrowUp|ArrowDown|ArrowLeft|ArrowRight') fail(errors, 'control_contract: arrow movement plus Q/W/E/R and D/F semantic controls required');
  if (!String(codex.control_contract?.hardware_policy ?? '').includes('never change topology')) fail(errors, 'control_contract: hardware tiers cannot change gameplay');
  if (!isObject(codex.encounter_accessibility) || !sameSet(codex.encounter_accessibility.critical_signal_channels ?? [], requiredTellChannels) || !String(codex.encounter_accessibility.counterplay_rule ?? '').includes('recovery route') || !String(codex.encounter_accessibility.color_rule ?? '').includes('never')) fail(errors, 'encounter_accessibility: multi-channel tells, counterplay, and color safety required');
  checkDimensions(codex.dimensions, errors);
  const factionIds = ids(codex.factions, 'factions', errors);
  if (factionIds.length !== 5 || codex.factions?.some((f) => !Array.isArray(f.habitats) || !Array.isArray(f.survival_pressures) || f.habitats.length === 0 || f.survival_pressures.length === 0)) fail(errors, 'factions: habitat and survival pressure required');
  const championIds = ids(codex.champions, 'champions', errors);
  if (championIds.length !== 8 || !sameSet(championIds.sort(), [...championRoles.keys()].sort())) fail(errors, 'champions: all eight named archetypes required');
  for (const champion of codex.champions ?? []) {
    if (championRoles.get(champion.id) !== champion.role || championNames.get(champion.id) !== champion.name) fail(errors, `champions.${champion.id}: invalid role or named archetype`);
    if (!Array.isArray(champion.abilities) || champion.abilities.length !== 4 || !sameSet(champion.abilities.map((ability) => ability.slot), ['Q', 'W', 'E', 'R']) || champion.abilities.some((ability) => typeof ability.intent !== 'string' || ability.intent.length < 12)) fail(errors, `champions.${champion.id}: Q/W/E/R ability intents required`);
    if (!isObject(champion.consumables) || Object.keys(champion.consumables).sort().join('|') !== 'D|F') fail(errors, `champions.${champion.id}: D/F consumables required`);
    checkTells(champion, `champions.${champion.id}`, errors);
  }
  const echoIds = ids(codex.echo_types, 'echo_types', errors);
  if (echoIds.length !== 12 || codex.echo_types?.some((echo) => typeof echo.morphology !== 'string' || typeof echo.doctrine !== 'string' || typeof echo.habitat !== 'string' || typeof echo.pressure !== 'string')) fail(errors, 'echo_types: 12 distinct morphology, doctrine, habitat, and pressure records required');
  for (const echo of codex.echo_types ?? []) checkTells(echo, `echo_types.${echo.id}`, errors);
  const enemyIds = ids(codex.enemy_lineages, 'enemy_lineages', errors);
  if (enemyIds.length !== 8 || codex.enemy_lineages?.some((enemy) => !enemyRoles.has(enemy.role) || !factionIds.includes(enemy.faction) || typeof enemy.method !== 'string')) fail(errors, 'enemy_lineages: eight player-legible roles with known factions required');
  const bossIds = ids(codex.world_bosses, 'world_bosses', errors);
  if (bossIds.length !== 6 || codex.world_bosses?.some((boss) => !Array.isArray(boss.components) || boss.components.length < 3 || !factionIds.includes(boss.faction) || typeof boss.strategy !== 'string' || typeof boss.consequence !== 'string')) fail(errors, 'world_bosses: six multi-component bosses with strategy and consequence required');
  for (const boss of codex.world_bosses ?? []) checkTells(boss, `world_bosses.${boss.id}`, errors);
  ids(codex.lore, 'lore', errors);
  const loreKinds = new Set();
  for (const entry of codex.lore ?? []) {
    loreKinds.add(entry.kind);
    if (loreTruth.get(entry.kind) !== entry.truth_status || !factionIds.includes(entry.source_faction) || typeof entry.text !== 'string' || entry.text.length < 20) fail(errors, `lore.${entry.id}: declared kind must have its exact truth status and known perspective`);
  }
  if (!sameSet([...loreKinds].sort(), [...loreTruth.keys()].sort())) fail(errors, 'lore: fact, claim, perspective, and unreliable entries required');
  checkTraining(codex, { champion: championIds, echo: echoIds, enemy: enemyIds, boss: bossIds }, errors);
  return { ok: errors.length === 0, errors };
}

export function validatePaths(codexPath = defaultCodexPath, schemaPath = defaultSchemaPath) {
  return validateCodex(readJson(codexPath), readJson(schemaPath));
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const result = validatePaths(process.argv[2] ?? defaultCodexPath, process.argv[3] ?? defaultSchemaPath);
  if (!result.ok) { process.stderr.write(`roster-codex-v1 validation failed\n${result.errors.map((error) => `- ${error}`).join('\n')}\n`); process.exitCode = 1; }
  else process.stdout.write('roster-codex-v1 validation passed (E1 authoring-only; runtime_authority=false)\n');
}
