import {adaptAuthoredCatalog, ADAPTER_SCHEMA, canonicalJson, isTrustedAuthoredAdapter, sha256} from './catalog-adapter.mjs';

/** Offline Content Foundry v2.  This module emits proposals only. */
export const FOUNDRY_REQUEST_SCHEMA = 'latticewake/content-foundry-request/v2';
export const CONTENT_PROPOSAL_SCHEMA = 'latticewake/content-proposal/v2';
export const QD_ARCHIVE_SCHEMA = 'latticewake/content-quality-diversity-archive/v1';
export const FOUNDRY_ID = 'latticewake.content-foundry.deterministic-grammar';
export const FOUNDRY_VERSION = '2.0.0';
export const FOUNDRY_VALIDATOR_VERSION = '2.0.0';
export const REVIEW_ARTIFACT_SCHEMA = 'latticewake/content-review-artifact/v1';

const SLOTS = Object.freeze(['Q', 'W', 'E', 'R', 'D', 'F']);
const ACTOR_CLASSES = Object.freeze(['allied', 'enemy', 'ghost', 'boss']);
const HARD_LIMITS = Object.freeze({
  maxNodes: 128,
  maxEdges: 256,
  maxOutputBytes: 512 * 1024,
  maxWorkUnits: 100_000,
  maxSources: 512,
  maxPhraseBytes: 512,
  maxStreamChunkNodes: 32,
  maxArchiveCells: 128,
  maxArchiveCandidates: 128,
  maxArchiveRejectionReceipts: 64,
});
const DEFAULT_TELL_ID = 'tell.seam.preview';
const DEFAULT_COUNTER_ID = 'traversal.d4.garden-x1-x4-return';
// A normalized request context is an internal capability.  Keeping it in a
// module-private WeakSet prevents exported validation from accepting an
// arbitrary `{adapter: ...}` object as an authority bypass.
const FACTORY_CONTEXTS = new WeakSet();

export class ContentFactoryError extends Error {
  constructor(code, message, receipt = undefined) {
    super(message);
    this.name = 'ContentFactoryError';
    this.code = code;
    this.receipt = receipt;
  }
}

function fail(condition, code, message, receipt = undefined) {
  if (!condition) throw new ContentFactoryError(code, message, receipt);
}

function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function positive(value) { return Number.isSafeInteger(value) && value > 0; }

function clone(value) { return structuredClone(value); }

function sorted(values, key = (value) => value.id) {
  return [...values].sort((left, right) => String(key(left)).localeCompare(String(key(right)), 'en-US'));
}

function stable(value) { return canonicalJson(value); }

function normalizeWords(value) {
  return String(value).normalize('NFKC').toLocaleLowerCase('en-US').replace(/[^a-z0-9]+/gu, ' ').trim().split(/\s+/u).filter(Boolean);
}

function ngrams(value, width = 5) {
  const words = normalizeWords(value);
  const output = new Set();
  for (let index = 0; index + width <= words.length; index += 1) output.add(sha256(words.slice(index, index + width).join(' ')));
  return output;
}

function makeMeter(request, options) {
  let units = 0;
  let peak = 0;
  return {
    step(cost = 1, retained = undefined) {
      units += cost;
      fail(units <= request.budgets.max_work_units, 'work-cap', 'content generation exceeded its work budget', {work_units: units, published_nodes: 0});
      if (retained !== undefined) peak = Math.max(peak, Buffer.byteLength(stable(retained)));
      if (options.signal?.aborted === true || options.shouldCancel?.(units) === true ||
          (positive(request.budgets.cancel_after_work_units) && units >= request.budgets.cancel_after_work_units)) {
        throw new ContentFactoryError('cancelled', 'content generation cancelled before proposal publication', {work_units: units, published_nodes: 0});
      }
    },
    receipt() { return {work_units: units, estimated_peak_candidate_bytes: peak}; },
  };
}

function requestCounts(request) {
  const supplied = request.counts ?? {};
  const value = (primary, aliases = []) => {
    const selected = [primary, ...aliases].find((key) => supplied[key] !== undefined);
    return selected === undefined ? 1 : supplied[selected];
  };
  return {
    lore_motifs: value('lore_motifs', ['lore_motif']),
    allied: value('allied', ['allied_champions', 'champions']),
    enemy: value('enemy', ['enemy_champions']),
    ghost: value('ghost', ['ghosts']),
    boss: value('boss', ['bosses']),
    quest: value('quest', ['quests']),
    weather: value('weather', ['weather_arcs']),
    season_arc: value('season_arc', ['season_arcs']),
  };
}

function requestBudgets(request, adapter, counts) {
  const supplied = request.budgets ?? {};
  const defaults = adapter.resource_budget;
  const result = {
    max_nodes: supplied.max_nodes ?? HARD_LIMITS.maxNodes,
    max_edges: supplied.max_edges ?? HARD_LIMITS.maxEdges,
    max_output_bytes: supplied.max_output_bytes ?? HARD_LIMITS.maxOutputBytes,
    max_work_units: supplied.max_work_units ?? 20_000,
    max_stream_chunk_nodes: supplied.max_stream_chunk_nodes ?? HARD_LIMITS.maxStreamChunkNodes,
    max_active_actors: supplied.max_active_actors ?? defaults.max_active_actors ?? 4,
    max_active_tells: supplied.max_active_tells ?? defaults.max_active_tells ?? 8,
    max_weather_events: supplied.max_weather_events ?? defaults.max_active_weather_events ?? 1,
    cancel_after_work_units: supplied.cancel_after_work_units,
    max_archive_cells: supplied.max_archive_cells ?? HARD_LIMITS.maxArchiveCells,
    max_archive_candidates: supplied.max_archive_candidates ?? HARD_LIMITS.maxArchiveCandidates,
    max_rejection_receipts: supplied.max_rejection_receipts ?? HARD_LIMITS.maxArchiveRejectionReceipts,
  };
  for (const [key, limit] of Object.entries({max_nodes: HARD_LIMITS.maxNodes, max_edges: HARD_LIMITS.maxEdges,
    max_output_bytes: HARD_LIMITS.maxOutputBytes, max_work_units: HARD_LIMITS.maxWorkUnits,
    max_stream_chunk_nodes: HARD_LIMITS.maxStreamChunkNodes, max_archive_cells: HARD_LIMITS.maxArchiveCells,
    max_archive_candidates: HARD_LIMITS.maxArchiveCandidates, max_rejection_receipts: HARD_LIMITS.maxArchiveRejectionReceipts})) {
    fail(positive(result[key]) && result[key] <= limit, 'budget-cap', `${key} must be within the bounded Content Foundry cap`);
  }
  for (const key of ['max_active_actors', 'max_active_tells', 'max_weather_events']) fail(positive(result[key]), 'budget-cap', `${key} must be positive`);
  const requestedNodeCount = Object.values(counts).reduce((sum, count) => sum + count, 0);
  fail(Object.values(counts).every(positive), 'invalid-counts', 'all proposal category counts must be positive integers');
  fail(requestedNodeCount <= result.max_nodes, 'budget-cap', 'requested proposal categories exceed max_nodes');
  return result;
}

