import {createHash} from 'node:crypto';

const ID = /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/u;
const SLOTS = Object.freeze(['Q', 'W', 'E', 'R', 'D', 'F']);
const REQUIRED_MODALITIES = Object.freeze(['shape', 'motion', 'audio', 'haptic', 'caption']);
const allowedRoot = new Set(['schema', 'runtime_authority', 'catalog', 'factions', 'tells', 'champions', 'echo_types', 'bosses', 'lore_records']);

const fail = (message) => { throw new Error(`enemy champion codex rejected: ${message}`); };
const object = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);
const array = (value, label) => { if (!Array.isArray(value)) fail(`${label} must be an array`); return value; };
const string = (value, label) => { if (typeof value !== 'string' || !value.trim()) fail(`${label} must be a non-empty string`); return value; };
const integer = (value, label, minimum = 1, maximum = Number.MAX_SAFE_INTEGER) => {
  if (!Number.isSafeInteger(value) || value < minimum || value > maximum) fail(`${label} is out of range`);
  return value;
};
const id = (value, label) => { if (typeof value !== 'string' || !ID.test(value)) fail(`${label} is not a stable id`); return value; };
const unique = (values, label) => { if (new Set(values).size !== values.length) fail(`${label} contains duplicates`); };
const planeBounded = (plane, maximum, label) => {
  const match = /^x(\d+)-x(\d+)$/u.exec(plane);
  if (!match || match[1] === match[2] || Number(match[1]) < 1 || Number(match[2]) < 1 ||
    Number(match[1]) > maximum || Number(match[2]) > maximum) fail(`${label} is outside declared dimensional limits`);
};

export function canonicalJson(value) {
  const normalize = (input) => {
    if (Array.isArray(input)) {
      const normalized = input.map(normalize);
      // Every authored array in this proposal is a set of declarations or
      // references; phase order is named by its stable id, never array index.
      // Sort all arrays by their already canonical representation so a source
      // reordering cannot change a review digest.
      return normalized.sort((left, right) => JSON.stringify(left).localeCompare(JSON.stringify(right), 'en', {numeric: false}));
    }
    if (!object(input)) return input;
    return Object.fromEntries(Object.keys(input).sort().map((key) => [key, normalize(input[key])]));
  };
  return JSON.stringify(normalize(value));
}

export function sha256(value) { return createHash('sha256').update(value).digest('hex'); }

function requireExactKeys(value, expected, label) {
  if (!object(value)) fail(`${label} must be an object`);
  const actual = Object.keys(value).sort();
  const wanted = [...expected].sort();
  if (actual.length !== wanted.length || actual.some((entry, index) => entry !== wanted[index])) {
    fail(`${label} has unknown or missing fields`);
  }
}

function validateTell(tell) {
  requireExactKeys(tell, ['id', 'name_key', 'modalities', 'color_only', 'lead_ticks', 'description'], `tell ${tell?.id ?? '<unknown>'}`);
  id(tell.id, 'tell id'); string(tell.name_key, `${tell.id}.name_key`);
  const modalities = array(tell.modalities, `${tell.id}.modalities`);
  unique(modalities, `${tell.id}.modalities`);
  for (const modality of REQUIRED_MODALITIES) if (!modalities.includes(modality)) fail(`${tell.id} lacks ${modality} accessible tell`);
  if (tell.color_only !== false) fail(`${tell.id} is color-only`);
  integer(tell.lead_ticks, `${tell.id}.lead_ticks`, 6, 1800); string(tell.description, `${tell.id}.description`);
}

function validateAction(action, slot, actorId, tellIds) {
  requireExactKeys(action, ['id', 'tell_id', 'counter', 'maximum_targets', 'maximum_duration_ticks'], `${actorId}.${slot}`);
  id(action.id, `${actorId}.${slot}.id`);
  if (!tellIds.has(action.tell_id)) fail(`${actorId}.${slot} has unresolved tell ${action.tell_id}`);
  string(action.counter, `${actorId}.${slot}.counter`);
  integer(action.maximum_targets, `${actorId}.${slot}.maximum_targets`, 1, 32);
  integer(action.maximum_duration_ticks, `${actorId}.${slot}.maximum_duration_ticks`, 1, 14400);
}

