import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import test from 'node:test';
import {fileURLToPath, pathToFileURL} from 'node:url';

import {cookCatalog, publishCooked} from '../src/cooker.mjs';
import {parseJsonStrict} from '../src/strict-json.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');
const catalogPath = path.join(root, 'data/content/v1/slice_d4/catalog.json');
const localizationPath = path.join(root, 'data/content/v1/slice_d4/localization/en-US.json');
const validatorPath = path.join(root, 'tests/content/validate-d4-content.mjs');
const validatorBytes = fs.readFileSync(validatorPath);
const {validateCatalog} = await import(pathToFileURL(validatorPath).href);
const catalogBytes = fs.readFileSync(catalogPath);
const localizationBytes = fs.readFileSync(localizationPath);

const source = () => structuredClone(parseJsonStrict(catalogBytes));
const localization = () => structuredClone(parseJsonStrict(localizationBytes));
const encode = (value, spacing = 0) => Buffer.from(JSON.stringify(value, null, spacing));
const cook = (catalog = catalogBytes, localized = localizationBytes, parentReceipt, parentBytes) =>
  cookCatalog({catalogBytes: catalog, localizationBytes: localized, validatorBytes, validateCatalog,
    parentReceipt, parentBytes});

test('current 67-entry catalog cooks to the exact native canonical vector', async () => {
  const result = await cook();
  const repeated = await cook();
  assert.equal(result.bytes.length, 10109);
  assert.equal(result.receipt.cooked.fnv1a64, '68db9e8b8671df5b');
  assert.equal(result.receipt.cooked.sha256, '481e622897c5a862a1a097f3b9f3666d2cdce5a238ec5f8f6233e3174dc40fa5');
  assert.deepEqual(result.receipt.counts, {
    entries: 67, references: 247, localization_references: 134, performance_caps: 28,
  });
  assert.equal(result.receipt.semantic_predicates.length, 67);
  assert.equal(result.receipt.origins.length, 1);
  assert.deepEqual(result.receipt.origins[0].license, 'repository-owner-authored');
  assert.equal(result.receipt.parent.content_generation, 0);
  assert.equal(result.receipt.parent.catalog_fnv1a64, '0000000000000000');
  assert.match(result.receipt.semantic_predicates_sha256, /^[0-9a-f]{64}$/u);
  assert.match(result.receipt.performance_caps_sha256, /^[0-9a-f]{64}$/u);
  assert.ok(result.receiptBytes.equals(repeated.receiptBytes), 'identical inputs produce an identical full receipt');
  assert.ok(result.bytes.equals(repeated.bytes), 'identical inputs produce identical cooked bytes');
});

test('collection, reference, and JSON member ordering cannot alter cooked bytes', async () => {
  const reordered = source();
  for (const [key, value] of Object.entries(reordered)) {
    if (Array.isArray(value)) reordered[key] = [...value].reverse();
  }
  const reverseKnownReferences = (value, key = '') => {
    if (Array.isArray(value)) {
      if (key !== 'axis_ids' && /(?:_ids|_refs|counters|preconditions|consequences|seasonal_adaptations)$/u.test(key)) value.reverse();
      for (const item of value) reverseKnownReferences(item);
    } else if (value && typeof value === 'object') {
      for (const [childKey, child] of Object.entries(value)) reverseKnownReferences(child, childKey);
    }
  };
  reverseKnownReferences(reordered);
  const reverseMembers = (value) => Array.isArray(value) ? value.map(reverseMembers) :
    value && typeof value === 'object' ? Object.fromEntries(Object.entries(value).reverse()
      .map(([key, child]) => [key, reverseMembers(child)])) : value;
  const first = await cook();
  const secondBytes = encode(reverseMembers(reordered), 2);
  const second = await cook(secondBytes);
  assert.ok(first.bytes.equals(second.bytes));
  assert.equal(first.receipt.semantic_predicates_sha256, second.receipt.semantic_predicates_sha256);
  assert.notEqual(first.receipt.source_files[0].sha256, second.receipt.source_files[0].sha256,
    'raw source receipt still records the physically reordered file');
});