function sourcePins(request, adapter) {
  fail(Array.isArray(request.sources) && request.sources.length > 0 && request.sources.length <= HARD_LIMITS.maxSources,
    'missing-provenance', 'proposal requires a bounded source/license list');
  const ids = new Set();
  const origins = new Map(adapter.provenance.origins.map((origin) => [origin.id, origin]));
  let phrases = 0;
  const sources = sorted(request.sources).map((source) => {
    fail(object(source) && typeof source.id === 'string' && source.id.length > 0 && typeof source.license === 'string' && source.license.length > 0 &&
      /^[a-f0-9]{64}$/u.test(source.digest ?? '') && Array.isArray(source.protected_phrases), 'invalid-provenance', 'source provenance is incomplete');
    fail(!ids.has(source.id), 'invalid-provenance', `duplicate source ${source.id}`);
    const originId = source.origin_id ?? source.id;
    const origin = origins.get(originId);
    fail(origin !== undefined, 'unbound-provenance', `source ${source.id} is not bound to an adapted authored origin`);
    fail(source.license === origin.license, 'unbound-provenance', `source ${source.id} license does not match adapted origin ${originId}`);
    fail(source.digest === origin.digest, 'unbound-provenance', `source ${source.id} digest does not match adapted origin evidence ${originId}`);
    ids.add(source.id);
    phrases += source.protected_phrases.length;
    for (const phrase of source.protected_phrases) fail(typeof phrase === 'string' && Buffer.byteLength(phrase) <= HARD_LIMITS.maxPhraseBytes, 'invalid-provenance', 'protected phrase exceeds the bounded source budget');
    return {id: source.id, origin_id: originId, license: source.license, digest: source.digest, origin_digest: origin.digest, protected_phrases: [...source.protected_phrases]};
  });
  fail(phrases <= HARD_LIMITS.maxSources, 'invalid-provenance', 'protected phrase count exceeds the hard source budget');
  return sources;
}

function sourceFromRequest(request) {
  const candidate = request.authored_catalog ?? request.catalog_source ?? request.catalog;
  if (candidate?.schema === ADAPTER_SCHEMA) {
    fail(isTrustedAuthoredAdapter(candidate), 'untrusted-adapter', 'serialized or caller-forged adapter objects cannot establish authored authority');
    return candidate;
  }
  if (candidate?.catalog && candidate?.localization) return adaptAuthoredCatalog(candidate);
  if (request.catalog && request.localization) return adaptAuthoredCatalog({catalog: request.catalog, localization: request.localization});
  throw new ContentFactoryError('missing-authored-catalog', 'a strict authored catalog/localization adapter is required');
}

function normalizeRequest(request) {
  fail(object(request) && request.schema === FOUNDRY_REQUEST_SCHEMA, 'unsupported-request', `request schema must be ${FOUNDRY_REQUEST_SCHEMA}`);
  fail(object(request.generator) && request.generator.id === FOUNDRY_ID && request.generator.version === FOUNDRY_VERSION,
    'unpinned-generator', 'Content Foundry generator identity/version must be pinned');
  fail(typeof request.seed === 'string' && /^(?:0|[1-9][0-9]{0,19})$/u.test(request.seed), 'invalid-seed', 'seed must be a canonical unsigned decimal string');
  const adapter = sourceFromRequest(request);
  const pin = request.catalog_pin ?? request.catalog?.catalog_pin;
  if (pin !== undefined) {
    fail(object(pin) && pin.id === adapter.catalog_pin.id && pin.generation === adapter.catalog_pin.generation && pin.digest === adapter.catalog_pin.digest &&
      (pin.localization_digest === undefined || pin.localization_digest === adapter.catalog_pin.localization_digest),
    'stale-catalog-pin', 'request catalog generation/digest does not match the authored adapter');
  }
  const constraints = request.constraints ?? {};
  fail(constraints.dimension === 4, 'unsupported-dimension', 'the first Content Foundry tranche is authored D4 only');
  fail(Array.isArray(constraints.world_ids) && constraints.world_ids.length > 0 && constraints.world_ids.every((id) => typeof id === 'string'), 'invalid-envelope', 'world_ids are required');
  fail(Array.isArray(constraints.climate_ids) && constraints.climate_ids.length > 0 && constraints.climate_ids.every((id) => typeof id === 'string'), 'invalid-envelope', 'climate_ids are required');
  fail(typeof constraints.required_axis === 'string' && /^x[1-4]$/u.test(constraints.required_axis) && constraints.axis_effect_material === true,
    'decorative-axis', 'the requested axis must be material and lawful D4');
  const world = adapter.indexes.worlds.find((entry) => constraints.world_ids.includes(entry.id));
  fail(world !== undefined, 'unsatisfiable', 'no requested world exists in the authored adapter');
  const weatherIds = new Set(world.climate.weather_grammar);
  fail(constraints.climate_ids.every((id) => weatherIds.has(id) || world.climate_zones?.some?.((zone) => zone.id === id) || id.startsWith('climate.')),
    'unsatisfiable', 'requested climate envelope is not admitted by the authored world');
  const counts = requestCounts(request);
  const budgets = requestBudgets(request, adapter, counts);
  const context = {request, adapter, counts, budgets, constraints: {...clone(constraints), world_ids: [...constraints.world_ids].sort(), climate_ids: [...constraints.climate_ids].sort()}, sources: sourcePins(request, adapter), world};
  FACTORY_CONTEXTS.add(context);
  return context;
}

function choose(entries, count, seedKey, meter) {
  const ordered = sorted(entries);
  fail(count <= ordered.length, 'unsatisfiable', `requested ${count} unique templates but only ${ordered.length} authored templates are available`);
  const start = Number(BigInt(`0x${sha256(seedKey).slice(0, 16)}`) % BigInt(ordered.length));
  const selected = [];
  for (let index = 0; index < count; index += 1) {
    selected.push(ordered[(start + index) % ordered.length]);
    meter.step();
  }
  return selected;
}

function stableId(kind, sourceId, request, index) {
  return `proposal.${kind}.${sha256([FOUNDRY_ID, FOUNDRY_VERSION, request.adapter.catalog_pin.digest, request.request.seed, kind, sourceId, index]).slice(0, 20)}`;
}

function axisDependency(constraints, kind) {
  return {axis_id: constraints.required_axis, material_effect: true, effect: kind === 'season_arc' ? 'season-weather-consequence-changes-route-law' : 'route-and-causal-identity-changes-with-axis'};
}

function presentation(entry) {
  return clone(entry.presentation);
}

function provenance(entry, request) {
  return {origin_id: entry.origin_id, source_ids: request.sources.map((source) => source.id), license_ids: request.sources.map((source) => source.license).sort(),
    source_bindings: request.sources.map(({id, origin_id, license, digest, origin_digest}) => ({id, origin_id, license, digest, origin_digest}))};
}