function validateActor(actor, kind, factionIds, tellIds, allActorIds) {
  const required = ['id', 'name_key', 'summary_key', 'faction_id', 'origin', 'relationships', 'embodiment', 'field_limits', 'dimensional_limits', 'kit', 'observation', 'tactics', 'counters', 'accessible_tell_ids', 'outcomes', 'content_intensity'];
  if (kind === 'boss') required.push('components', 'phases');
  requireExactKeys(actor, required, `${kind} ${actor?.id ?? '<unknown>'}`);
  id(actor.id, `${kind} id`); string(actor.name_key, `${actor.id}.name_key`); string(actor.summary_key, `${actor.id}.summary_key`);
  if (!factionIds.has(actor.faction_id)) fail(`${actor.id} has unresolved faction ${actor.faction_id}`);
  if (actor.origin.length < 30) fail(`${actor.id} origin is not lore-rich`);
  const relationshipTargets = array(actor.relationships, `${actor.id}.relationships`).map((edge) => {
    requireExactKeys(edge, ['target_id', 'relation'], `${actor.id}.relationship`); string(edge.relation, `${actor.id}.relationship relation`); return edge.target_id;
  });
  for (const target of relationshipTargets) if (!allActorIds.has(target)) fail(`${actor.id} has unresolved relationship ${target}`);
  requireExactKeys(actor.embodiment, ['body_plan', 'materials', 'energy_interface'], `${actor.id}.embodiment`);
  if (!Array.isArray(actor.embodiment.materials) || actor.embodiment.materials.length === 0 ||
    !string(actor.embodiment.body_plan, `${actor.id}.body_plan`) || !string(actor.embodiment.energy_interface, `${actor.id}.energy_interface`)) fail(`${actor.id} has invalid embodiment`);
  requireExactKeys(actor.field_limits, ['maximum_field_energy', 'cooldown_ticks', 'law'], `${actor.id}.field_limits`);
  integer(actor.field_limits.maximum_field_energy, `${actor.id}.maximum_field_energy`, 1, 1000000);
  integer(actor.field_limits.cooldown_ticks, `${actor.id}.cooldown_ticks`, 1, 7200); string(actor.field_limits.law, `${actor.id}.field law`);
  const limits = actor.dimensional_limits;
  requireExactKeys(limits, ['minimum_dimension', 'maximum_dimension', 'legal_planes', 'forbidden'], `${actor.id}.dimensional_limits`);
  integer(limits.minimum_dimension, `${actor.id}.minimum_dimension`, 4, 12); integer(limits.maximum_dimension, `${actor.id}.maximum_dimension`, limits.minimum_dimension, 12);
  const legalPlanes = array(limits.legal_planes, `${actor.id}.legal_planes`); unique(legalPlanes, `${actor.id}.legal_planes`);
  for (const plane of legalPlanes) planeBounded(plane, limits.maximum_dimension, `${actor.id}.legal plane`);
  string(limits.forbidden, `${actor.id}.forbidden law`);
  requireExactKeys(actor.kit, SLOTS, `${actor.id}.kit`);
  const kitIds = [];
  for (const slot of SLOTS) { validateAction(actor.kit[slot], slot, actor.id, tellIds); kitIds.push(actor.kit[slot].id); }
  unique(kitIds, `${actor.id}.kit action ids`);
  requireExactKeys(actor.observation, ['bounded_inputs', 'forbidden_inputs', 'legal_intents_only'], `${actor.id}.observation`);
  if (actor.observation.legal_intents_only !== true) fail(`${actor.id} lacks legal intent boundary`);
  const bounded = array(actor.observation.bounded_inputs, `${actor.id}.bounded observations`);
  const forbidden = array(actor.observation.forbidden_inputs, `${actor.id}.forbidden observations`);
  if (bounded.length < 2 || bounded.length > 12 || forbidden.length < 2 || forbidden.length > 12 ||
    bounded.some((entry) => typeof entry !== 'string' || entry.length > 100 || /hidden|future|private|omniscient|unbounded|all[ -]|global|entire/iu.test(entry))) fail(`${actor.id} has omniscient or hidden observation`);
  if (!forbidden.some((entry) => /hidden/iu.test(entry))) fail(`${actor.id} does not explicitly forbid hidden state`);
  if (array(actor.tactics, `${actor.id}.tactics`).length < 2 || array(actor.counters, `${actor.id}.counters`).length < 2) fail(`${actor.id} lacks tactics or counters`);
  const accessible = array(actor.accessible_tell_ids, `${actor.id}.accessible tells`); unique(accessible, `${actor.id}.accessible tells`);
  if (accessible.length < 2) fail(`${actor.id} lacks accessible tells`); for (const tellId of accessible) if (!tellIds.has(tellId)) fail(`${actor.id} has unresolved accessible tell ${tellId}`);
  requireExactKeys(actor.outcomes, ['retreat', 'defeat', 'reconciliation', 'successor'], `${actor.id}.outcomes`);
  for (const outcome of Object.values(actor.outcomes)) if (typeof outcome !== 'string' || outcome.length < 12) fail(`${actor.id} lacks a complete outcome`);
  requireExactKeys(actor.content_intensity, ['violence', 'deception', 'themes', 'player_controls'], `${actor.id}.content_intensity`);
  if (!['none','low','moderate','high'].includes(actor.content_intensity.violence) || !['none','low','moderate','high'].includes(actor.content_intensity.deception) || !Array.isArray(actor.content_intensity.themes) || actor.content_intensity.themes.length > 8 || !Array.isArray(actor.content_intensity.player_controls) || actor.content_intensity.player_controls.length === 0 || actor.content_intensity.player_controls.length > 8) fail(`${actor.id} lacks content intensity controls`);
  return kitIds.join('|');
}

