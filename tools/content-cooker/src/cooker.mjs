import {createHash, randomUUID} from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import {canonicalJson, parseJsonStrict} from './strict-json.mjs';
import {CATEGORY_TABLE, containsExecutableField, deriveSemantics, PLANES} from './semantics.mjs';

export const LIMITS = Object.freeze({
  sourceBytes: 1024 * 1024,
  localizationBytes: 1024 * 1024,
  entries: 96,
  referencesPerEntry: 32,
  cookedBytes: 64 * 1024,
});

const SCHEMA = 'latticewake/content-catalog/v1';
const ID = /^[a-z][a-z0-9]*(?:[._-][a-z0-9]+)*$/u;
const AXES = Object.freeze(['x1', 'x2', 'x3', 'x4']);
const ROOT_FIELDS = new Set(['schema', 'catalog', ...CATEGORY_TABLE.map(([sourceName]) => sourceName)
  .filter((sourceName) => sourceName !== 'catalog')]);
const PRESENTATION_FIELDS = new Set(['name_key', 'summary_key']);
const compareAscii = (left, right) => left < right ? -1 : left > right ? 1 : 0;

const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
const canonicalSha256 = (value) => sha256(Buffer.from(canonicalJson(value), 'utf8'));
const hex64 = (value) => value.toString(16).padStart(16, '0');

export function fnv1a64(bytes) {
  let digest = 14695981039346656037n;
  for (const byte of bytes) {
    digest ^= BigInt(byte);
    digest = BigInt.asUintN(64, digest * 1099511628211n);
  }
  return digest;
}

function requireCondition(condition, message) {
  if (!condition) throw new Error(message);
}

function validateId(value, where) {
  requireCondition(typeof value === 'string' && Buffer.byteLength(value, 'utf8') <= 95 && ID.test(value),
    `${where} is not a bounded stable identity`);
}

function validateStructuralEnvelope(catalog) {
  requireCondition(catalog && typeof catalog === 'object' && !Array.isArray(catalog),
    'source catalog root must be an object');
  const rootFields = Object.keys(catalog);
  const unknownRoot = rootFields.filter((field) => !ROOT_FIELDS.has(field));
  const missingRoot = [...ROOT_FIELDS].filter((field) => !Object.hasOwn(catalog, field));
  requireCondition(unknownRoot.length === 0,
    `source catalog has unknown top-level field(s): ${unknownRoot.sort(compareAscii).join(', ')}`);
  requireCondition(missingRoot.length === 0,
    `source catalog lacks required top-level field(s): ${missingRoot.sort(compareAscii).join(', ')}`);

  for (const [sourceName] of CATEGORY_TABLE) {
    const sourceEntries = sourceName === 'catalog' ? [catalog.catalog] : catalog[sourceName];
    requireCondition(Array.isArray(sourceEntries), `${sourceName} must be an array`);
    for (const entry of sourceEntries) {
      requireCondition(entry && typeof entry === 'object' && !Array.isArray(entry),
        `${sourceName} contains a non-object entry`);
      requireCondition(entry.presentation && typeof entry.presentation === 'object' &&
        !Array.isArray(entry.presentation), `${entry.id ?? sourceName} presentation must be an object`);
      const presentationFields = Object.keys(entry.presentation);
      const unknownPresentation = presentationFields.filter((field) => !PRESENTATION_FIELDS.has(field));
      const missingPresentation = [...PRESENTATION_FIELDS]
        .filter((field) => !Object.hasOwn(entry.presentation, field));
      requireCondition(unknownPresentation.length === 0,
        `${entry.id ?? sourceName} presentation has unknown field(s): ${unknownPresentation.sort(compareAscii).join(', ')}`);
      requireCondition(missingPresentation.length === 0,
        `${entry.id ?? sourceName} presentation lacks required field(s): ${missingPresentation.sort(compareAscii).join(', ')}`);
      requireCondition(typeof entry.presentation.name_key === 'string' &&
        typeof entry.presentation.summary_key === 'string',
      `${entry.id ?? sourceName} presentation localization references must be strings`);
    }
  }
}

