import {createHash} from 'node:crypto';

export const VISUAL_ASSET_SCHEMA = 'latticewake/procedural-visual-asset-candidate/v1';
export const GENERATOR_ID = 'latticewake.repository-original-procedural-visuals';
export const GENERATOR_VERSION = '1.0.0';
export const CATALOG_SCHEMA = 'latticewake/content-catalog/v1';

const SOURCE_KINDS = Object.freeze([
  ['factions', 'faction'], ['champions', 'champion'], ['ghosts', 'ghost'],
  ['bosses', 'boss'], ['weather', 'weather'], ['traversal_rules', 'portal'],
]);
const DIMENSIONS = Object.freeze([4, 5, 6, 7, 8, 9, 10, 11, 12]);
const PRIMARIES_NM = Object.freeze([405, 455, 520, 575, 610, 660]);
const ARCHETYPES = Object.freeze({
  faction: ['banner-plane', 'wayfinding-totem', 'ritual-arch'],
  champion: ['kinetic-mantle', 'pathfinding-sentinel', 'prism-duelist'],
  ghost: ['echo-ribbon', 'fractured-orb', 'trail-wisp'],
  boss: ['anchor-colossus', 'weather-court-engine', 'folding-bastion'],
  weather: ['sparse-volume-field', 'route-surface-sheen', 'forecast-front'],
  portal: ['seam-gate', 'return-arc', 'axis-lens'],
});
const HARD_LIMITS = Object.freeze({
  maximum_catalog_entries: 96,
  maximum_descriptors: 64,
  consumer_triangles: 30_000,
  prosumer_triangles: 90_000,
  consumer_material_bytes: 8 * 1024 * 1024,
  prosumer_material_bytes: 24 * 1024 * 1024,
  consumer_particles: 1_024,
  prosumer_particles: 8_192,
});

export class DescriptorError extends Error {
  constructor(code, message) {
    super(message);
    this.name = 'DescriptorError';
    this.code = code;
  }
}

function invariant(condition, code, message) {
  if (!condition) throw new DescriptorError(code, message);
}

function isObject(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }
function byteLength(value) { return Buffer.byteLength(value, 'utf8'); }
function id(value) { return typeof value === 'string' && /^[a-z][a-z0-9.-]{2,191}$/u.test(value); }
function integer(value) { return Number.isSafeInteger(value); }
function sorted(values, key = (value) => value.id) { return [...values].sort((a, b) => key(a).localeCompare(key(b), 'en-US')); }
function stable(value) {
  if (value === null || typeof value === 'boolean' || typeof value === 'string') return JSON.stringify(value);
  if (typeof value === 'number') {
    invariant(Number.isFinite(value), 'invalid-json-number', 'descriptor JSON cannot contain a non-finite number');
    return JSON.stringify(value);
  }
  if (Array.isArray(value)) return `[${value.map(stable).join(',')}]`;
  invariant(isObject(value), 'invalid-json-value', 'descriptor JSON must contain only objects, arrays, scalars, or null');
  return `{${Object.keys(value).sort().map((key) => `${JSON.stringify(key)}:${stable(value[key])}`).join(',')}}`;
}
function hash(value) { return createHash('sha256').update(typeof value === 'string' ? value : stable(value)).digest('hex'); }
function choice(values, key) { return values[Number.parseInt(hash(key).slice(0, 8), 16) % values.length]; }
function canonicalCatalog(value) {
  if (Array.isArray(value)) {
    const normalized = value.map(canonicalCatalog);
    return normalized.every((item) => isObject(item) && typeof item.id === 'string') ? sorted(normalized) : normalized;
  }
  if (!isObject(value)) return value;
  return Object.fromEntries(Object.keys(value).sort().map((key) => [key, canonicalCatalog(value[key])]));
}
function closed(object, allowed, path) {
  invariant(isObject(object), 'invalid-json-shape', `${path} must be an object`);
  const keys = Object.keys(object);
  invariant(keys.every((key) => allowed.includes(key)), 'unknown-field', `${path} contains an unknown field`);
  invariant(allowed.every((key) => keys.includes(key)), 'missing-field', `${path} is missing a required field`);
}