function validateBoss(boss, tellIds) {
  const components = array(boss.components, `${boss.id}.components`);
  if (components.length < 2 || components.length > 8) fail(`${boss.id} boss component count is not two through eight`);
  const componentIds = new Set();
  for (const component of components) {
    requireExactKeys(component, ['id', 'role', 'material', 'counter', 'tell_id'], `${boss.id}.component`); id(component.id, `${boss.id}.component id`);
    if (componentIds.has(component.id)) fail(`${boss.id} duplicate component`); componentIds.add(component.id);
    string(component.role, `${boss.id}.component role`); string(component.material, `${boss.id}.component material`); string(component.counter, `${boss.id}.component counter`);
    if (!tellIds.has(component.tell_id)) fail(`${boss.id} unresolved component tell`);
  }
  const phases = array(boss.phases, `${boss.id}.phases`);
  if (phases.length < 2 || phases.length > 6) fail(`${boss.id} has infinite or invalid phase count`);
  const phaseIds = new Set(); const seenComponents = new Set();
  for (const phase of phases) {
    requireExactKeys(phase, ['id', 'maximum_duration_ticks', 'active_component_ids', 'transition_counter', 'tell_id'], `${boss.id}.phase`); id(phase.id, `${boss.id}.phase id`);
    if (phaseIds.has(phase.id)) fail(`${boss.id} duplicate phase`); phaseIds.add(phase.id);
    integer(phase.maximum_duration_ticks, `${boss.id}.${phase.id} maximum duration`, 1, 14400); string(phase.transition_counter, `${boss.id}.${phase.id} counter`);
    if (!tellIds.has(phase.tell_id)) fail(`${boss.id} unresolved phase tell`);
    const active = array(phase.active_component_ids, `${boss.id}.${phase.id}.active components`); if (active.length < 1 || active.length > 8) fail(`${boss.id}.${phase.id} has no active components`); unique(active, `${boss.id}.${phase.id}.active components`);
    for (const componentId of active) { if (!componentIds.has(componentId)) fail(`${boss.id} phase has unresolved component ${componentId}`); seenComponents.add(componentId); }
  }
  for (const componentId of componentIds) if (!seenComponents.has(componentId)) fail(`${boss.id} has orphaned component ${componentId}`);
}

