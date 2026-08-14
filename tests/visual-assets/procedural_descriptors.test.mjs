import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
import {DescriptorError, canonicalJson, generateVisualAssetCandidate, validateVisualAssetCandidate} from '../../tools/visual-assets/src/descriptors.mjs';

const catalogPath = new URL('../../data/content/v1/slice_d4/catalog.json', import.meta.url);
function fixture() { return JSON.parse(fs.readFileSync(catalogPath, 'utf8')); }
function codes(result) { return result.reasons.map((reason) => reason.code); }

test('repository-original descriptors exactly cover the current relevant D4 catalog and D4-D12 tiers', () => {
  const catalog = fixture();
  const candidate = generateVisualAssetCandidate(catalog);
  const result = validateVisualAssetCandidate(candidate, catalog);
  assert.equal(result.valid, true, JSON.stringify(result.reasons));
  assert.equal(candidate.catalog.source_entry_count, 66);
  assert.equal(candidate.descriptors.length, 19);
  assert.deepEqual(candidate.dimension_tiers.map((tier) => tier.dimension), [4, 5, 6, 7, 8, 9, 10, 11, 12]);
  assert.ok(candidate.descriptors.every((descriptor) => descriptor.authority.proposal_only && !descriptor.authority.runtime_asset));
  assert.ok(candidate.descriptors.every((descriptor) => descriptor.accessibility.color_only === false));
  assert.ok(candidate.descriptors.every((descriptor) => descriptor.material.spectral_primaries_nm.length === 6));
  assert.equal(candidate.quality_policy.forced_graphics_cap, false);
});

test('input ordering does not change canonical descriptor bytes or receipt', () => {
  const catalog = fixture();
  const reordered = structuredClone(catalog);
  for (const key of ['factions', 'champions', 'ghosts', 'bosses', 'weather', 'traversal_rules']) reordered[key].reverse();
  const first = generateVisualAssetCandidate(catalog);
  const second = generateVisualAssetCandidate(reordered);
  assert.equal(canonicalJson(first), canonicalJson(second));
  assert.equal(first.receipt.candidate_digest, second.receipt.candidate_digest);
});

test('unknown references, duplicate sources, color-only access, budget excess, and material collisions fail closed', () => {
  const catalog = fixture();
  const unknown = generateVisualAssetCandidate(catalog);
  unknown.descriptors[0].source.catalog_id = 'champion.unknown';
  assert.ok(codes(validateVisualAssetCandidate(unknown, catalog)).includes('unknown-catalog-reference'));

  const duplicate = generateVisualAssetCandidate(catalog);
  const firstFaction = duplicate.descriptors.find((descriptor) => descriptor.source.catalog_kind === 'faction');
  const secondFaction = duplicate.descriptors.filter((descriptor) => descriptor.source.catalog_kind === 'faction')[1];
  secondFaction.source.catalog_id = firstFaction.source.catalog_id;
  secondFaction.geometry.archetype = firstFaction.geometry.archetype;
  secondFaction.material.pbr = structuredClone(firstFaction.material.pbr);
  secondFaction.material.material_signature = firstFaction.material.material_signature;
  assert.ok(codes(validateVisualAssetCandidate(duplicate, catalog)).includes('duplicate-source'));

  const colorOnly = generateVisualAssetCandidate(catalog);
  colorOnly.descriptors[0].accessibility.required_modalities = ['color'];
  colorOnly.descriptors[0].accessibility.color_only = true;
  assert.ok(codes(validateVisualAssetCandidate(colorOnly, catalog)).includes('color-only-accessibility'));

  const overBudget = generateVisualAssetCandidate(catalog);
  overBudget.descriptors[0].budgets.consumer.triangle_lods[0] = 30_001;
  assert.ok(codes(validateVisualAssetCandidate(overBudget, catalog)).includes('budget-exceeded'));

  const collision = generateVisualAssetCandidate(catalog);
  collision.descriptors[1].material.material_signature = collision.descriptors[0].material.material_signature;
  assert.ok(codes(validateVisualAssetCandidate(collision, catalog)).includes('material-collision'));
});

test('strict closed JSON and provenance constraints reject expansion and non-original claims', () => {
  const catalog = fixture();
  const unknownField = generateVisualAssetCandidate(catalog);
  unknownField.descriptors[0].geometry.unapproved_shader_hint = 'opaque';
  assert.ok(codes(validateVisualAssetCandidate(unknownField, catalog)).includes('unknown-field'));

  const provenance = generateVisualAssetCandidate(catalog);
  provenance.descriptors[0].source.license = 'unknown-license';
  assert.ok(codes(validateVisualAssetCandidate(provenance, catalog)).includes('invalid-provenance'));

  assert.throws(() => generateVisualAssetCandidate({...catalog, schema: 'untrusted'}), (error) => error instanceof DescriptorError && error.code === 'unsupported-catalog');
});