test('semantic admission is derived and hostile mutations fail closed', async (context) => {
  const cases = [
    ['inaccessible tell', (value) => { value.tells[0].modalities = ['text', 'shape', 'audio']; }],
    ['seasonless weather', (value) => { value.weather[0].season_ids = []; }],
    ['dimensionless world route', (value) => { value.worlds[0].required_plane_ids = []; }],
    ['executable field', (value) => { value.ghosts[0].script = 'mutate-world()'; }],
    ['missing performance cap', (value) => { delete value.bosses[0].performance_cost; }],
    ['hidden AI observation', (value) => { value.champions[0].ai.observation_contract = 'hidden-world'; }],
    ['missing typed reference', (value) => { value.quests[0].world_id = 'world.missing'; }],
    ['missing origin license pin', (value) => { delete value.origins[0].license; }],
  ];
  for (const [name, mutate] of cases) {
    await context.test(name, async () => {
      const hostile = source();
      mutate(hostile);
      await assert.rejects(cook(encode(hostile)), /rejected|executable|origin\/license/u);
    });
  }
  const missingLocalization = localization();
  delete missingLocalization['tell.route-pulse.name'];
  await assert.rejects(cook(catalogBytes, encode(missingLocalization)), /missing localization/u);
});

test('normative structural schema closes root and presentation objects', async () => {
  const unknownRoot = source();
  unknownRoot.future_authority = {enabled: true};
  await assert.rejects(cook(encode(unknownRoot)), /unknown top-level field.*future_authority/u);

  const unknownPresentation = source();
  unknownPresentation.ghosts[0].presentation.runtime_script = 'ignored-before-fix';
  await assert.rejects(cook(encode(unknownPresentation)),
    /presentation has unknown field.*runtime_script/u);

  const missingRoot = source();
  delete missingRoot.weather;
  await assert.rejects(cook(encode(missingRoot)), /lacks required top-level field.*weather/u);
});

test('strict JSON reader rejects duplicate names, malformed UTF-8, trailing data, depth and count bombs', () => {
  assert.throws(() => parseJsonStrict(Buffer.from('{"a":1,"a":2}')), /duplicate object name/u);
  assert.throws(() => parseJsonStrict(Buffer.from([0x7b, 0x22, 0xff, 0x22, 0x3a, 0x31, 0x7d])), /UTF-8/u);
  assert.throws(() => parseJsonStrict(Buffer.from('{} true')), /trailing JSON data/u);
  assert.throws(() => parseJsonStrict(Buffer.from('[[[0]]]'), {maxDepth: 1}), /nesting/u);
  assert.throws(() => parseJsonStrict(Buffer.from('[0,1,2]'), {maxNodes: 2}), /node count/u);
});

test('generation chain requires the exact immediately preceding receipt', async () => {
  const generationOne = await cook();
  const next = source();
  next.catalog.generation = 2;
  const generationTwo = await cook(encode(next), localizationBytes, generationOne.receipt, generationOne.bytes);
  assert.equal(generationTwo.receipt.parent.content_generation, 1);
  assert.equal(generationTwo.receipt.parent.catalog_fnv1a64, generationOne.receipt.cooked.fnv1a64);
  assert.equal(generationTwo.bytes.readUInt32LE(10), 1);
  assert.equal(generationTwo.bytes.readBigUInt64LE(14), BigInt(`0x${generationOne.receipt.cooked.fnv1a64}`));

  await assert.rejects(cook(encode(next)), /requires a parent receipt/u);
  const wrong = structuredClone(generationOne.receipt);
  wrong.content_generation = 7;
  await assert.rejects(cook(encode(next), localizationBytes, wrong, generationOne.bytes), /generation is not immediate/u);
  const corruptParent = Buffer.from(generationOne.bytes);
  corruptParent[corruptParent.length - 1] ^= 1;
  await assert.rejects(cook(encode(next), localizationBytes, generationOne.receipt, corruptParent),
    /parent cooked object does not match/u);
  await assert.rejects(cook(catalogBytes, localizationBytes, generationOne.receipt, generationOne.bytes), /generation 1 cannot/u);
});

