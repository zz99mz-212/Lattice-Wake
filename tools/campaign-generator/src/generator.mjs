import {createHash} from 'node:crypto';

export const REQUEST_SCHEMA = 'latticewake/campaign-generation-request/v1';
export const CANDIDATE_SCHEMA = 'latticewake/campaign-candidate/v1';
export const GENERATOR_ID = 'latticewake.deterministic-campaign-grammar';
export const GENERATOR_VERSION = '1.0.0';
export const VALIDATOR_VERSION = '1.0.0';

const CATEGORIES = Object.freeze(['lore_motif', 'champion', 'ghost', 'boss', 'quest', 'weather_arc']);
const ACTOR_CATEGORIES = new Set(['champion', 'ghost', 'boss']);
const KIT_SLOTS = Object.freeze(['Q', 'W', 'E', 'R', 'D', 'F']);
const HARD_LIMITS = Object.freeze({
  maxNodes: 128,
  maxEdges: 256,
  maxOutputBytes: 512 * 1024,
  maxWorkUnits: 100_000,
  maxStreamChunkNodes: 32,
  maxTemplates: 512,
  maxSourcePhrases: 512,
  maxPhraseBytes: 512,
  maxIdentifierBytes: 192,
});

export class GenerationError extends Error {
  constructor(code, message, receipt = undefined) {
    super(message);
    this.name = 'GenerationError';
    this.code = code;
    this.receipt = receipt;
  }
}

function invariant(condition, code, message) {
  if (!condition) throw new GenerationError(code, message);
}

function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function positiveInteger(value) {
  return Number.isSafeInteger(value) && value > 0;
}

function boundedString(value, maxBytes = HARD_LIMITS.maxIdentifierBytes) {
  return typeof value === 'string' && value.length > 0 && Buffer.byteLength(value) <= maxBytes;
}