function validateCatalog(catalog) {
  invariant(isObject(catalog) && catalog.schema === CATALOG_SCHEMA, 'unsupported-catalog', 'expected a latticewake content catalog v1');
  invariant(isObject(catalog.catalog) && id(catalog.catalog.id) && catalog.catalog.origin_id === 'origin.repository-original', 'invalid-catalog', 'catalog identity and repository-original provenance are required');
  const totalEntries = Object.values(catalog).filter(Array.isArray).reduce((sum, entries) => sum + entries.length, 0);
  invariant(totalEntries > 0 && totalEntries <= HARD_LIMITS.maximum_catalog_entries, 'catalog-budget', 'catalog entry count exceeds proposal limits');
  const all = new Map();
  for (const [collection, kind] of SOURCE_KINDS) {
    invariant(Array.isArray(catalog[collection]), 'invalid-catalog', `${collection} must be an array`);
    for (const entry of catalog[collection]) {
      invariant(isObject(entry) && id(entry.id) && entry.origin_id === 'origin.repository-original', 'invalid-catalog-id', `${collection} has an invalid id or provenance`);
      invariant(!all.has(entry.id), 'duplicate-catalog-id', `catalog contains duplicate id ${entry.id}`);
      all.set(entry.id, {kind, entry});
    }
  }
  return {all, totalEntries};
}

function tierDescriptor(dimension) {
  const extraAxes = Array.from({length: dimension - 3}, (_, index) => `x${index + 4}`);
  return {
    dimension,
    operational_axes: extraAxes,
    projection_rule: `project-${extraAxes.join('-')}-as-previewed-3d-seam-cues`,
    storage_model: 'sparse-coordinate-and-visible-neighborhood-only',
    geometry_quality_bias: dimension <= 6 ? 'surface-detail' : dimension <= 9 ? 'silhouette-and-route-cues' : 'silhouette-and-audio-first',
    readability_rule: 'every non-spatial axis transition retains a shape-direction-text-audio-haptic preview',
  };
}

function categoryBudget(kind) {
  const multiplier = kind === 'boss' ? 3 : kind === 'weather' ? 2 : kind === 'portal' ? 2 : 1;
  const consumerHigh = 7_500 * multiplier;
  return {
    consumer: {triangle_lods: [consumerHigh, Math.ceil(consumerHigh / 2.5), Math.ceil(consumerHigh / 8)], material_bytes: 2 * 1024 * 1024 * multiplier, max_particles: kind === 'weather' ? 768 : 256 * multiplier},
    prosumer: {triangle_lods: [consumerHigh * 3, consumerHigh, Math.ceil(consumerHigh / 2.5)], material_bytes: 6 * 1024 * 1024 * multiplier, max_particles: kind === 'weather' ? 4096 : 1024 * multiplier},
  };
}