class LittleEndianWriter {
  #chunks = [];
  #size = 0;
  u8(value) {
    requireCondition(Number.isInteger(value) && value >= 0 && value <= 0xff, 'u8 field is out of range');
    const bytes = Buffer.allocUnsafe(1); bytes.writeUInt8(value); this.#push(bytes);
  }
  u16(value) {
    requireCondition(Number.isInteger(value) && value >= 0 && value <= 0xffff, 'u16 field is out of range');
    const bytes = Buffer.allocUnsafe(2); bytes.writeUInt16LE(value); this.#push(bytes);
  }
  u32(value) {
    requireCondition(Number.isSafeInteger(value) && value >= 0 && value <= 0xffffffff, 'u32 field is out of range');
    const bytes = Buffer.allocUnsafe(4); bytes.writeUInt32LE(value); this.#push(bytes);
  }
  u64(value) {
    requireCondition(typeof value === 'bigint' && value >= 0n && value <= 0xffffffffffffffffn, 'u64 field is out of range');
    const bytes = Buffer.allocUnsafe(8); bytes.writeBigUInt64LE(value); this.#push(bytes);
  }
  text(value) {
    requireCondition(typeof value === 'string' && value.length > 0 && Buffer.byteLength(value, 'ascii') <= 95 &&
      /^[\x21-\x7e]+$/u.test(value), 'cooked text is not bounded printable ASCII');
    const bytes = Buffer.from(value, 'ascii');
    this.u8(bytes.length); this.#push(bytes);
  }
  #push(bytes) {
    this.#size += bytes.length;
    requireCondition(this.#size <= LIMITS.cookedBytes, `cooked stream exceeds ${LIMITS.cookedBytes} bytes`);
    this.#chunks.push(bytes);
  }
  finish() { return Buffer.concat(this.#chunks, this.#size); }
}

function collectEntries(catalog) {
  const byId = new Map();
  const entries = [];
  for (const [sourceName, category, categoryCode] of CATEGORY_TABLE) {
    const sourceEntries = sourceName === 'catalog' ? [catalog.catalog] : catalog[sourceName];
    requireCondition(Array.isArray(sourceEntries), `${sourceName} must be an array`);
    for (const entry of sourceEntries) {
      requireCondition(entry && typeof entry === 'object' && !Array.isArray(entry), `${sourceName} contains a non-object entry`);
      validateId(entry.id, `${sourceName}.id`);
      validateId(entry.origin_id, `${entry.id}.origin_id`);
      requireCondition(!byId.has(entry.id), `duplicate stable identity ${entry.id}`);
      const record = {sourceName, category, categoryCode, entry};
      entries.push(record);
      byId.set(entry.id, record);
    }
  }
  requireCondition(entries.length > 0 && entries.length <= LIMITS.entries,
    `entry count ${entries.length} exceeds native limit ${LIMITS.entries}`);
  return {entries, byId};
}

function collectReferences(record, byId, maximum) {
  const references = new Map();
  const walk = (value, key = '') => {
    if (typeof value === 'string') {
      if (key !== 'id' && key !== 'origin_id' && value !== record.entry.id && byId.has(value)) {
        references.set(value, byId.get(value));
      }
    } else if (Array.isArray(value)) {
      for (const item of value) walk(item);
    } else if (value && typeof value === 'object') {
      for (const [childKey, child] of Object.entries(value)) walk(child, childKey);
    }
  };
  walk(record.entry);
  requireCondition(references.size <= maximum && references.size <= LIMITS.referencesPerEntry,
    `${record.entry.id} has ${references.size} references, above its bounded limit`);
  return [...references.values()].sort((left, right) => compareAscii(left.entry.id, right.entry.id));
}

function validateParent(contentGeneration, catalogId, parentReceipt, parentBytes) {
  requireCondition(Number.isSafeInteger(contentGeneration) && contentGeneration > 0 && contentGeneration <= 0xffffffff,
    'catalog.generation must be a positive u32');
  if (contentGeneration === 1) {
    requireCondition((parentReceipt === undefined || parentReceipt === null) &&
      (parentBytes === undefined || parentBytes === null), 'generation 1 cannot declare parent evidence');
    return {generation: 0, digest: 0n, sha256: null};
  }
  requireCondition(parentReceipt && typeof parentReceipt === 'object', 'generation >1 requires a parent receipt');
  requireCondition(parentReceipt.schema === 'latticewake/content-cooker-receipt/v1', 'parent receipt schema is unknown');
  requireCondition(parentReceipt.catalog_id === catalogId, 'parent receipt belongs to another catalog');
  requireCondition(parentReceipt.content_generation === contentGeneration - 1, 'parent receipt generation is not immediate');
  requireCondition(typeof parentReceipt.cooked?.fnv1a64 === 'string' && /^[0-9a-f]{16}$/u.test(parentReceipt.cooked.fnv1a64),
    'parent receipt lacks an exact FNV-1a-64 catalog digest');
  requireCondition(typeof parentReceipt.cooked?.sha256 === 'string' && /^[0-9a-f]{64}$/u.test(parentReceipt.cooked.sha256),
    'parent receipt lacks an exact SHA-256 cooked digest');
  requireCondition(Buffer.isBuffer(parentBytes), 'generation >1 requires the parent cooked object');
  requireCondition(Number.isSafeInteger(parentReceipt.cooked.bytes) && parentReceipt.cooked.bytes > 0 &&
    parentReceipt.cooked.bytes <= LIMITS.cookedBytes, 'parent receipt cooked byte count is invalid');
  requireCondition(parentBytes.length === parentReceipt.cooked.bytes && sha256(parentBytes) === parentReceipt.cooked.sha256,
    'parent cooked object does not match its receipt');
  requireCondition(hex64(fnv1a64(parentBytes)) === parentReceipt.cooked.fnv1a64,
    'parent cooked object has the wrong catalog identity digest');
  requireCondition(parentBytes.length >= 22 && parentBytes.readUInt32LE(0) === 0x3143544c &&
    parentBytes.readUInt16LE(4) === 1 && parentBytes.readUInt32LE(6) === parentReceipt.content_generation,
    'parent cooked object header does not match its receipt generation');
  return {generation: parentReceipt.content_generation, digest: BigInt(`0x${parentReceipt.cooked.fnv1a64}`),
    sha256: parentReceipt.cooked.sha256};
}

function encodeCatalog({catalog, entries, byId, parent}) {
  const budget = catalog.catalog.resource_budget;
  requireCondition(budget && typeof budget === 'object' && !Array.isArray(budget), 'resource budget is missing');
  for (const key of ['max_entries', 'max_references_per_entry', 'max_active_actors', 'max_active_weather_events', 'max_active_tells']) {
    requireCondition(Number.isSafeInteger(budget[key]) && budget[key] > 0 && budget[key] <= 0xff,
      `resource budget ${key} is not a positive u8`);
  }
  requireCondition(budget.max_entries <= LIMITS.entries && entries.length <= budget.max_entries, 'declared entry budget is invalid or exceeded');
  requireCondition(budget.max_references_per_entry <= LIMITS.referencesPerEntry, 'declared reference budget exceeds native storage');
  requireCondition(budget.validation_complexity === 'O(entries+references)', 'source must declare linear validation');
  const dimensions = catalog.catalog.dimensions;
  requireCondition(dimensions && dimensions.minimum === 4 && dimensions.maximum === 4, 'only the current operational D4 schema is cookable');

  const writer = new LittleEndianWriter();
  writer.u32(0x3143544c); // "LTC1" in explicit little-endian bytes.
  writer.u16(1);
  writer.u32(catalog.catalog.generation);
  writer.u32(parent.generation);
  writer.u64(parent.digest);
  writer.text(SCHEMA);
  writer.text(catalog.catalog.id);
  writer.text(catalog.catalog.origin_id);
  writer.u8(4);
  for (const axis of AXES) writer.text(axis);
  for (const plane of PLANES) writer.text(plane);
  writer.u8(budget.max_entries);
  writer.u8(budget.max_references_per_entry);
  writer.u8(budget.max_active_actors);
  writer.u8(budget.max_active_weather_events);
  writer.u8(budget.max_active_tells);
  writer.u8(1);
  writer.u8(entries.length);

  const cookedEntries = [];
  for (const record of [...entries].sort((left, right) => compareAscii(left.entry.id, right.entry.id))) {
    const semantic = deriveSemantics(record.category, record.entry);
    const references = collectReferences(record, byId, budget.max_references_per_entry);
    writer.u8(record.categoryCode);
    writer.u32(semantic.bits);
    writer.text(record.entry.id);
    writer.text(record.entry.origin_id);
    writer.u8(references.length);
    for (const reference of references) {
      writer.u8(reference.categoryCode);
      writer.text(reference.entry.id);
    }
    cookedEntries.push({...record, semantic, references});
  }
  return {bytes: writer.finish(), cookedEntries};
}

export async function cookCatalog({catalogBytes, localizationBytes, validatorBytes, validateCatalog,
                                   parentReceipt, parentBytes}) {
  requireCondition(Buffer.byteLength(catalogBytes) <= LIMITS.sourceBytes, 'catalog source exceeds byte budget');
  requireCondition(Buffer.byteLength(localizationBytes) <= LIMITS.localizationBytes, 'localization source exceeds byte budget');
  requireCondition(Buffer.isBuffer(validatorBytes) && validatorBytes.length > 0 && validatorBytes.length <= LIMITS.sourceBytes,
    'a bounded semantic validator source is required');
  requireCondition(typeof validateCatalog === 'function', 'a pinned semantic validator is required');
  const catalog = parseJsonStrict(catalogBytes, {maxBytes: LIMITS.sourceBytes});
  const localization = parseJsonStrict(localizationBytes, {maxBytes: LIMITS.localizationBytes});
  validateStructuralEnvelope(catalog);
  const errors = validateCatalog(catalog, localization);
  requireCondition(Array.isArray(errors), 'semantic validator returned a malformed result');
  if (errors.length > 0) throw new Error(`source catalog rejected:\n${errors.join('\n')}`);
  requireCondition(catalog.schema === SCHEMA, `unknown source schema ${catalog.schema}`);
  requireCondition(!containsExecutableField(catalog), 'source catalog contains executable fields');

  const {entries, byId} = collectEntries(catalog);
  requireCondition(entries.length === 67, `current D4 production slice must contain exactly 67 entries, got ${entries.length}`);
  const parent = validateParent(catalog.catalog.generation, catalog.catalog.id, parentReceipt, parentBytes);
  const {bytes, cookedEntries} = encodeCatalog({catalog, entries, byId, parent});
  const cookedFnv = fnv1a64(bytes);
  const localizationKeys = [...new Set(entries.flatMap(({entry}) =>
    [entry.presentation?.name_key, entry.presentation?.summary_key]))].sort();
  requireCondition(localizationKeys.every((key) => typeof key === 'string' && typeof localization[key] === 'string'),
    'localization references are incomplete');
  const origins = cookedEntries.filter(({category}) => category === 'Origin').map(({entry}) => {
    requireCondition(typeof entry.source_kind === 'string' && typeof entry.license === 'string' && typeof entry.adaptation === 'string',
      `${entry.id} lacks origin/license/adaptation pins`);
    return {id: entry.id, source_kind: entry.source_kind, license: entry.license,
      adaptation_sha256: sha256(Buffer.from(entry.adaptation, 'utf8'))};
  }).sort((left, right) => compareAscii(left.id, right.id));
  const semanticPredicates = cookedEntries.map(({entry, semantic}) => ({id: entry.id, predicates: semantic.names}));
  const performanceCaps = cookedEntries.filter(({semantic}) => semantic.names.includes('PerformanceCap'))
    .map(({entry}) => ({id: entry.id, declaration: entry.performance_cost,
      sha256: canonicalSha256(entry.performance_cost)}));
  const referenceCount = cookedEntries.reduce((sum, entry) => sum + entry.references.length, 0);

  const receipt = {
    schema: 'latticewake/content-cooker-receipt/v1',
    recipe: {
      id: 'latticewake-ltc1-d4-source-cooker',
      version: 1,
      complexity: 'O(N log N + R)',
      workload_units: {N: 'bounded validated JSON nodes', R: 'typed stable-identity references'},
      limits: {maximum_entries: LIMITS.entries, maximum_references_per_entry: LIMITS.referencesPerEntry,
        maximum_cooked_bytes: LIMITS.cookedBytes},
    },
    source_schema: SCHEMA,
    catalog_id: catalog.catalog.id,
    content_generation: catalog.catalog.generation,
    parent: {content_generation: parent.generation, catalog_fnv1a64: hex64(parent.digest), cooked_sha256: parent.sha256},
    source_files: [
      {role: 'catalog', sha256: sha256(catalogBytes)},
      {role: 'localization/en-US', sha256: sha256(localizationBytes)},
      {role: 'semantic-validator', sha256: sha256(validatorBytes)},
    ],
    source_canonical_json_sha256: canonicalSha256(catalog),
    localization: {locale: localization.locale, referenced_keys: localizationKeys,
      referenced_values_sha256: canonicalSha256(Object.fromEntries(localizationKeys.map((key) => [key, localization[key]])))},
    origins,
    semantic_predicates: semanticPredicates,
    semantic_predicates_sha256: canonicalSha256(semanticPredicates),
    performance_caps: performanceCaps,
    performance_caps_sha256: canonicalSha256(performanceCaps),
    counts: {entries: entries.length, references: referenceCount, localization_references: localizationKeys.length,
      performance_caps: performanceCaps.length},
    cooked: {format: 'LTC1', byte_order: 'little-endian', bytes: bytes.length,
      sha256: sha256(bytes), fnv1a64: hex64(cookedFnv)},
  };
  return {bytes, receipt, receiptBytes: Buffer.from(`${canonicalJson(receipt)}\n`, 'utf8')};
}

async function writeImmutable(file, bytes) {
  await fs.promises.mkdir(path.dirname(file), {recursive: true});
  const temporary = `${file}.tmp-${process.pid}-${randomUUID()}`;
  const handle = await fs.promises.open(temporary, 'wx', 0o644);
  try {
    await handle.writeFile(bytes);
    await handle.sync();
  } finally {
    await handle.close();
  }
  try {
    // link() creates the content-addressed name without replacing an existing
    // object. rename() would overwrite on POSIX and would violate immutability.
    await fs.promises.link(temporary, file);
  } catch (error) {
    if (error.code !== 'EEXIST') throw error;
    const existing = await fs.promises.readFile(file);
    requireCondition(existing.equals(bytes), `immutable cooked object collision at ${file}`);
  } finally {
    await fs.promises.unlink(temporary).catch(() => {});
  }
}

async function replaceAtomic(file, bytes) {
  const temporary = `${file}.tmp-${process.pid}-${randomUUID()}`;
  const handle = await fs.promises.open(temporary, 'wx', 0o644);
  try {
    await handle.writeFile(bytes);
    await handle.sync();
  } finally {
    await handle.close();
  }
  await fs.promises.rename(temporary, file);
}

async function syncDirectory(directory) {
  const handle = await fs.promises.open(directory, 'r');
  try { await handle.sync(); } finally { await handle.close(); }
}

async function requireSecurePublicationDirectory(directory) {
  const stat = await fs.promises.lstat(directory);
  requireCondition(stat.isDirectory() && !stat.isSymbolicLink(),
    `content publication path is not a real directory: ${directory}`);
  requireCondition((stat.mode & 0o022) === 0,
    `content publication directory is group- or world-writable: ${directory}`);
}

// The receipt is the single publication head. A crash after the immutable
// object write leaves the prior receipt valid; a crash after receipt rename
// leaves a complete object already durable.
export async function publishCooked(outputDirectory, cooked, testHooks = {}) {
  requireCondition(cooked?.receipt?.cooked?.sha256 === sha256(cooked.bytes), 'receipt does not bind cooked bytes');
  const directory = path.resolve(outputDirectory);
  const objects = path.join(directory, 'objects');
  // The native receipt loader deliberately rejects group/world-writable
  // publication directories.  Pass an explicit mode so a cooperative umask
  // (for example 0002) cannot make a freshly cooked tree unusable.  Existing
  // insecure directories fail closed instead of being silently chmodded.
  await fs.promises.mkdir(directory, {recursive: true, mode: 0o755});
  await requireSecurePublicationDirectory(directory);
  await fs.promises.mkdir(objects, {recursive: true, mode: 0o755});
  await requireSecurePublicationDirectory(objects);
  const objectName = `${cooked.receipt.cooked.sha256}.ltc`;
  const objectPath = path.join(objects, objectName);
  await writeImmutable(objectPath, cooked.bytes);
  await syncDirectory(objects);
  if (testHooks.afterObject) await testHooks.afterObject(objectPath);
  const published = {...cooked.receipt, object: `objects/${objectName}`};
  const receiptBytes = Buffer.from(`${canonicalJson(published)}\n`, 'utf8');
  const receiptPath = path.join(directory, 'catalog.receipt.json');
  await replaceAtomic(receiptPath, receiptBytes);
  await syncDirectory(directory);
  return {objectPath, receiptPath, receipt: published};
}

export function readStrictJsonFile(file, maximumBytes = LIMITS.sourceBytes) {
  const bytes = fs.readFileSync(file);
  return {bytes, value: parseJsonStrict(bytes, {maxBytes: maximumBytes})};
}