function factNode(entry, index, request, context) {
  const lore = entry;
  return {
    id: stableId('fact', entry.id, request, index), type: 'fact', kind: 'lore_motif', source_id: entry.id,
    presentation: presentation(entry), origin: provenance(entry, request), dimension: 4, required_axis: request.constraints.required_axis,
    axis_dependency: axisDependency(request.constraints, 'fact'),
    fact: {origin_fact: lore.origin_fact, doctrine: lore.doctrine, contradiction: lore.contradiction, motivation: lore.doctrine,
      relationships: [{kind: 'faction', source_id: lore.faction_id}, {kind: 'world', source_id: context.world.id}]},
  };
}

function actorNode(entry, actorClass, index, request, context, fact) {
  const source = entry;
  const ai = clone(source.ai);
  const kitRefs = Object.fromEntries(SLOTS.map((slot) => [slot, source.kit?.[slot]?.content_id ?? null]));
  const kitTellRefs = SLOTS.flatMap((slot) => context.byId.get(source.kit?.[slot]?.content_id)?.tell_ids ?? []);
  const tellRefs = [...new Set([...(source.tell_ids ?? []), ...kitTellRefs, DEFAULT_TELL_ID])].sort();
  const tellRecords = tellRefs.map((id) => context.byId.get(id));
  const factionId = source.faction_id ?? context.byId.get(source.lore_record_id)?.faction_id;
  const loreRecord = context.byId.get(source.lore_record_id);
  const sourcePersistence = clone(source.persistence);
  const grammar = {
    save_identity: sourcePersistence?.save_identity ?? source.id,
    injury: {state: 'bleeding-and-stability', persists: true, lethal: false, recovery_refs: sorted([...(source.counters ?? []), 'anchor.garden-gate'])},
    departure: {state: actorClass === 'boss' ? 'defeated-or-recovered' : 'retreat-or-defeat', recovery_route_ref: 'traversal.d4.garden-x1-x4-return', consequence: 'committed-at-command-boundary'},
  };
  return {
    id: stableId('actor', entry.id, request, index), type: 'actor', kind: actorClass, actor_class: actorClass, source_id: entry.id,
    presentation: presentation(entry), origin: provenance(entry, request), dimension: 4, required_axis: request.constraints.required_axis,
    axis_dependency: axisDependency(request.constraints, 'actor'),
    lore: {origin_fact: source.lore?.origin_fact ?? loreRecord?.origin_fact, doctrine: source.lore?.doctrine ?? loreRecord?.doctrine,
      contradiction: source.lore?.contradiction ?? loreRecord?.contradiction, motivation: source.lore?.doctrine ?? loreRecord?.doctrine},
    relationships: [{kind: 'motivated-by', source_id: fact.id}, {kind: 'faction', source_id: factionId}, {kind: 'lore-record', source_id: source.lore_record_id}],
    kit_refs: kitRefs, tell_refs: tellRefs, tells: tellRecords.map((tell) => ({source_id: tell.id, presentation: presentation(tell), modalities: [...tell.modalities].sort(), color_only: tell.color_only, timing: clone(tell.timing)})),
    counter_refs: [...new Set([...(source.counters ?? []), DEFAULT_COUNTER_ID])].sort(), fallback_ref: ai.fallback_id,
    ai: {observation_contract: ai.observation_contract, fallback_ref: ai.fallback_id, legal_intents_only: ai.legal_intents_only === true,
      hidden_information_required: false, forbidden_observations: [...(ai.forbidden_observations ?? [])].sort()},
    persistence: {source: sourcePersistence, grammar},
    injury: clone(grammar.injury), departure: clone(grammar.departure),
    boss_phase_graph: actorClass === 'boss' ? makeBossPhases(source, context) : undefined,
  };
}

function makeBossPhases(source, context) {
  const tellRefs = [...(source.tell_ids ?? [])].sort();
  const counters = [...(source.counters ?? [])].sort();
  const recovery = ['traversal.d4.garden-x1-x4-return', source.climate_patch?.weather_ids?.[0]].filter(Boolean);
  return {
    finite: true, initial_phase: 'telegraph', terminal_phase: 'defeated', max_phase_events: source.performance_cost?.max_phase_events ?? 3,
    phases: [
      {id: 'telegraph', warning_tell_refs: tellRefs, counter_refs: counters, recovery_refs: recovery, next_phase_ids: ['control-window']},
      {id: 'control-window', warning_tell_refs: tellRefs, counter_refs: counters, recovery_refs: recovery, next_phase_ids: ['recovery']},
      {id: 'recovery', warning_tell_refs: tellRefs, counter_refs: counters, recovery_refs: recovery, next_phase_ids: ['telegraph', 'defeated']},
      {id: 'defeated', terminal: true, warning_tell_refs: tellRefs, counter_refs: counters, recovery_refs: recovery, next_phase_ids: []},
    ],
  };
}

function eventNode(kind, entry, index, request, context, actors, facts, quests = []) {
  const source = entry;
  const firstActor = actors[0];
  if (kind === 'quest') {
    const boss = actors.find((actor) => actor.actor_class === 'boss');
    const weather = context.selectedWeather[0];
    return {
      id: stableId('event', entry.id, request, index), type: 'event', kind, source_id: entry.id,
      presentation: presentation(entry), origin: provenance(entry, request), dimension: 4, required_axis: request.constraints.required_axis,
      axis_dependency: axisDependency(request.constraints, kind),
      event: {time_basis: 'universe', precondition_refs: [...(source.preconditions ?? [])].sort(), counter_refs: [...(source.counterplay_refs ?? [])].sort(),
        causal_chain: clone(source.causal_chain), predecessor_actor_id: boss?.id, actor_consequences: actors.map((actor) => ({actor_id: actor.id, consequence: 'injury-or-departure-is-persisted'})),
        weather_refs: weather ? [weather.id] : [], no_retcon: true},
      relationships: [{kind: 'caused-by', source_id: boss?.id}, {kind: 'observes', source_id: firstActor?.id}, ...facts.map((fact) => ({kind: 'remembers', source_id: fact.id}))],
    };
  }
  if (kind === 'weather') {
    const tellRefs = [...(source.tell_ids ?? [])].sort();
    return {
      id: stableId('event', entry.id, request, index), type: 'event', kind, source_id: entry.id,
      presentation: presentation(entry), origin: provenance(entry, request), dimension: 4, required_axis: request.constraints.required_axis,
      axis_dependency: axisDependency(request.constraints, kind),
      event: {time_basis: 'universe', season_refs: [...(source.season_ids ?? [])].sort(), tell_refs: tellRefs,
        warning_tell_refs: tellRefs, forecast: clone(source.forecast), lethal: false, recovery: clone(source.counterplay),
        consequences: clone(source.consequences), actor_consequences: actors.map((actor) => ({actor_id: actor.id, consequence: 'forecasted-route-friction'}))},
      relationships: actors.map((actor) => ({kind: 'pressures', source_id: actor.id})),
    };
  }
  return {
    id: stableId('event', entry.id, request, index), type: 'event', kind: 'season_arc', source_id: context.season.id,
    presentation: presentation(context.season), origin: provenance(context.season, request), dimension: 4, required_axis: request.constraints.required_axis,
    axis_dependency: axisDependency(request.constraints, 'season_arc'),
    event: {time_basis: 'universe', clock_source: 'universe-time-and-world-forcing', world_id: context.world.id, season_ref: context.season.id,
      weather_refs: context.selectedWeather.map((weather) => weather.id), quest_refs: quests.map((quest) => quest.id),
      actor_consequences: actors.map((actor) => ({actor_id: actor.id, consequence: 'seasonal-doctrine-and-injury-memory-updated'})),
      recovery_route_refs: ['traversal.d4.garden-x1-x4-return']},
    relationships: [...context.selectedWeather.map((weather) => ({kind: 'activates-weather', source_id: weather.id})), ...quests.map((quest) => ({kind: 'changes-quest', source_id: quest.id}))],
  };
}