export function validateCodex(codex, localization) {
  if (!object(codex)) fail('root must be an object');
  requireExactKeys(codex, [...allowedRoot], 'root');
  if (codex.schema !== 'latticewake/content/enemy-champion-codex/v1') fail('wrong schema');
  if (codex.runtime_authority !== false || codex.catalog?.proposal_status !== 'proposal-only') fail('runtime authority must remain proposal-only false');
  requireExactKeys(codex.catalog, ['id', 'version', 'maximum_dimension', 'proposal_status'], 'catalog');
  if (codex.catalog.id !== 'enemy-champion-codex' || codex.catalog.version !== 1 || codex.catalog.maximum_dimension < 4 || codex.catalog.maximum_dimension > 12) fail('invalid catalog dimensional range');
  const factions = array(codex.factions, 'factions'); if (factions.length < 4 || factions.length > 16) fail('faction budget exceeded');
  const factionIds = new Set();
  for (const faction of factions) { requireExactKeys(faction, ['id', 'name_key', 'culture', 'belief', 'politics', 'species_identity', 'moral_independence'], 'faction'); id(faction.id, 'faction id'); if (factionIds.has(faction.id)) fail('duplicate faction'); factionIds.add(faction.id); if (faction.moral_independence !== true) fail(`${faction.id} permits hostile moral essentialism`); for (const field of ['culture','belief','politics','species_identity']) string(faction[field], `${faction.id}.${field}`); }
  const tells = array(codex.tells, 'tells'); if (tells.length < 6 || tells.length > 64) fail('tell budget exceeded'); const tellIds = new Set(); for (const tell of tells) { validateTell(tell); if (tellIds.has(tell.id)) fail('duplicate tell'); tellIds.add(tell.id); }
  const actors = [...array(codex.champions, 'champions'), ...array(codex.echo_types, 'echo_types'), ...array(codex.bosses, 'bosses')];
  if (codex.champions.length < 12 || codex.champions.length > 64) fail('champion budget exceeded'); if (codex.echo_types.length < 3 || codex.echo_types.length > 24) fail('Echo budget exceeded'); if (codex.bosses.length < 3 || codex.bosses.length > 16) fail('boss budget exceeded');
  const actorIds = new Set(); for (const actor of actors) { id(actor.id, 'actor id'); if (actorIds.has(actor.id)) fail('duplicate actor id'); actorIds.add(actor.id); }
  const kitSignatures = new Set(); const kitSets = [];
  const validateUniqueKit = (actor, signature) => {
    if (kitSignatures.has(signature)) fail(`duplicate kit ${actor.id}`);
    const actionIds = new Set(signature.split('|'));
    for (const previous of kitSets) {
      const overlap = [...actionIds].filter((actionId) => previous.actionIds.has(actionId)).length;
      if (overlap >= 5) fail(`near-clone kit ${actor.id} overlaps ${previous.id} in ${overlap} of six actions`);
    }
    kitSignatures.add(signature); kitSets.push({id: actor.id, actionIds});
  };
  for (const champion of codex.champions) validateUniqueKit(champion, validateActor(champion, 'champion', factionIds, tellIds, actorIds));
  for (const echo of codex.echo_types) validateUniqueKit(echo, validateActor(echo, 'echo', factionIds, tellIds, actorIds));
  for (const boss of codex.bosses) { validateUniqueKit(boss, validateActor(boss, 'boss', factionIds, tellIds, actorIds)); validateBoss(boss, tellIds); }
  const loreRecords = array(codex.lore_records, 'lore_records'); if (loreRecords.length > 32) fail('lore budget exceeded'); const loreIds = new Set(); for (const record of loreRecords) {
    requireExactKeys(record, ['id', 'subject_id', 'plural_perspectives', 'deception_protocol', 'content_intensity'], 'lore record'); id(record.id, 'lore id'); if (loreIds.has(record.id)) fail('duplicate lore record'); loreIds.add(record.id);
    if (record.subject_id !== 'kindly-null' && !actorIds.has(record.subject_id)) fail(`unresolved lore subject ${record.subject_id}`);
    const perspectives = array(record.plural_perspectives, `${record.id}.perspectives`); if (perspectives.length < 3) fail(`${record.id} lacks plural perspectives`);
    for (const perspective of perspectives) { if (!object(perspective) || !['contested','partial','corroborated'].includes(perspective.confidence)) fail(`${record.id} invalid perspective`); string(perspective.speaker, `${record.id}.speaker`); string(perspective.claim, `${record.id}.claim`); }
    const protocol = record.deception_protocol; if (!object(protocol) || protocol.never_omniscient !== true || protocol.never_forces_choice !== true) fail(`${record.id} deception is omniscient or coercive`);
    if (array(protocol.planted_evidence, `${record.id}.planted evidence`).length < 1 || array(protocol.discoverable_counterevidence, `${record.id}.counterevidence`).length < 2) fail(`${record.id} lacks discoverable counterevidence`);
    string(protocol.delayed_confrontation, `${record.id}.delayed confrontation`); if (!object(record.content_intensity) || !string(record.content_intensity.opt_out, `${record.id}.opt out`)) fail(`${record.id} lacks intensity metadata`);
  }
  if (!object(localization)) fail('localization must be an object');
  const keys = new Set();
  for (const faction of codex.factions) keys.add(faction.name_key); for (const tell of codex.tells) keys.add(tell.name_key);
  for (const actor of actors) { keys.add(actor.name_key); keys.add(actor.summary_key); }
  for (const key of keys) if (typeof localization[key] !== 'string' || !localization[key].trim()) fail(`missing localization ${key}`);
  for (const key of Object.keys(localization)) {
    if (!keys.has(key)) fail(`unexpected localization ${key}`);
    if (typeof localization[key] !== 'string' || !localization[key].trim()) fail(`invalid localization ${key}`);
  }
  return {actors: actors.length, champions: codex.champions.length, echo_types: codex.echo_types.length, bosses: codex.bosses.length, tells: tells.length, localization_keys: keys.size};
}