function descriptorFor(source, sourceKind) {
  const sourceId = source.id;
  const archetype = choice(ARCHETYPES[sourceKind], `${sourceId}:archetype`);
  const pbr = {
    metallic: Number((0.08 + (Number.parseInt(hash(`${sourceId}:m`).slice(0, 4), 16) % 72) / 100).toFixed(2)),
    roughness: Number((0.22 + (Number.parseInt(hash(`${sourceId}:r`).slice(0, 4), 16) % 59) / 100).toFixed(2)),
    emission_strength: Number((0.10 + (Number.parseInt(hash(`${sourceId}:e`).slice(0, 4), 16) % 46) / 100).toFixed(2)),
  };
  const visualId = `visual.${sourceKind}.${hash(`${GENERATOR_ID}:${GENERATOR_VERSION}:${sourceId}`).slice(0, 20)}`;
  const materialSignature = hash({source_id: sourceId, archetype, primaries_nm: PRIMARIES_NM, pbr});
  return {
    id: visualId,
    source: {catalog_id: sourceId, catalog_kind: sourceKind, origin_id: 'origin.repository-original', license: 'repository-owner-authored'},
    authority: {proposal_only: true, cooked_content: false, canonical_state: false, runtime_asset: false},
    geometry: {archetype, lod_policy: 'hardware-selected-0-near-1-mid-2-far', silhouette: choice(['split-chevron', 'nested-ring', 'four-notch-frame', 'asymmetric-spine'], `${sourceId}:silhouette`), instanced: sourceKind === 'weather'},
    material: {spectral_primaries_nm: [...PRIMARIES_NM], pbr, material_signature: materialSignature, texture_policy: 'procedural-parameters-no-external-bitmap'},
    cues: {vfx_ref: `cue.proc.vfx.${hash(`${sourceId}:vfx`).slice(0, 16)}`, audio_ref: `cue.proc.audio.${hash(`${sourceId}:audio`).slice(0, 16)}`, cue_policy: 'renderer-may-substitute-accessible-equivalent'},
    accessibility: {silhouette_pattern: choice(['notched-outline', 'striped-core', 'pulse-rings', 'split-tail'], `${sourceId}:pattern`), text_token: sourceId, required_modalities: ['shape', 'direction', 'text', 'audio', 'haptic'], color_only: false},
    budgets: categoryBudget(sourceKind),
  };
}

function validateBudget(descriptor) {
  const budgets = descriptor.budgets;
  for (const [profile, maxTriangles, maxBytes, maxParticles] of [
    ['consumer', HARD_LIMITS.consumer_triangles, HARD_LIMITS.consumer_material_bytes, HARD_LIMITS.consumer_particles],
    ['prosumer', HARD_LIMITS.prosumer_triangles, HARD_LIMITS.prosumer_material_bytes, HARD_LIMITS.prosumer_particles],
  ]) {
    const budget = budgets[profile];
    invariant(isObject(budget) && Array.isArray(budget.triangle_lods) && budget.triangle_lods.length === 3 &&
      budget.triangle_lods.every((count) => integer(count) && count > 0) && integer(budget.material_bytes) && integer(budget.max_particles),
    'invalid-budget', `${descriptor.id} has an invalid ${profile} budget`);
    invariant(budget.triangle_lods[0] >= budget.triangle_lods[1] && budget.triangle_lods[1] >= budget.triangle_lods[2], 'invalid-budget', `${descriptor.id} LODs must descend`);
    invariant(budget.triangle_lods[0] <= maxTriangles && budget.material_bytes <= maxBytes && budget.max_particles <= maxParticles,
      'budget-exceeded', `${descriptor.id} exceeds its ${profile} descriptor envelope`);
  }
}