function buildEdges(nodes) {
  const edges = [];
  const link = (from, to, relation) => { if (from && to && from.id !== to.id) edges.push({from: from.id, to: to.id, relation}); };
  const facts = nodes.filter((node) => node.type === 'fact');
  const actors = nodes.filter((node) => node.type === 'actor');
  const quests = nodes.filter((node) => node.kind === 'quest');
  const weather = nodes.filter((node) => node.kind === 'weather');
  const arcs = nodes.filter((node) => node.kind === 'season_arc');
  for (const [index, actor] of actors.entries()) link(facts[index % facts.length], actor, 'motivates');
  for (const [index, actor] of actors.entries()) link(actor, actors[(index + 1) % actors.length], 'relationship');
  for (const quest of quests) {
    link(actors.find((actor) => actor.actor_class === 'boss'), quest, 'causes');
    link(actors.find((actor) => actor.actor_class === 'allied'), quest, 'resolves');
  }
  for (const event of weather) {
    link(actors.find((actor) => actor.actor_class === 'enemy') ?? actors[0], event, 'forecasts-consequence');
    for (const arc of arcs) link(event, arc, 'seasonal-input');
  }
  for (const arc of arcs) {
    for (const quest of quests) link(quest, arc, 'seasonal-consequence');
    link(facts[0], arc, 'seasonal-memory');
    for (const event of weather) link(arc, event, 'seasonal-governs');
  }
  return sorted(edges, (edge) => `${edge.from}|${edge.to}|${edge.relation}`);
}

function sourceMap(adapter) {
  const map = new Map();
  for (const [category, entries] of Object.entries(adapter.indexes)) {
    if (category === 'actors') continue;
    for (const entry of entries) map.set(entry.id, {...entry, _category: category});
  }
  return map;
}

function overlap(nodes, sources) {
  const protectedFingerprints = new Map();
  for (const source of sources) for (const phrase of source.protected_phrases) for (const fingerprint of ngrams(phrase)) protectedFingerprints.set(fingerprint, source.id);
  const collisions = [];
  const candidateFingerprints = new Set();
  for (const node of nodes) {
    const prose = [node.presentation?.name_key, node.presentation?.summary_key, node.lore?.origin_fact, node.lore?.doctrine, node.lore?.contradiction].filter(Boolean).join(' ');
    for (const fingerprint of ngrams(prose)) {
      candidateFingerprints.add(fingerprint);
      if (protectedFingerprints.has(fingerprint)) collisions.push({node_id: node.id, source_id: protectedFingerprints.get(fingerprint), fingerprint});
    }
  }
  return {algorithm: 'sha256-protected-five-word-v1', ngram_width: 5, candidate_fingerprint_count: candidateFingerprints.size, protected_fingerprint_count: protectedFingerprints.size,
    collision_count: collisions.length, collisions: sorted(collisions, (entry) => `${entry.node_id}|${entry.source_id}|${entry.fingerprint}`)};
}

function nodeFingerprint(node) { return sha256({id: node.id, type: node.type, kind: node.kind, source_id: node.source_id, lore: node.lore ?? null, event: node.event ?? null, actor_class: node.actor_class ?? null, kit_refs: node.kit_refs ?? null}); }

function expectedAuthority() { return {canonical_state: false, executable_code: false, cooked_content: false, requires_human_review: true, requires_content_cooker: true, runtime_dependency: false}; }

function expectedPins(context) {
  return {generator_id: FOUNDRY_ID, generator_version: FOUNDRY_VERSION, catalog_id: context.adapter.catalog_pin.id, catalog_generation: context.adapter.catalog_pin.generation,
    catalog_digest: context.adapter.catalog_pin.digest, localization_digest: context.adapter.catalog_pin.localization_digest, seed: context.request.seed};
}

function expectedConstraints(context) { return context.constraints; }

function resolvedReference(value, sourceMapValue, candidateIds) {
  return typeof value === 'string' && (sourceMapValue.has(value) || candidateIds.has(value));
}

function validateRelationshipList(value, sourceMapValue, candidateIds, reject, where, required = true) {
  if (!Array.isArray(value) || (required && value.length === 0)) {
    reject('relationship-missing', where);
    return;
  }
  for (const relationship of value) {
    if (!object(relationship) || !resolvedReference(relationship.source_id, sourceMapValue, candidateIds)) {
      reject('relationship-reference', `${where}:${relationship?.source_id}`);
    }
  }
}

function validateEmbeddedReferences(node, sourceMapValue, candidateIds, reject) {
  if (node.type === 'fact') {
    validateRelationshipList(node.fact?.relationships, sourceMapValue, candidateIds, reject, `${node.id}.fact.relationships`);
  }
  if (node.type !== 'event') return;
  const event = node.event;
  if (!object(event)) {
    reject('event-missing', node.id);
    return;
  }
  const sourceRefLists = [
    ['precondition_refs', event.precondition_refs], ['counter_refs', event.counter_refs],
    ['season_refs', event.season_refs], ['tell_refs', event.tell_refs], ['warning_tell_refs', event.warning_tell_refs],
    ['weather_refs', event.weather_refs], ['recovery_route_refs', event.recovery_route_refs],
  ];
  for (const [name, refs] of sourceRefLists) {
    if (refs === undefined) continue;
    if (!Array.isArray(refs) || refs.some((ref) => !resolvedReference(ref, sourceMapValue, candidateIds))) reject('embedded-reference', `${node.id}.event.${name}`);
  }
  for (const consequence of event.actor_consequences ?? []) {
    if (!object(consequence) || !candidateIds.has(consequence.actor_id)) reject('embedded-reference', `${node.id}.event.actor_consequences:${consequence?.actor_id}`);
  }
  if (event.predecessor_actor_id !== undefined && !candidateIds.has(event.predecessor_actor_id)) reject('embedded-reference', `${node.id}.event.predecessor_actor_id`);
  if (object(event.recovery)) {
    for (const [name, expected] of [['shelter_anchor_id', 'catalog'], ['recovery_route_id', 'catalog']]) {
      if (event.recovery[name] !== undefined && !sourceMapValue.has(event.recovery[name])) reject('embedded-reference', `${node.id}.event.recovery.${name}`);
      if (expected === 'catalog' && event.recovery[name] === undefined) reject('weather-recovery', `${node.id}.event.recovery.${name}`);
    }
  }
}