test('content-addressed object plus receipt head is atomic across interruption and collision', async () => {
  const directory = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'latticewake-cooker-test-'));
  try {
    const generationOne = await cook();
    const first = await publishCooked(directory, generationOne);
    const priorReceipt = await fs.promises.readFile(first.receiptPath);
    const nextSource = source();
    nextSource.catalog.generation = 2;
    const generationTwo = await cook(encode(nextSource), localizationBytes, generationOne.receipt, generationOne.bytes);
    await assert.rejects(publishCooked(directory, generationTwo, {
      afterObject: async () => { throw new Error('injected interruption'); },
    }), /injected interruption/u);
    assert.ok((await fs.promises.readFile(first.receiptPath)).equals(priorReceipt),
      'publication head stays on generation one');
    const second = await publishCooked(directory, generationTwo);
    assert.equal(JSON.parse(await fs.promises.readFile(second.receiptPath, 'utf8')).content_generation, 2);

    await fs.promises.writeFile(second.objectPath, Buffer.from('collision'));
    await assert.rejects(publishCooked(directory, generationTwo), /immutable cooked object collision/u);
  } finally {
    await fs.promises.rm(directory, {recursive: true, force: true});
  }
});

test('publication directories remain loader-safe under a cooperative umask', async () => {
  const parent = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'latticewake-cooker-mode-'));
  const directory = path.join(parent, 'publication');
  const priorUmask = process.umask(0o002);
  try {
    const cooked = await cook();
    await publishCooked(directory, cooked);
  } finally {
    process.umask(priorUmask);
  }
  try {
    const rootMode = (await fs.promises.stat(directory)).mode;
    const objectsMode = (await fs.promises.stat(path.join(directory, 'objects'))).mode;
    assert.equal(rootMode & 0o022, 0, 'publication root must not be group/world writable');
    assert.equal(objectsMode & 0o022, 0, 'objects directory must not be group/world writable');
  } finally {
    await fs.promises.rm(parent, {recursive: true, force: true});
  }
});

test('CLI publishes only bounded result metadata and fails on unknown options', async () => {
  const directory = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'latticewake-cooker-cli-'));
  try {
    const cli = path.join(root, 'tools/content-cooker/src/cli.mjs');
    const result = spawnSync(process.execPath, [cli, '--catalog', catalogPath, '--localization', localizationPath,
      '--validator', validatorPath, '--output-dir', directory], {cwd: root, encoding: 'utf8'});
    assert.equal(result.status, 0, result.stderr);
    const line = JSON.parse(result.stdout);
    assert.equal(line.entries, 67);
    assert.equal(line.fnv1a64, '68db9e8b8671df5b');
    assert.ok(fs.existsSync(path.join(directory, line.object)));
    assert.ok(fs.existsSync(path.join(directory, line.receipt)));

    const next = source();
    next.catalog.generation = 2;
    const nextCatalogPath = path.join(directory, 'generation-2.json');
    await fs.promises.writeFile(nextCatalogPath, encode(next));
    const chained = spawnSync(process.execPath, [cli, '--catalog', nextCatalogPath,
      '--localization', localizationPath, '--validator', validatorPath, '--output-dir', directory,
      '--parent-receipt', path.join(directory, line.receipt)], {cwd: root, encoding: 'utf8'});
    assert.equal(chained.status, 0, chained.stderr);
    assert.equal(JSON.parse(chained.stdout).generation, 2);
    assert.equal(JSON.parse(await fs.promises.readFile(path.join(directory, line.receipt), 'utf8')).parent.content_generation, 1);

    const invalid = spawnSync(process.execPath, [cli, '--unknown', 'x'], {cwd: root, encoding: 'utf8'});
    assert.equal(invalid.status, 1);
    assert.match(invalid.stderr, /unknown option|missing required option/u);
  } finally {
    await fs.promises.rm(directory, {recursive: true, force: true});
  }
});