function validateDescriptor(descriptor, sources) {
  closed(descriptor, ['id', 'source', 'authority', 'geometry', 'material', 'cues', 'accessibility', 'budgets'], 'descriptor');
  invariant(id(descriptor.id), 'invalid-descriptor-id', 'descriptor id is invalid');
  closed(descriptor.source, ['catalog_id', 'catalog_kind', 'origin_id', 'license'], `${descriptor.id}.source`);
  const known = sources.get(descriptor.source.catalog_id);
  invariant(known !== undefined && known.kind === descriptor.source.catalog_kind, 'unknown-catalog-reference', `${descriptor.id} does not resolve to the exact catalog kind/id`);
  invariant(descriptor.source.origin_id === 'origin.repository-original' && descriptor.source.license === 'repository-owner-authored', 'invalid-provenance', `${descriptor.id} must be repository-original`);
  closed(descriptor.authority, ['proposal_only', 'cooked_content', 'canonical_state', 'runtime_asset'], `${descriptor.id}.authority`);
  invariant(descriptor.authority.proposal_only === true && descriptor.authority.cooked_content === false && descriptor.authority.canonical_state === false && descriptor.authority.runtime_asset === false,
    'authority-violation', `${descriptor.id} cannot claim runtime or canonical authority`);
  closed(descriptor.geometry, ['archetype', 'lod_policy', 'silhouette', 'instanced'], `${descriptor.id}.geometry`);
  invariant(ARCHETYPES[descriptor.source.catalog_kind].includes(descriptor.geometry.archetype), 'invalid-archetype', `${descriptor.id} archetype does not fit its source kind`);
  closed(descriptor.material, ['spectral_primaries_nm', 'pbr', 'material_signature', 'texture_policy'], `${descriptor.id}.material`);
  invariant(stable(descriptor.material.spectral_primaries_nm) === stable(PRIMARIES_NM), 'invalid-spectral-primaries', `${descriptor.id} must use the declared multi-primary spectral basis`);
  closed(descriptor.material.pbr, ['metallic', 'roughness', 'emission_strength'], `${descriptor.id}.material.pbr`);
  invariant(Object.values(descriptor.material.pbr).every((value) => typeof value === 'number' && value >= 0 && value <= 1), 'invalid-pbr', `${descriptor.id} PBR values must be normalized`);
  invariant(descriptor.material.texture_policy === 'procedural-parameters-no-external-bitmap', 'external-asset-policy', `${descriptor.id} cannot reference an external bitmap`);
  invariant(descriptor.material.material_signature === hash({source_id: descriptor.source.catalog_id, archetype: descriptor.geometry.archetype, primaries_nm: PRIMARIES_NM, pbr: descriptor.material.pbr}), 'material-collision', `${descriptor.id} material signature is inconsistent`);
  closed(descriptor.cues, ['vfx_ref', 'audio_ref', 'cue_policy'], `${descriptor.id}.cues`);
  invariant(/^cue\.proc\.vfx\.[a-f0-9]{16}$/u.test(descriptor.cues.vfx_ref) && /^cue\.proc\.audio\.[a-f0-9]{16}$/u.test(descriptor.cues.audio_ref), 'invalid-cue-reference', `${descriptor.id} cue refs must be procedural references`);
  closed(descriptor.accessibility, ['silhouette_pattern', 'text_token', 'required_modalities', 'color_only'], `${descriptor.id}.accessibility`);
  invariant(descriptor.accessibility.color_only === false && ['shape', 'direction', 'text', 'audio', 'haptic'].every((mode) => descriptor.accessibility.required_modalities.includes(mode)), 'color-only-accessibility', `${descriptor.id} needs redundant non-color signals`);
  validateBudget(descriptor);
}

export function generateVisualAssetCandidate(catalog) {
  const {all, totalEntries} = validateCatalog(catalog);
  const descriptors = sorted([...all.values()], (item) => item.entry.id).map(({kind, entry}) => descriptorFor(entry, kind));
  invariant(descriptors.length <= HARD_LIMITS.maximum_descriptors, 'descriptor-budget', 'descriptor count exceeds proposal limits');
  const candidate = {
    schema: VISUAL_ASSET_SCHEMA,
    generator: {id: GENERATOR_ID, version: GENERATOR_VERSION, provenance: 'repository-original-no-external-assets'},
    authority: {proposal_only: true, integration_boundary: 'human-review-then-authored-catalog-and-cooker'},
    catalog: {id: catalog.catalog.id, generation: catalog.catalog.generation, source_entry_count: totalEntries, source_digest: hash(canonicalCatalog(catalog))},
    quality_policy: {selection: 'hardware-available-memory-and-frame-time', forced_graphics_cap: false, consumer_full_game_target: true, cpu_fallback: 'shape-text-audio-haptic-without-particle-dependence'},
    dimension_tiers: DIMENSIONS.map(tierDescriptor),
    descriptors,
  };
  candidate.receipt = {candidate_digest: hash(candidate), descriptor_count: descriptors.length, complexity: 'O(relevant-catalog-entries + descriptors)', external_assets: false};
  return candidate;
}

export function canonicalJson(value) { return stable(value); }