function validatePhaseGraph(node, sourceMapValue, reject) {
  const phases = node.boss_phase_graph;
  if (!object(phases) || phases.finite !== true || !Array.isArray(phases.phases) || phases.phases.length < 3) { reject('boss-phase-incomplete', node.id); return; }
  const phaseIds = new Set(phases.phases.map((phase) => phase.id));
  if (phaseIds.size !== phases.phases.length || !phaseIds.has(phases.initial_phase) || !phaseIds.has(phases.terminal_phase)) reject('boss-phase-incomplete', node.id);
  for (const phase of phases.phases) {
    if (!Array.isArray(phase.warning_tell_refs) || phase.warning_tell_refs.length === 0 || !Array.isArray(phase.counter_refs) || phase.counter_refs.length === 0 ||
        !Array.isArray(phase.recovery_refs) || phase.recovery_refs.length === 0 || !Array.isArray(phase.next_phase_ids) || phase.next_phase_ids.some((id) => !phaseIds.has(id))) reject('boss-phase-incomplete', `${node.id}:${phase.id}`);
    for (const id of [...(phase.warning_tell_refs ?? []), ...(phase.counter_refs ?? []), ...(phase.recovery_refs ?? [])]) if (!sourceMapValue.has(id)) reject('missing-reference', `${node.id}:${id}`);
    if (phase.id !== phases.terminal_phase && phase.terminal === true) reject('boss-phase-incomplete', `${node.id}:${phase.id}`);
  }
  if (!phases.phases.some((phase) => phase.terminal === true && phase.id === phases.terminal_phase)) reject('boss-phase-incomplete', node.id);
  const reachable = new Set([phases.initial_phase]);
  const pending = [phases.initial_phase];
  while (pending.length > 0) {
    const currentId = pending.shift();
    const phase = phases.phases.find((candidate) => candidate.id === currentId);
    for (const next of phase?.next_phase_ids ?? []) if (!reachable.has(next)) { reachable.add(next); pending.push(next); }
  }
  if (reachable.size !== phases.phases.length || !reachable.has(phases.terminal_phase)) reject('boss-phase-incomplete', `${node.id}:unreachable-phase`);
}