function stableText(value) {
  if (value === null || typeof value === 'boolean' || typeof value === 'string') return JSON.stringify(value);
  if (typeof value === 'number') {
    invariant(Number.isFinite(value), 'invalid-number', 'candidate inputs cannot contain non-finite numbers');
    return JSON.stringify(value);
  }
  if (Array.isArray(value)) return `[${value.map(stableText).join(',')}]`;
  invariant(object(value), 'invalid-value', `cannot canonicalize ${typeof value}`);
  return `{${Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${stableText(value[key])}`).join(',')}}`;
}

function digest(value) {
  return createHash('sha256').update(typeof value === 'string' ? value : stableText(value)).digest('hex');
}

function normalizeWords(value) {
  return value.normalize('NFKC').toLocaleLowerCase('en-US').replace(/[^a-z0-9]+/gu, ' ').trim().split(/\s+/u).filter(Boolean);
}

function phraseFingerprints(value, width = 5) {
  const words = normalizeWords(value);
  const result = new Set();
  if (words.length < width) return result;
  for (let index = 0; index + width <= words.length; index += 1) {
    result.add(digest(words.slice(index, index + width).join(' ')));
  }
  return result;
}

function sorted(values, key = (value) => value.id) {
  return [...values].sort((left, right) => key(left).localeCompare(key(right), 'en-US'));
}

function validateRequest(request) {
  invariant(object(request), 'invalid-request', 'generation request must be an object');
  invariant(request.schema === REQUEST_SCHEMA, 'unsupported-request', `request schema must be ${REQUEST_SCHEMA}`);
  invariant(object(request.generator) && request.generator.id === GENERATOR_ID && request.generator.version === GENERATOR_VERSION,
    'unpinned-generator', 'generator identity and version must be pinned to the installed deterministic grammar');
  invariant(typeof request.seed === 'string' && /^(?:0|[1-9][0-9]{0,19})$/u.test(request.seed),
    'invalid-seed', 'seed must be a canonical unsigned decimal string');
  invariant(object(request.catalog) && boundedString(request.catalog.id) && positiveInteger(request.catalog.generation) &&
    /^[a-f0-9]{64}$/u.test(request.catalog.digest ?? '') && Array.isArray(request.catalog.templates) &&
    request.catalog.templates.length <= HARD_LIMITS.maxTemplates,
  'unpinned-catalog', 'catalog id, positive generation, SHA-256 digest, and templates are required');
  invariant(object(request.constraints), 'invalid-constraints', 'world/dimension/climate constraints are required');
  const {dimension, world_ids: worlds, climate_ids: climates, required_axis: axis} = request.constraints;
  invariant(Number.isInteger(dimension) && dimension >= 4 && dimension <= 12, 'invalid-dimension', 'dimension must be D4-D12');
  invariant(Array.isArray(worlds) && worlds.length > 0 && worlds.length <= 64 && worlds.every((id) => boundedString(id)),
    'invalid-worlds', 'at least one allowed world id is required');
  invariant(Array.isArray(climates) && climates.length > 0 && climates.length <= 64 && climates.every((id) => boundedString(id)),
    'invalid-climates', 'at least one allowed climate id is required');
  invariant(typeof axis === 'string' && /^x(?:[4-9]|1[0-2])$/u.test(axis) && Number(axis.slice(1)) <= dimension,
    'invalid-axis', 'required_axis must exist in the requested dimension');
  invariant(request.constraints.axis_effect_material === true, 'decorative-axis', 'the required axis must have a declared material effect');
  invariant(object(request.counts), 'invalid-counts', 'category counts are required');
  for (const category of CATEGORIES) {
    invariant(positiveInteger(request.counts[category]), 'invalid-counts', `${category} count must be positive`);
  }
  invariant(object(request.budgets), 'invalid-budgets', 'explicit resource budgets are required');
  for (const [key, hardLimit] of Object.entries({
    max_nodes: HARD_LIMITS.maxNodes,
    max_edges: HARD_LIMITS.maxEdges,
    max_output_bytes: HARD_LIMITS.maxOutputBytes,
    max_work_units: HARD_LIMITS.maxWorkUnits,
    max_stream_chunk_nodes: HARD_LIMITS.maxStreamChunkNodes,
  })) {
    invariant(positiveInteger(request.budgets[key]) && request.budgets[key] <= hardLimit,
      'invalid-budgets', `${key} must be positive and no greater than ${hardLimit}`);
  }
  invariant(Number.isSafeInteger(request.budgets.max_active_actors) && request.budgets.max_active_actors >= 3,
    'invalid-budgets', 'max_active_actors must permit one champion, ghost, and boss');
  invariant(positiveInteger(request.budgets.max_active_tells) && positiveInteger(request.budgets.max_weather_events),
    'invalid-budgets', 'tell and weather budgets must be positive');
  invariant(Array.isArray(request.sources) && request.sources.length > 0 && request.sources.length <= HARD_LIMITS.maxSourcePhrases,
    'invalid-provenance', 'a bounded source/provenance list is required');
  let phraseCount = 0;
  for (const source of request.sources) {
    invariant(object(source) && boundedString(source.id) && boundedString(source.license) && /^[a-f0-9]{64}$/u.test(source.digest ?? '') &&
      Array.isArray(source.protected_phrases) && source.protected_phrases.every((phrase) => typeof phrase === 'string' && Buffer.byteLength(phrase) <= HARD_LIMITS.maxPhraseBytes),
    'invalid-provenance', 'every source needs id, license, digest, and bounded protected phrases');
    phraseCount += source.protected_phrases.length;
  }
  invariant(phraseCount <= HARD_LIMITS.maxSourcePhrases, 'invalid-provenance', 'protected phrase count exceeds the hard limit');
  const templateIds = new Set();
  for (const template of request.catalog.templates) {
    invariant(object(template) && CATEGORIES.includes(template.category) && boundedString(template.id) &&
      boundedString(template.motif, HARD_LIMITS.maxPhraseBytes) && Array.isArray(template.tags) && template.tags.length <= 32 &&
      template.tags.every((tag) => boundedString(tag, 64)) && object(template.applicability),
    'invalid-template', 'each template needs a known category, id, motif, and tags');
    const applicability = template.applicability;
    invariant(Number.isInteger(applicability.minimum_dimension) && Number.isInteger(applicability.maximum_dimension) &&
      applicability.minimum_dimension >= 4 && applicability.maximum_dimension <= 12 &&
      applicability.minimum_dimension <= applicability.maximum_dimension &&
      Array.isArray(applicability.world_ids) && applicability.world_ids.length <= 64 && applicability.world_ids.every((id) => boundedString(id)) &&
      Array.isArray(applicability.climate_ids) && applicability.climate_ids.length <= 64 && applicability.climate_ids.every((id) => boundedString(id)) &&
      Array.isArray(applicability.required_axes) && applicability.required_axes.length <= 9 &&
      applicability.required_axes.every((axisId) => /^x(?:[4-9]|1[0-2])$/u.test(axisId)),
    'invalid-template', `template ${template.id} needs bounded dimension/world/climate/axis applicability`);
    invariant(!templateIds.has(template.id), 'duplicate-template', `duplicate template id ${template.id}`);
    templateIds.add(template.id);
    if (ACTOR_CATEGORIES.has(template.category)) {
      invariant(object(template.kit) && KIT_SLOTS.every((slot) => boundedString(template.kit[slot])),
        'invalid-kit', `actor template ${template.id} must declare Q/W/E/R/D/F`);
      invariant(Array.isArray(template.tells) && template.tells.length > 0 && template.tells.every((tell) =>
        object(tell) && boundedString(tell.id) && Array.isArray(tell.modalities) && tell.modalities.length <= 8 &&
        tell.modalities.every((mode) => boundedString(mode, 32))),
      'invalid-tell', `actor template ${template.id} must declare accessible tells`);
      invariant(Array.isArray(template.counters) && template.counters.length > 0 && template.counters.length <= 16 &&
        template.counters.every((counter) => boundedString(counter)),
        'missing-counterplay', `actor template ${template.id} must declare counterplay`);
    }
  }
  for (const category of CATEGORIES) {
    const available = request.catalog.templates.filter((template) => template.category === category).length;
    invariant(available > 0,
      'unsatisfiable', `no ${category} template satisfies the request`);
    invariant(request.counts[category] <= available, 'unsatisfiable',
      `${request.counts[category]} unique ${category} nodes requested from ${available} template(s)`);
  }
  invariant(CATEGORIES.reduce((sum, category) => sum + request.counts[category], 0) <= request.budgets.max_nodes,
    'resource-cap', 'requested category counts exceed the node budget');
}

function templateFits(template, request, world, climate) {
  const rule = template.applicability;
  return request.constraints.dimension >= rule.minimum_dimension && request.constraints.dimension <= rule.maximum_dimension &&
    (rule.world_ids.length === 0 || rule.world_ids.includes(world)) &&
    (rule.climate_ids.length === 0 || rule.climate_ids.includes(climate)) &&
    (rule.required_axes.length === 0 || rule.required_axes.includes(request.constraints.required_axis));
}

function solveEnvelope(request, meter) {
  for (const world of [...request.constraints.world_ids].sort()) {
    for (const climate of [...request.constraints.climate_ids].sort()) {
      const templates = new Map();
      let satisfied = true;
      for (const category of CATEGORIES) {
        const eligible = request.catalog.templates.filter((template) => template.category === category && templateFits(template, request, world, climate));
        templates.set(category, eligible);
        satisfied &&= eligible.length >= request.counts[category];
        meter.step();
      }
      if (satisfied) return {world, climate, templates};
    }
  }
  throw new GenerationError('unsatisfiable', 'no world/climate pair satisfies every template category and requested count', meter.receipt());
}

function makeWorkMeter(request, options) {
  let units = 0;
  let peakBytes = 0;
  return {
    step(cost = 1, retainedValue = undefined) {
      units += cost;
      invariant(units <= request.budgets.max_work_units, 'work-cap', 'generation exceeded its work-unit budget', {work_units: units});
      if (retainedValue !== undefined) peakBytes = Math.max(peakBytes, Buffer.byteLength(stableText(retainedValue)));
      const budgetCancel = Number.isSafeInteger(request.budgets.cancel_after_work_units) && units >= request.budgets.cancel_after_work_units;
      if (budgetCancel || options.signal?.aborted === true || options.shouldCancel?.(units) === true) {
        throw new GenerationError('cancelled', 'generation cancelled before candidate publication', {work_units: units, published_nodes: 0});
      }
    },
    receipt() { return {work_units: units, estimated_peak_candidate_bytes: peakBytes}; },
  };
}

function choose(templates, index, seedKey) {
  const ordered = sorted(templates);
  const first = Number(BigInt(`0x${digest(seedKey).slice(0, 16)}`) % BigInt(ordered.length));
  const selection = (first + index) % ordered.length;
  return ordered[selection];
}

function stableId(category, template, request, index) {
  return `candidate.${category.replace('_', '-')}.${digest([
    request.generator.id, request.generator.version, request.catalog.id, request.catalog.generation,
    request.catalog.digest, request.seed, category, template.id, index,
  ]).slice(0, 20)}`;
}

function accessibleTells(tells) {
  return sorted(tells).map((tell) => ({
    id: tell.id,
    modalities: [...new Set(tell.modalities)].sort(),
    timing_ticks: positiveInteger(tell.timing_ticks) ? tell.timing_ticks : 30,
    color_only: tell.modalities.every((mode) => mode === 'color'),
  }));
}

function makeNode(category, template, request, index, context) {
  const id = stableId(category, template, request, index);
  const common = {
    id,
    kind: category,
    template_id: template.id,
    provenance: {catalog_id: request.catalog.id, catalog_generation: request.catalog.generation, source_ids: sorted(request.sources).map((source) => source.id)},
    lore: {motif: template.motif, candidate_text: `${template.motif}: ${request.constraints.required_axis} reshapes the route through ${context.world}.`},
    world_id: context.world,
    climate_id: context.climate,
    dimension: request.constraints.dimension,
    required_axis: request.constraints.required_axis,
  };
  if (ACTOR_CATEGORIES.has(category)) {
    return {...common, kit: Object.fromEntries(KIT_SLOTS.map((slot) => [slot, template.kit[slot]])),
      tells: accessibleTells(template.tells), counters: [...template.counters].sort(), legal_intents_only: true,
      hidden_information_required: false,
      performance: {max_active_instances: 1, max_tells: template.tells.length}};
  }
  if (category === 'quest') {
    return {...common, preconditions: [context.champion, context.ghost], objectives: ['preview-axis-route', 'counter-boss', 'choose-consequence'],
      causal_chain: {predecessor_id: context.boss, no_retcon: true, earliest_effect_ticks: 120},
      route: {from: context.champion, via: context.boss, to: id, recoverable: true, uses_required_axis: true},
      hidden_information_required: false, tells: [{id: `${id}.route-tell`, modalities: ['audio', 'shape'], timing_ticks: 60, color_only: false}],
      performance: {max_pending_effects: 1, max_tells: 1}};
  }
  if (category === 'weather_arc') {
    return {...common, climate_id: context.climate, phases: ['forecast', 'active', 'recovery'],
      tells: [{id: `${id}.forecast`, modalities: ['audio', 'text'], timing_ticks: 90, color_only: false}],
      performance: {max_active_events: 1, max_tells: 1}};
  }
  return common;
}

function graphEdges(nodes) {
  const byKind = new Map(CATEGORIES.map((category) => [category, nodes.filter((node) => node.kind === category)]));
  const byId = new Map(nodes.map((node) => [node.id, node]));
  const edges = [];
  const link = (from, to, relation) => {
    if (from && to) edges.push({from: from.id, to: to.id, relation});
  };
  byKind.get('champion').forEach((champion, index) => link(byKind.get('lore_motif')[index % byKind.get('lore_motif').length], champion, 'motivates'));
  byKind.get('ghost').forEach((ghost, index) => link(byKind.get('champion')[index % byKind.get('champion').length], ghost, 'discovers'));
  byKind.get('boss').forEach((boss, index) => link(byKind.get('ghost')[index % byKind.get('ghost').length], boss, 'pressures-route-to'));
  for (const quest of byKind.get('quest')) {
    link(byId.get(quest.causal_chain.predecessor_id), quest, 'causal-predecessor');
    link(quest, byId.get(quest.route.from), 'persistent-consequence');
  }
  for (const weather of byKind.get('weather_arc')) {
    for (const quest of byKind.get('quest')) link(weather, quest, 'constrains');
  }
  return edges.sort((left, right) => stableText(left).localeCompare(stableText(right), 'en-US'));
}

function overlapReceipt(nodes, request, meter = {step() {}}) {
  const protectedFingerprints = new Map();
  for (const source of sorted(request.sources)) {
    for (const phrase of source.protected_phrases) {
      for (const fingerprint of phraseFingerprints(phrase)) protectedFingerprints.set(fingerprint, source.id);
      meter.step();
    }
  }
  const collisions = [];
  const candidateFingerprints = new Set();
  for (const node of nodes) {
    for (const fingerprint of phraseFingerprints(node.lore.candidate_text)) {
      candidateFingerprints.add(fingerprint);
      if (protectedFingerprints.has(fingerprint)) collisions.push({node_id: node.id, source_id: protectedFingerprints.get(fingerprint), fingerprint});
    }
    meter.step(1, node);
  }
  return {ngram_width: 5, candidate_fingerprint_count: candidateFingerprints.size, protected_fingerprint_count: protectedFingerprints.size,
    collision_count: collisions.length, collisions: collisions.sort((a, b) => stableText(a).localeCompare(stableText(b), 'en-US'))};
}

export function validateCandidate(candidate, request) {
  const reasons = [];
  const reject = (code, detail) => reasons.push({code, detail});
  if (!object(candidate) || candidate.schema !== CANDIDATE_SCHEMA) return {valid: false, reasons: [{code: 'invalid-envelope', detail: 'candidate schema mismatch'}]};
  const expectedPins = {generator_id: request.generator.id, generator_version: request.generator.version, catalog_id: request.catalog.id,
    catalog_generation: request.catalog.generation, catalog_digest: request.catalog.digest, seed: request.seed};
  if (stableText(candidate.pins) !== stableText(expectedPins)) reject('pin-mismatch', 'candidate pins do not match the generation request');
  const expectedConstraints = {...structuredClone(request.constraints), world_ids: [...request.constraints.world_ids].sort(),
    climate_ids: [...request.constraints.climate_ids].sort()};
  if (stableText(candidate.constraints) !== stableText(expectedConstraints)) reject('constraint-mismatch', 'candidate constraints do not match the request');
  const nodes = Array.isArray(candidate.graph?.nodes) ? candidate.graph.nodes : [];
  const edges = Array.isArray(candidate.graph?.edges) ? candidate.graph.edges : [];
  const ids = new Set();
  const templates = new Map(request.catalog.templates.map((template) => [template.id, template]));
  const categoryCounts = new Map(CATEGORIES.map((category) => [category, 0]));
  const expectedSourceIds = sorted(request.sources).map((source) => source.id);
  for (const node of nodes) {
    if (ids.has(node.id)) reject('duplicate-id', node.id); else ids.add(node.id);
    categoryCounts.set(node.kind, (categoryCounts.get(node.kind) ?? 0) + 1);
    if (node.dimension !== request.constraints.dimension || node.required_axis !== request.constraints.required_axis) reject('dimension-mismatch', node.id);
    if (!request.constraints.world_ids.includes(node.world_id) || !request.constraints.climate_ids.includes(node.climate_id)) reject('envelope-mismatch', node.id);
    const template = templates.get(node.template_id);
    if (!template || template.category !== node.kind || !templateFits(template, request, node.world_id, node.climate_id) || node.lore?.motif !== template.motif) {
      reject('template-mismatch', node.id);
    }
    if (stableText(node.provenance?.source_ids) !== stableText(expectedSourceIds) ||
        node.provenance?.catalog_id !== request.catalog.id || node.provenance?.catalog_generation !== request.catalog.generation) {
      reject('provenance-mismatch', node.id);
    }
    if (node.hidden_information_required === true) reject('hidden-information', node.id);
    for (const tell of node.tells ?? []) {
      if (tell.color_only === true || !tell.modalities?.some((mode) => mode !== 'color')) reject('color-only-tell', `${node.id}:${tell.id}`);
    }
    if (ACTOR_CATEGORIES.has(node.kind)) {
      if (!object(node.kit) || !KIT_SLOTS.every((slot) => typeof node.kit[slot] === 'string')) reject('invalid-kit', node.id);
      else if (stableText(node.kit) !== stableText(template?.kit)) reject('template-mismatch', `${node.id}:kit`);
      if (!Array.isArray(node.counters) || node.counters.length === 0) reject('missing-counterplay', node.id);
      if (node.legal_intents_only !== true) reject('authority-bypass', node.id);
    }
  }
  for (const category of CATEGORIES) {
    if (categoryCounts.get(category) !== request.counts[category]) reject('category-count', `${category}:${categoryCounts.get(category)}`);
  }
  for (const edge of edges) if (!ids.has(edge.from) || !ids.has(edge.to)) reject('impossible-route', `${edge.from}->${edge.to}`);
  const quests = nodes.filter((node) => node.kind === 'quest');
  const bosses = new Set(nodes.filter((node) => node.kind === 'boss').map((node) => node.id));
  for (const quest of quests) {
    const predecessorEdge = edges.some((edge) => edge.from === quest.causal_chain?.predecessor_id && edge.to === quest.id && edge.relation === 'causal-predecessor');
    if (!bosses.has(quest.causal_chain?.predecessor_id) || !predecessorEdge || quest.causal_chain?.no_retcon !== true || !quest.route?.recoverable) {
      reject('boss-quest-causality', quest.id);
    }
    if (![quest.route?.from, quest.route?.via, quest.route?.to, ...(quest.preconditions ?? [])].every((id) => ids.has(id))) {
      reject('impossible-route', quest.id);
    }
    if (quest.route?.uses_required_axis !== true) reject('dimension-ablation', quest.id);
  }
  const adjacency = new Map(nodes.map((node) => [node.id, []]));
  for (const edge of edges) if (adjacency.has(edge.from) && ids.has(edge.to)) adjacency.get(edge.from).push(edge.to);
  for (const quest of quests) {
    const pending = [quest.route?.from];
    const visited = new Set();
    while (pending.length > 0) {
      const current = pending.shift();
      if (visited.has(current)) continue;
      visited.add(current);
      pending.push(...(adjacency.get(current) ?? []));
    }
    if (!visited.has(quest.id)) reject('impossible-route', `${quest.route?.from}->${quest.id}`);
  }
  const actualOverlap = overlapReceipt(nodes, request);
  if (actualOverlap.collision_count !== 0) reject('source-overlap', `${actualOverlap.collision_count} protected n-gram collision(s)`);
  if (stableText(candidate.receipts?.source_overlap) !== stableText(actualOverlap)) reject('overlap-receipt-mismatch', 'source-overlap receipt was not reproduced');
  const expectedProvenance = {sources: sorted(request.sources).map(({id, license, digest: sourceDigest}) => ({id, license, digest: sourceDigest}))};
  if (stableText(candidate.receipts?.provenance) !== stableText(expectedProvenance)) reject('provenance-mismatch', 'candidate source receipt does not match the request');
  const nodeFingerprints = nodes.map((node) => digest({kind: node.kind, lore: node.lore, kit: node.kit ?? null})).sort();
  const duplicateNodeFingerprints = nodeFingerprints.length - new Set(nodeFingerprints).size;
  const actualNovelty = {algorithm: 'sha256-canonical-node-v1', node_fingerprints: nodeFingerprints, duplicate_node_fingerprints: duplicateNodeFingerprints};
  if (duplicateNodeFingerprints !== 0) reject('duplicate-content', 'candidate node fingerprints collide');
  if (stableText(candidate.receipts?.novelty) !== stableText(actualNovelty)) reject('novelty-receipt-mismatch', 'novelty receipt was not reproduced');
  const bytes = Buffer.byteLength(stableText(candidate));
  if (nodes.length > request.budgets.max_nodes || edges.length > request.budgets.max_edges || bytes > request.budgets.max_output_bytes) reject('resource-cap', `${nodes.length} nodes, ${edges.length} edges, ${bytes} bytes`);
  const activeActors = nodes.filter((node) => ACTOR_CATEGORIES.has(node.kind)).length;
  const tells = nodes.reduce((sum, node) => sum + (node.tells?.length ?? 0), 0);
  const weather = nodes.filter((node) => node.kind === 'weather_arc').length;
  if (activeActors > request.budgets.max_active_actors || tells > request.budgets.max_active_tells || weather > request.budgets.max_weather_events) {
    reject('runtime-budget', `${activeActors} actors, ${tells} tells, ${weather} weather arcs`);
  }
  if (stableText(candidate.authority) !== stableText({canonical_state: false, executable_code: false, cooked_content: false,
    requires_human_review: true, requires_content_cooker: true})) {
    reject('authority-bypass', 'a generated candidate cannot claim authority, code, or cooked status');
  }
  const expectedDigest = digest({identity: candidate.identity, pins: candidate.pins, constraints: candidate.constraints, graph: candidate.graph,
    provenance: candidate.receipts?.provenance, novelty: candidate.receipts?.novelty, source_overlap: candidate.receipts?.source_overlap});
  if (candidate.receipts?.reproducibility?.algorithm !== 'sha256-candidate-payload-v1' ||
      candidate.receipts?.reproducibility?.candidate_digest !== expectedDigest) reject('candidate-digest-mismatch', 'candidate payload does not match its receipt');
  return {valid: reasons.length === 0, reasons: reasons.sort((a, b) => stableText(a).localeCompare(stableText(b), 'en-US')), measured_bytes: bytes};
}

export function generateCampaign(request, options = {}) {
  validateRequest(request);
  const meter = makeWorkMeter(request, options);
  const {templates, world, climate} = solveEnvelope(request, meter);
  const nodes = [];
  const seedKey = `${request.seed}:${request.catalog.digest}:${request.constraints.dimension}`;
  const firstIds = {};
  for (const category of ['lore_motif', 'champion', 'ghost', 'boss']) {
    for (let index = 0; index < request.counts[category]; index += 1) {
      const template = choose(templates.get(category), index, `${seedKey}:${category}`);
      const node = makeNode(category, template, request, index, {world, climate});
      nodes.push(node);
      firstIds[category] ??= node.id;
      meter.step(2, nodes);
    }
  }
  for (const category of ['quest', 'weather_arc']) {
    for (let index = 0; index < request.counts[category]; index += 1) {
      const template = choose(templates.get(category), index, `${seedKey}:${category}`);
      nodes.push(makeNode(category, template, request, index, {world, climate, ...firstIds}));
      meter.step(2, nodes);
    }
  }
  nodes.sort((left, right) => left.id.localeCompare(right.id, 'en-US'));
  const edges = graphEdges(nodes);
  meter.step(edges.length, edges);
  invariant(nodes.length <= request.budgets.max_nodes && edges.length <= request.budgets.max_edges,
    'resource-cap', 'candidate graph exceeds node or edge cap');
  const fingerprints = nodes.map((node) => digest({kind: node.kind, lore: node.lore, kit: node.kit ?? null}));
  const sourceOverlap = overlapReceipt(nodes, request, meter);
  const uniqueFingerprints = new Set(fingerprints);
  const candidate = {
    schema: CANDIDATE_SCHEMA,
    identity: {id: `campaign.${digest(`${seedKey}:candidate:0`).slice(0, 24)}`, accepted_candidate_index: 0},
    pins: {generator_id: request.generator.id, generator_version: request.generator.version, catalog_id: request.catalog.id,
      catalog_generation: request.catalog.generation, catalog_digest: request.catalog.digest, seed: request.seed},
    constraints: {...structuredClone(request.constraints), world_ids: [...request.constraints.world_ids].sort(),
      climate_ids: [...request.constraints.climate_ids].sort()},
    graph: {nodes, edges},
    receipts: {
      provenance: {sources: sorted(request.sources).map(({id, license, digest: sourceDigest}) => ({id, license, digest: sourceDigest}))},
      novelty: {algorithm: 'sha256-canonical-node-v1', node_fingerprints: fingerprints.sort(), duplicate_node_fingerprints: fingerprints.length - uniqueFingerprints.size},
      source_overlap: sourceOverlap,
      resources: {...meter.receipt(), node_count: nodes.length, edge_count: edges.length},
    },
    authority: {canonical_state: false, executable_code: false, cooked_content: false, requires_human_review: true, requires_content_cooker: true},
  };
  candidate.receipts.reproducibility = {algorithm: 'sha256-candidate-payload-v1', candidate_digest: digest({
    identity: candidate.identity, pins: candidate.pins, constraints: candidate.constraints, graph: candidate.graph,
    provenance: candidate.receipts.provenance, novelty: candidate.receipts.novelty, source_overlap: candidate.receipts.source_overlap,
  })};
  const validation = validateCandidate(candidate, request);
  invariant(validation.valid, validation.reasons[0]?.code ?? 'invalid-candidate', validation.reasons.map((reason) => `${reason.code}: ${reason.detail}`).join('; '));
  candidate.receipts.resources.output_bytes = validation.measured_bytes;
  invariant(validation.measured_bytes <= request.budgets.max_output_bytes, 'resource-cap', 'candidate exceeds output-byte cap');
  return candidate;
}

export function reviewForCatalogIntegration(candidate, request, review) {
  const validation = validateCandidate(candidate, request);
  if (!validation.valid) return {eligible: false, authority_granted: false, reasons: validation.reasons};
  const reasons = [];
  if (!object(review) || review.decision !== 'accept') reasons.push({code: 'human-review-required', detail: 'an explicit accept decision is required'});
  if (typeof review?.reviewer_id !== 'string' || review.reviewer_id.length < 3) reasons.push({code: 'reviewer-required', detail: 'reviewer identity is required'});
  if (!/^[a-f0-9]{64}$/u.test(review?.review_digest ?? '')) reasons.push({code: 'review-receipt-required', detail: 'review artifact SHA-256 is required'});
  if (review?.validator_version !== VALIDATOR_VERSION) reasons.push({code: 'validator-version', detail: `validator version must be ${VALIDATOR_VERSION}`});
  return {
    eligible: reasons.length === 0,
    authority_granted: false,
    status: reasons.length === 0 ? 'eligible-for-authored-catalog-integration' : 'rejected',
    reasons,
    receipt: reasons.length === 0 ? {candidate_digest: candidate.receipts.reproducibility.candidate_digest,
      reviewer_id: review.reviewer_id, review_digest: review.review_digest, validator_version: VALIDATOR_VERSION,
      next_boundary: 'authored-catalog-change-and-content-cooker'} : undefined,
  };
}

export function* streamCandidate(candidate, maxChunkNodes) {
  invariant(positiveInteger(maxChunkNodes) && maxChunkNodes <= HARD_LIMITS.maxStreamChunkNodes,
    'invalid-stream-cap', `stream chunk size must be 1-${HARD_LIMITS.maxStreamChunkNodes}`);
  const nodes = candidate.graph.nodes;
  for (let index = 0; index < nodes.length; index += maxChunkNodes) {
    yield {kind: 'candidate-nodes', sequence: index / maxChunkNodes, nodes: nodes.slice(index, index + maxChunkNodes)};
  }
  yield {kind: 'candidate-completion', sequence: Math.ceil(nodes.length / maxChunkNodes),
    candidate_digest: candidate.receipts.reproducibility.candidate_digest, edge_count: candidate.graph.edges.length,
    authority: candidate.authority};
}

export const internalForTests = Object.freeze({stableText, digest});