export function validateVisualAssetCandidate(candidate, catalog) {
  const reasons = [];
  const record = (code, detail) => reasons.push({code, detail});
  let sources;
  try { sources = validateCatalog(catalog).all; } catch (error) { return {valid: false, reasons: [{code: error.code ?? 'invalid-catalog', detail: error.message}]}; }
  try {
    closed(candidate, ['schema', 'generator', 'authority', 'catalog', 'quality_policy', 'dimension_tiers', 'descriptors', 'receipt'], 'candidate');
    invariant(candidate.schema === VISUAL_ASSET_SCHEMA, 'unsupported-candidate', 'candidate schema mismatch');
    closed(candidate.generator, ['id', 'version', 'provenance'], 'candidate.generator');
    invariant(candidate.generator.id === GENERATOR_ID && candidate.generator.version === GENERATOR_VERSION && candidate.generator.provenance === 'repository-original-no-external-assets', 'invalid-generator', 'candidate generator is not pinned');
    closed(candidate.authority, ['proposal_only', 'integration_boundary'], 'candidate.authority');
    invariant(candidate.authority.proposal_only === true, 'authority-violation', 'candidate must stay proposal-only');
    closed(candidate.catalog, ['id', 'generation', 'source_entry_count', 'source_digest'], 'candidate.catalog');
    const catalogMetadata = validateCatalog(catalog);
    invariant(candidate.catalog.id === catalog.catalog.id && candidate.catalog.generation === catalog.catalog.generation &&
      candidate.catalog.source_entry_count === catalogMetadata.totalEntries && candidate.catalog.source_digest === hash(canonicalCatalog(catalog)),
    'catalog-pin-mismatch', 'candidate does not pin the exact source catalog');
    closed(candidate.quality_policy, ['selection', 'forced_graphics_cap', 'consumer_full_game_target', 'cpu_fallback'], 'candidate.quality_policy');
    invariant(candidate.quality_policy.forced_graphics_cap === false && candidate.quality_policy.consumer_full_game_target === true, 'quality-policy', 'candidate must use adaptive quality and retain a consumer full-game target');
    invariant(Array.isArray(candidate.dimension_tiers) && candidate.dimension_tiers.length === DIMENSIONS.length && candidate.dimension_tiers.every((tier, index) => tier.dimension === DIMENSIONS[index]), 'dimension-tier', 'D4-D12 tiers must be complete and ordered');
    invariant(Array.isArray(candidate.descriptors) && candidate.descriptors.length > 0 && candidate.descriptors.length <= HARD_LIMITS.maximum_descriptors, 'descriptor-budget', 'candidate descriptor count is invalid');
    const sourceIds = new Set(); const ids = new Set(); const signatures = new Set();
    for (const descriptor of candidate.descriptors) {
      validateDescriptor(descriptor, sources);
      invariant(!ids.has(descriptor.id), 'duplicate-descriptor', `duplicate descriptor ${descriptor.id}`); ids.add(descriptor.id);
      invariant(!sourceIds.has(descriptor.source.catalog_id), 'duplicate-source', `source ${descriptor.source.catalog_id} has multiple descriptors`); sourceIds.add(descriptor.source.catalog_id);
      invariant(!signatures.has(descriptor.material.material_signature), 'material-collision', `material signature collision for ${descriptor.id}`); signatures.add(descriptor.material.material_signature);
    }
    const expected = new Set(sources.keys());
    invariant(expected.size === sourceIds.size && [...expected].every((sourceId) => sourceIds.has(sourceId)), 'catalog-coverage', 'candidate must cover each relevant catalog entry exactly once');
    closed(candidate.receipt, ['candidate_digest', 'descriptor_count', 'complexity', 'external_assets'], 'candidate.receipt');
    const receiptInput = structuredClone(candidate); delete receiptInput.receipt;
    invariant(candidate.receipt.candidate_digest === hash(receiptInput), 'digest-mismatch', 'candidate reproducibility digest mismatch');
    invariant(candidate.receipt.descriptor_count === candidate.descriptors.length && candidate.receipt.complexity === 'O(relevant-catalog-entries + descriptors)' && candidate.receipt.external_assets === false, 'invalid-receipt', 'candidate receipt does not describe this proposal');
  } catch (error) { record(error.code ?? 'validation-failure', error.message); }
  return {valid: reasons.length === 0, reasons};
}