export function validateContentProposal(candidate, requestOrContext) {
  const reasons = [];
  const reject = (code, detail) => reasons.push({code, detail});
  if (!object(candidate) || candidate.schema !== CONTENT_PROPOSAL_SCHEMA) return {valid: false, reasons: [{code: 'invalid-envelope', detail: 'proposal schema mismatch'}]};
  let context;
  try { context = FACTORY_CONTEXTS.has(requestOrContext) ? requestOrContext : normalizeRequest(requestOrContext); } catch (error) {
    return {valid: false, reasons: [{code: error.code ?? 'invalid-request', detail: error.message}]};
  }
  const pins = expectedPins(context);
  if (stable(candidate.pins) !== stable(pins)) reject('stale-catalog-pin', 'proposal pins do not match the currently adapted authored catalog');
  if (stable(candidate.constraints) !== stable(expectedConstraints(context))) reject('constraint-mismatch', 'proposal constraints differ from the request');
  const nodes = Array.isArray(candidate.graph?.nodes) ? candidate.graph.nodes : [];
  const edges = Array.isArray(candidate.graph?.edges) ? candidate.graph.edges : [];
  const map = sourceMap(context.adapter);
  const ids = new Set();
  const counts = {lore_motif: 0, allied: 0, enemy: 0, ghost: 0, boss: 0, quest: 0, weather: 0, season_arc: 0};
  // Index every candidate identity before resolving relationships.  A
  // relationship is allowed to point forward to a later node in the sorted
  // graph; validation must not depend on node arrival order.
  for (const node of nodes) {
    if (typeof node.id !== 'string' || ids.has(node.id)) reject('duplicate-id', node.id); else ids.add(node.id);
  }
  for (const node of nodes) {
    if (!(node.kind in counts)) reject('unknown-kind', node.kind); else counts[node.kind] += 1;
    if (!['fact', 'actor', 'event'].includes(node.type)) reject('invalid-node-type', node.id);
    if (node.required_axis !== context.constraints.required_axis || node.axis_dependency?.axis_id !== context.constraints.required_axis || node.axis_dependency?.material_effect !== true) reject('dimension-ablation', node.id);
    if (node.type === 'event' || node.type === 'actor') validateRelationshipList(node.relationships, map, ids, reject, `${node.id}.relationships`);
    validateEmbeddedReferences(node, map, ids, reject);
    const source = map.get(node.source_id);
    if (!source) reject('missing-reference', `${node.id}:${node.source_id}`);
    else {
      if (node.presentation?.name_key !== source.presentation.name_key || node.presentation?.summary_key !== source.presentation.summary_key) reject('missing-localization', node.id);
      const expectedBindings = context.sources.map(({id, origin_id, license, digest, origin_digest}) => ({id, origin_id, license, digest, origin_digest}));
      if (node.origin?.origin_id !== source.origin_id || stable(node.origin?.source_ids) !== stable(context.sources.map((entry) => entry.id)) ||
          !Array.isArray(node.origin?.license_ids) || stable(node.origin?.source_bindings) !== stable(expectedBindings)) reject('provenance-mismatch', node.id);
    }
    if (node.type === 'actor') {
      const expectedClass = source?._category === 'ghosts' ? 'ghost' : source?._category === 'bosses' ? 'boss' : (node.source_id?.startsWith('champion.enemy.') || node.source_id?.startsWith('champion.rival.') ? 'enemy' : 'allied');
      if (node.actor_class !== expectedClass || !ACTOR_CLASSES.includes(node.actor_class)) reject('role-confusion', node.id);
      // A forbidden-observation declaration is an accessibility/safety
      // constraint, not evidence that the policy reads that state.  Reject
      // only the latter (or a missing legal-intent boundary).
      if (node.ai?.legal_intents_only !== true || node.ai?.hidden_information_required === true) reject('hidden-ai-contract', node.id);
      for (const slot of SLOTS) {
        const expected = source?.kit?.[slot]?.content_id ?? null;
        if (!Object.hasOwn(node.kit_refs ?? {}, slot) || node.kit_refs[slot] !== expected) reject('kit-reference', `${node.id}:${slot}`);
        if (expected && !map.has(expected)) reject('missing-reference', `${node.id}:${expected}`);
      }
      for (const tell of node.tells ?? []) {
        if (!object(tell) || !map.has(tell.source_id) || tell.color_only === true || !Array.isArray(tell.modalities) || !tell.modalities.some((mode) => mode !== 'color')) reject('color-only-tell', `${node.id}:${tell?.source_id}`);
      }
      // Admit tells declared directly by an actor and tells inherited from
      // its authored Q/W/E/R/D/F action definitions.
      const authoredTellRefs = new Set([...(source?.tell_ids ?? []), ...SLOTS.flatMap((slot) => map.get(source?.kit?.[slot]?.content_id)?.tell_ids ?? [])]);
      const allowedTellRefs = new Set([...authoredTellRefs, DEFAULT_TELL_ID]);
      if (!Array.isArray(node.tell_refs) || node.tell_refs.length === 0 || new Set(node.tell_refs).size !== node.tell_refs.length ||
          !node.tell_refs.every((id) => allowedTellRefs.has(id) && map.has(id))) reject('tell-reference', node.id);
      const emittedTellIds = Array.isArray(node.tells) ? node.tells.map((tell) => tell?.source_id).sort() : [];
      if (!Array.isArray(node.tells) || node.tells.length === 0 || stable(emittedTellIds) !== stable([...node.tell_refs].sort())) reject('actor-tells-incomplete', node.id);
      if (!Array.isArray(node.counter_refs) || node.counter_refs.length === 0 || new Set(node.counter_refs).size !== node.counter_refs.length || node.counter_refs.some((id) => !map.has(id))) reject('missing-counter', node.id);
      if (!node.fallback_ref || node.fallback_ref !== source?.ai?.fallback_id || node.ai?.fallback_ref !== node.fallback_ref || !map.has(node.fallback_ref)) reject('fallback-reference', node.id);
      if (!object(node.persistence?.grammar?.injury) || !object(node.persistence?.grammar?.departure) || node.persistence.grammar.injury.lethal !== false) reject('persistence-grammar', node.id);
      if (node.actor_class === 'boss') validatePhaseGraph(node, map, reject);
    }
    if (node.kind === 'season_arc' && (node.event?.time_basis !== 'universe' || node.event?.clock_source !== 'universe-time-and-world-forcing')) reject('season-clock', node.id);
    if (node.kind === 'weather') {
      if (node.event?.time_basis !== 'universe' || !Array.isArray(node.event?.warning_tell_refs) || node.event.warning_tell_refs.length === 0) reject('weather-tell', node.id);
      if (!object(node.event?.recovery) || node.event.recovery.never_blocks_required_route !== true || !node.event.recovery.recovery_route_id) reject('weather-recovery', node.id);
      if (node.event?.lethal === true && (!node.event.recovery.recovery_route_id || node.event.warning_tell_refs.length === 0)) reject('lethal-weather-uncountered', node.id);
    }
  }
  const expectedCounts = {...context.counts, lore_motif: context.counts.lore_motifs};
  delete expectedCounts.lore_motifs;
  for (const [kind, count] of Object.entries(expectedCounts)) if (counts[kind] !== count) reject('category-count', `${kind}:${counts[kind]}`);
  for (const edge of edges) if (!ids.has(edge.from) || !ids.has(edge.to)) reject('impossible-route', `${edge.from}->${edge.to}`);
  const incoming = new Map(nodes.map((node) => [node.id, 0]));
  const outgoing = new Map(nodes.map((node) => [node.id, 0]));
  for (const edge of edges) { if (incoming.has(edge.to)) incoming.set(edge.to, incoming.get(edge.to) + 1); if (outgoing.has(edge.from)) outgoing.set(edge.from, outgoing.get(edge.from) + 1); }
  for (const node of nodes) {
    if (incoming.get(node.id) === 0 && node.type !== 'fact') reject('orphan-causal-graph', node.id);
    if (outgoing.get(node.id) === 0) reject('orphan-causal-graph', node.id);
  }
  const actualOverlap = overlap(nodes, context.sources);
  if (actualOverlap.collision_count > 0) reject('source-overlap', `${actualOverlap.collision_count} protected phrase collision(s)`);
  if (stable(candidate.receipts?.source_overlap) !== stable(actualOverlap)) reject('overlap-receipt-mismatch', 'source overlap receipt was not reproduced');
  const expectedProvenance = {sources: context.sources.map(({id, origin_id, license, digest: sourceDigest, origin_digest}) => ({id, origin_id, license, digest: sourceDigest, origin_digest}))};
  if (stable(candidate.receipts?.provenance) !== stable(expectedProvenance)) reject('provenance-mismatch', 'proposal source receipt differs from request');
  const fingerprints = nodes.map(nodeFingerprint).sort();
  const actualNovelty = {algorithm: 'sha256-canonical-node-v2', node_fingerprints: fingerprints, duplicate_node_fingerprints: fingerprints.length - new Set(fingerprints).size};
  if (actualNovelty.duplicate_node_fingerprints !== 0) reject('duplicate-content', 'proposal nodes are not diverse');
  if (stable(candidate.receipts?.novelty) !== stable(actualNovelty)) reject('novelty-receipt-mismatch', 'proposal novelty receipt differs from content');
  if (nodes.length > context.budgets.max_nodes || edges.length > context.budgets.max_edges) reject('budget-cap', 'proposal graph exceeds node or edge budget');
  const uniqueTellIds = new Set(nodes.flatMap((node) => (node.tells ?? []).map((tell) => tell.source_id)).filter(Boolean));
  if (nodes.filter((node) => node.type === 'actor').length > context.budgets.max_active_actors || nodes.filter((node) => node.kind === 'weather').length > context.budgets.max_weather_events ||
      uniqueTellIds.size > context.budgets.max_active_tells) reject('budget-cap', 'proposal exceeds actor/tell/weather budget');
  if (stable(candidate.authority) !== stable(expectedAuthority())) reject('authority-bypass', 'proposals are never canonical, executable, cooked, or runtime state');
  const expectedDigest = sha256({identity: candidate.identity, pins: candidate.pins, constraints: candidate.constraints, graph: candidate.graph, features: candidate.features,
    provenance: candidate.receipts?.provenance, novelty: candidate.receipts?.novelty, source_overlap: candidate.receipts?.source_overlap});
  if (candidate.receipts?.reproducibility?.algorithm !== 'sha256-content-proposal-v2' || candidate.receipts.reproducibility.candidate_digest !== expectedDigest) reject('candidate-digest-mismatch', 'proposal payload digest is stale');
  const measuredBytes = Buffer.byteLength(stable(candidate));
  if (measuredBytes > context.budgets.max_output_bytes) reject('budget-cap', `proposal is ${measuredBytes} bytes`);
  return {valid: reasons.length === 0, reasons: reasons.sort((left, right) => stable(left).localeCompare(stable(right), 'en-US')), measured_bytes: measuredBytes};
}

function createFeatures(nodes) {
  return {actor_class_signature: nodes.filter((node) => node.type === 'actor').map((node) => node.actor_class).sort().join('|'),
    actor_source_signature: nodes.filter((node) => node.type === 'actor').map((node) => node.source_id).sort().join('|'),
    lore_source_signature: nodes.filter((node) => node.type === 'fact').map((node) => node.source_id).sort().join('|'),
    boss_phase_count: nodes.filter((node) => node.actor_class === 'boss').reduce((sum, node) => sum + (node.boss_phase_graph?.phases?.length ?? 0), 0),
    weather_count: nodes.filter((node) => node.kind === 'weather').length, season_arc_count: nodes.filter((node) => node.kind === 'season_arc').length, required_axis: nodes[0]?.required_axis ?? 'x4'};
}

export function generateContentProposal(request, options = {}) {
  const context = normalizeRequest(request);
  const meter = makeMeter(context, options);
  const byId = sourceMap(context.adapter);
  const seedKey = `${context.request.seed}:${context.adapter.catalog_pin.digest}:${context.constraints.required_axis}`;
  const world = context.world;
  const seasons = choose(context.adapter.indexes.seasons.filter((season) => season.world_id === world.id), context.counts.season_arc, `${seedKey}:season`, meter);
  const weatherTemplates = choose(context.adapter.indexes.weather.filter((weather) => weather.world_id === world.id), Math.max(context.counts.weather, context.counts.season_arc), `${seedKey}:weather`, meter);
  const loreEntries = choose(context.adapter.indexes.lore_motifs, context.counts.lore_motifs, `${seedKey}:lore`, meter);
  const alliedEntries = choose(context.adapter.indexes.champions.filter((entry) => !entry.id.startsWith('champion.enemy.') && !entry.id.startsWith('champion.rival.')), context.counts.allied, `${seedKey}:allied`, meter);
  const enemyEntries = choose(context.adapter.indexes.champions.filter((entry) => entry.id.startsWith('champion.enemy.') || entry.id.startsWith('champion.rival.')), context.counts.enemy, `${seedKey}:enemy`, meter);
  const ghostEntries = choose(context.adapter.indexes.ghosts, context.counts.ghost, `${seedKey}:ghost`, meter);
  const bossEntries = choose(context.adapter.indexes.bosses, context.counts.boss, `${seedKey}:boss`, meter);
  const questEntries = choose(context.adapter.indexes.quests, context.counts.quest, `${seedKey}:quest`, meter);
  const selectedWeather = choose(weatherTemplates, context.counts.weather, `${seedKey}:weather-selected`, meter);
  const selectedSeason = seasons[0];
  const facts = loreEntries.map((entry, index) => factNode(entry, index, context, {world}));
  const contextForNodes = {world, season: selectedSeason, selectedWeather, byId};
  const actors = [...alliedEntries.map((entry, index) => actorNode(entry, 'allied', index, context, contextForNodes, facts[index % facts.length])),
    ...enemyEntries.map((entry, index) => actorNode(entry, 'enemy', index, context, contextForNodes, facts[index % facts.length])),
    ...ghostEntries.map((entry, index) => actorNode(entry, 'ghost', index, context, contextForNodes, facts[index % facts.length])),
    ...bossEntries.map((entry, index) => actorNode(entry, 'boss', index, context, contextForNodes, facts[index % facts.length]))];
  const quests = questEntries.map((entry, index) => eventNode('quest', entry, index, context, contextForNodes, actors, facts));
  const weather = selectedWeather.map((entry, index) => eventNode('weather', entry, index, context, contextForNodes, actors, facts));
  const arcs = seasons.map((season, index) => eventNode('season_arc', season, index, context, {...contextForNodes, season, selectedWeather: [selectedWeather[index % selectedWeather.length]]}, actors, facts, quests));
  const nodes = [...facts, ...actors, ...quests, ...weather, ...arcs].sort((left, right) => left.id.localeCompare(right.id, 'en-US'));
  const edges = buildEdges(nodes);
  meter.step(edges.length, edges);
  fail(nodes.length <= context.budgets.max_nodes && edges.length <= context.budgets.max_edges, 'budget-cap', 'proposal graph exceeds node/edge budget');
  const sourceOverlap = overlap(nodes, context.sources);
  fail(sourceOverlap.collision_count === 0, 'source-overlap', 'generated proposal collides with protected source phrases');
  const fingerprints = nodes.map(nodeFingerprint).sort();
  const identity = {id: `proposal.${sha256(`${seedKey}:identity`).slice(0, 24)}`, accepted_candidate_index: 0};
  const proposal = {schema: CONTENT_PROPOSAL_SCHEMA, identity, pins: expectedPins(context), constraints: clone(context.constraints),
    graph: {nodes, edges, typed: {fact: nodes.filter((node) => node.type === 'fact').map((node) => node.id), actor: nodes.filter((node) => node.type === 'actor').map((node) => node.id), event: nodes.filter((node) => node.type === 'event').map((node) => node.id)}},
    features: createFeatures(nodes),
    receipts: {provenance: {sources: context.sources.map(({id, origin_id, license, digest: sourceDigest, origin_digest}) => ({id, origin_id, license, digest: sourceDigest, origin_digest}))},
      novelty: {algorithm: 'sha256-canonical-node-v2', node_fingerprints: fingerprints, duplicate_node_fingerprints: fingerprints.length - new Set(fingerprints).size}, source_overlap: sourceOverlap,
      resources: {...meter.receipt(), node_count: nodes.length, edge_count: edges.length}}, authority: expectedAuthority()};
  proposal.receipts.reproducibility = {algorithm: 'sha256-content-proposal-v2', candidate_digest: sha256({identity: proposal.identity, pins: proposal.pins, constraints: proposal.constraints, graph: proposal.graph, features: proposal.features,
    provenance: proposal.receipts.provenance, novelty: proposal.receipts.novelty, source_overlap: proposal.receipts.source_overlap})};
  const validation = validateContentProposal(proposal, context);
  fail(validation.valid, validation.reasons[0]?.code ?? 'invalid-proposal', validation.reasons.map((reason) => `${reason.code}:${reason.detail}`).join('; '));
  proposal.receipts.resources.output_bytes = validation.measured_bytes;
  fail(validation.measured_bytes <= context.budgets.max_output_bytes, 'budget-cap', 'proposal exceeds output-byte budget');
  return proposal;
}

export const generateCampaignV2 = generateContentProposal;

function reviewSemantics(artifact) {
  return {schema: artifact.schema, decision: artifact.decision, candidate_digest: artifact.candidate_digest,
    proposal_schema: artifact.proposal_schema, review_scope: artifact.review_scope, reviewer_id: artifact.reviewer_id,
    validator_version: artifact.validator_version};
}

export function reviewContentProposal(proposal, request, review) {
  const validation = validateContentProposal(proposal, request);
  if (!validation.valid) return {eligible: false, authority_granted: false, reasons: validation.reasons};
  const reasons = [];
  if (!object(review) || review.decision !== 'accept') reasons.push({code: 'human-review-required', detail: 'an explicit human accept decision is required'});
  if (typeof review?.reviewer_id !== 'string' || review.reviewer_id.length < 3) reasons.push({code: 'reviewer-required', detail: 'reviewer identity is required'});
  if (!/^[a-f0-9]{64}$/u.test(review?.review_digest ?? '')) reasons.push({code: 'review-receipt-required', detail: 'review artifact SHA-256 is required'});
  if (review?.validator_version !== FOUNDRY_VALIDATOR_VERSION) reasons.push({code: 'validator-version', detail: `validator version must be ${FOUNDRY_VALIDATOR_VERSION}`});
  const artifact = review?.artifact;
  const candidateDigest = proposal.receipts.reproducibility.candidate_digest;
  if (!object(artifact) || artifact.schema !== REVIEW_ARTIFACT_SCHEMA || artifact.decision !== 'accept' ||
      artifact.candidate_digest !== candidateDigest || artifact.proposal_schema !== CONTENT_PROPOSAL_SCHEMA ||
      artifact.review_scope !== 'content-proposal-v2' || artifact.reviewer_id !== review?.reviewer_id ||
      artifact.validator_version !== FOUNDRY_VALIDATOR_VERSION) {
    reasons.push({code: 'review-artifact-unbound', detail: 'review artifact semantics must bind candidate digest, reviewer, schema, scope, and validator'});
  } else {
    const expectedSemanticsDigest = sha256(reviewSemantics(artifact));
    if (artifact.semantics_digest !== expectedSemanticsDigest) reasons.push({code: 'review-semantics-digest', detail: 'review artifact semantics digest is stale'});
    if (review.review_digest !== sha256(artifact)) reasons.push({code: 'review-digest-mismatch', detail: 'review digest does not match the actual review artifact'});
  }
  return {eligible: reasons.length === 0, authority_granted: false, status: reasons.length === 0 ? 'eligible-for-authored-catalog-integration' : 'rejected', reasons,
    receipt: reasons.length === 0 ? {candidate_digest: proposal.receipts.reproducibility.candidate_digest, reviewer_id: review.reviewer_id, review_digest: review.review_digest,
      review_artifact_schema: REVIEW_ARTIFACT_SCHEMA, review_semantics_digest: review.artifact.semantics_digest,
      validator_version: FOUNDRY_VALIDATOR_VERSION, next_boundary: 'authored-catalog-change-and-content-cooker'} : undefined};
}

function qdCell(candidate) {
  const features = candidate.features;
  return `${features.required_axis}|actors:${features.actor_class_signature}|actor-sources:${features.actor_source_signature}|lore:${features.lore_source_signature}|boss-phases:${features.boss_phase_count}|weather:${features.weather_count}|seasons:${features.season_arc_count}`;
}

/**
 * Insert only hard-valid proposals into deterministic digest-order cells.  A
 * cell's first digest wins after sorting, making worker completion order
 * irrelevant.  The returned archive is a new value; no partial archive is
 * observable when validation or cancellation fails.
 */
export function buildQualityDiversityArchive(candidates, request, options = {}) {
  fail(Array.isArray(candidates), 'invalid-archive', 'archive input must be an array of proposals');
  const context = normalizeRequest(request);
  fail(candidates.length <= context.budgets.max_archive_candidates, 'archive-input-cap',
    `archive input has ${candidates.length} candidates; the bounded cap is ${context.budgets.max_archive_candidates}`,
    {candidate_count: candidates.length, max_archive_candidates: context.budgets.max_archive_candidates, published_cells: 0});
  const maxCells = options.max_cells ?? context.budgets.max_archive_cells;
  fail(positive(maxCells) && maxCells <= HARD_LIMITS.maxArchiveCells, 'budget-cap', 'archive cell budget is outside the bounded cap');
  const valid = [];
  const rejected = [];
  let rejectedCount = 0;
  let workUnits = 0;
  for (const candidate of candidates) {
    workUnits += 1;
    if (workUnits > context.budgets.max_work_units) throw new ContentFactoryError('work-cap', 'archive exceeded its bounded validation work budget', {work_units: workUnits, published_cells: 0});
    if (options.signal?.aborted === true || options.shouldCancel?.(workUnits) === true ||
        (positive(context.budgets.cancel_after_work_units) && workUnits >= context.budgets.cancel_after_work_units)) {
      throw new ContentFactoryError('cancelled', 'archive cancelled before publication', {work_units: workUnits, published_cells: 0});
    }
    // An archive intentionally compares multiple seeds.  Keep catalog,
    // localization, dimensions, source, and budget pins from the request,
    // while validating each candidate against its own explicitly pinned seed.
    const candidateRequest = clone(request);
    candidateRequest.seed = candidate?.pins?.seed ?? request.seed;
    const validation = validateContentProposal(candidate, candidateRequest);
    if (validation.valid) valid.push({candidate, digest: candidate.receipts.reproducibility.candidate_digest});
    else {
      rejectedCount += 1;
      if (rejected.length < context.budgets.max_rejection_receipts) {
        rejected.push({digest: candidate?.receipts?.reproducibility?.candidate_digest ?? null, reasons: validation.reasons});
      }
    }
  }
  valid.sort((left, right) => left.digest.localeCompare(right.digest, 'en-US'));
  const cells = new Map();
  for (const item of valid) {
    const cell = qdCell(item.candidate);
    if (!cells.has(cell) && cells.size < maxCells) cells.set(cell, {cell, candidate_digest: item.digest, candidate: clone(item.candidate)});
  }
  const orderedCells = [...cells.values()].sort((left, right) => left.candidate_digest.localeCompare(right.candidate_digest, 'en-US'));
  return {schema: QD_ARCHIVE_SCHEMA, authority: {canonical_state: false, executable_code: false, cooked_content: false, runtime_dependency: false},
    policy: {algorithm: 'deterministic-digest-order-map-elites-v1', hard_validation_required: true, learned_model: false, network: false}, cells: orderedCells,
    receipts: {candidate_count: candidates.length, max_archive_candidates: context.budgets.max_archive_candidates, valid_candidate_count: valid.length,
      rejected_candidate_count: rejectedCount, rejected_retained_count: rejected.length, rejected_receipts_truncated: rejected.length < rejectedCount, rejected, cell_count: orderedCells.length,
      work_units: workUnits,
      cell_digests: orderedCells.map((entry) => entry.candidate_digest).sort(), ordering: 'sha256-digest-ascending'} };
}

export const insertQualityDiversity = buildQualityDiversityArchive;

export function* streamContentProposal(proposal, maxChunkNodes) {
  fail(positive(maxChunkNodes) && maxChunkNodes <= HARD_LIMITS.maxStreamChunkNodes, 'invalid-stream-cap', 'stream chunk size is outside the bounded cap');
  const nodes = proposal.graph.nodes;
  for (let index = 0; index < nodes.length; index += maxChunkNodes) yield {kind: 'proposal-nodes', sequence: index / maxChunkNodes, nodes: nodes.slice(index, index + maxChunkNodes)};
  yield {kind: 'proposal-completion', sequence: Math.ceil(nodes.length / maxChunkNodes), candidate_digest: proposal.receipts.reproducibility.candidate_digest, authority: proposal.authority};
}

export const internalForTests = Object.freeze({stable, nodeFingerprint, requestCounts, qdCell, sourceMap, makeBossPhases});
