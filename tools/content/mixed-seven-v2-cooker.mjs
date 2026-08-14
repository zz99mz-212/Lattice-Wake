// Bounded authoring transport for D4 MixedSeven v2. This is deliberately not
// a runtime loader and does not grant cooked bytes authority over simulation.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import {randomUUID} from 'node:crypto';
import {parseJsonStrict, canonicalJson} from '../content-cooker/src/strict-json.mjs';
import {validateMixedSeven} from './mixed-seven-v2-validator.mjs';

export const MIXED_SEVEN_FORMAT = Object.freeze({
  magic: 0x3256534d, // "MSV2" in explicit little-endian bytes.
  version: 1,
  header_bytes: 120,
  schema_version: 2,
  profile_generation: 2,
});
export const MIXED_SEVEN_LIMITS = Object.freeze({
  catalog_bytes: 256 * 1024,
  localization_bytes: 128 * 1024,
  payload_bytes: 64 * 1024,
  string_count: 1024,
  string_bytes: 32 * 1024,
  reference_count: 512,
  record_count: 64,
  field_count_per_record: 128,
});

const COLLECTIONS = ['factions', 'abilities', 'tells', 'actors', 'bosses', 'lore_records'];
const ROOT_FIELDS = new Set(['schema', 'profile', 'faction_catalog', ...COLLECTIONS, 'encounter_roster', 'migration']);
const sha256 = (bytes) => crypto.createHash('sha256').update(bytes).digest();
const compare = (left, right) => left < right ? -1 : left > right ? 1 : 0;
const object = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);
const fail = (message) => { throw new Error(message); };

class Writer {
  #chunks = [];
  #length = 0;
  #limit;
  constructor(limit) { this.#limit = limit; }
  bytes(value) {
    if (!Buffer.isBuffer(value)) fail('cooker attempted to write a non-buffer');
    this.#length += value.length;
    if (this.#length > this.#limit) fail(`cooked payload exceeds ${this.#limit} bytes`);
    this.#chunks.push(value);
  }
  u8(value) { if (!Number.isInteger(value) || value < 0 || value > 0xff) fail('u8 out of range'); const out = Buffer.allocUnsafe(1); out.writeUInt8(value); this.bytes(out); }
  u16(value) { if (!Number.isInteger(value) || value < 0 || value > 0xffff) fail('u16 out of range'); const out = Buffer.allocUnsafe(2); out.writeUInt16LE(value); this.bytes(out); }
  u32(value) { if (!Number.isSafeInteger(value) || value < 0 || value > 0xffffffff) fail('u32 out of range'); const out = Buffer.allocUnsafe(4); out.writeUInt32LE(value); this.bytes(out); }
  finish() { return Buffer.concat(this.#chunks, this.#length); }
}

function checkInput(bytes, maximum, label) {
  if (!Buffer.isBuffer(bytes)) fail(`${label} must be a Buffer`);
  if (bytes.length === 0 || bytes.length > maximum) fail(`${label} exceeds bounded input limit`);
}

function normalizedCatalog(catalog) {
  if (!object(catalog)) fail('source catalog must be an object');
  const unknown = Object.keys(catalog).filter((key) => !ROOT_FIELDS.has(key));
  if (unknown.length) fail(`source catalog has unknown top-level field(s): ${unknown.sort(compare).join(', ')}`);
  const result = structuredClone(catalog);
  for (const collection of COLLECTIONS) {
    if (!Array.isArray(result[collection])) continue;
    result[collection].sort((left, right) => compare(left.id, right.id));
  }
  return result;
}

function canonicalDigest(value) {
  return sha256(Buffer.from(canonicalJson(value), 'utf8'));
}

function flatten(value, prefix = '', fields = []) {
  if (value === null || typeof value === 'string' || typeof value === 'number' || typeof value === 'boolean') {
    fields.push([prefix, String(value)]);
  } else if (Array.isArray(value)) {
    value.forEach((entry, index) => flatten(entry, `${prefix}.${index}`, fields));
  } else if (object(value)) {
    for (const key of Object.keys(value).sort(compare)) flatten(value[key], prefix ? `${prefix}.${key}` : key, fields);
  } else fail(`unsupported payload value at ${prefix}`);
  return fields;
}

function recordsFor(catalog) {
  const records = [
    ['profile', catalog.profile.id, flatten(catalog.profile)],
    ['faction_catalog', catalog.faction_catalog.id, flatten(catalog.faction_catalog)],
  ];
  for (const collection of COLLECTIONS) {
    for (const entry of catalog[collection]) records.push([collection, entry.id, flatten(entry)]);
  }
  records.push(['encounter_roster', 'encounter.d4.counterfold-judge', flatten(catalog.encounter_roster)]);
  records.push(['migration', 'migration.legacy-pair-to-mixed-seven', flatten(catalog.migration)]);
  if (records.length > MIXED_SEVEN_LIMITS.record_count) fail('record count exceeds bounded cooker limit');
  if (records.some(([, , fields]) => fields.length > MIXED_SEVEN_LIMITS.field_count_per_record)) fail('record field count exceeds bounded cooker limit');
  return records;
}

function referencesFor(catalog) {
  const refs = [];
  const add = (from, kind, target) => refs.push([from, kind, target]);
  for (const faction of catalog.factions) add(faction.id, 'faction_catalog', faction.catalog_id);
  for (const ability of catalog.abilities) for (const target of ability.tell_ids) add(ability.id, 'tell', target);
  for (const actor of catalog.actors) {
    add(actor.id, 'faction', actor.faction_id);
    for (const target of actor.tell_ids) add(actor.id, 'tell', target);
    for (const target of actor.legal_actions) add(actor.id, 'action', target);
  }
  for (const boss of catalog.bosses) {
    add(boss.id, 'encounter', boss.parent_encounter_id);
    for (const component of boss.components) add(boss.id, 'action', component.operational_action);
  }
  for (const lane of catalog.encounter_roster) {
    if (lane.actor_id) add(`lane.${lane.lane}`, 'actor', lane.actor_id);
    if (lane.boss_component_id) add(`lane.${lane.lane}`, 'boss_component', lane.boss_component_id);
  }
  for (const lore of catalog.lore_records) add(lore.id, 'faction', lore.faction_id);
  for (const alias of catalog.migration.echo_aliases) add(alias.legacy_alias, 'echo_actor', alias.actor_id);
  refs.sort((left, right) => compare(left.join('\0'), right.join('\0')));
  if (refs.length > MIXED_SEVEN_LIMITS.reference_count) fail('reference count exceeds bounded cooker limit');
  return refs;
}

function stringTable(records, references) {
  const strings = new Set(['latticewake/d4-mixed-seven/v2', 'profile.d4.mixed-seven']);
  for (const [category, id, fields] of records) {
    strings.add(category); strings.add(id);
    for (const [key, value] of fields) { strings.add(key); strings.add(value); }
  }
  for (const reference of references) for (const value of reference) strings.add(value);
  const values = [...strings].sort(compare);
  if (values.length > MIXED_SEVEN_LIMITS.string_count) fail('string count exceeds bounded cooker limit');
  let total = 0;
  for (const value of values) {
    const bytes = Buffer.from(value, 'utf8');
    if (!value || bytes.length > 0xffff) fail('cooked string is empty or exceeds u16 length');
    total += bytes.length;
  }
  if (total > MIXED_SEVEN_LIMITS.string_bytes) fail('string bytes exceed bounded cooker limit');
  return {values, index: new Map(values.map((value, index) => [value, index]))};
}

function encodePayload(records, references, table) {
  const writer = new Writer(MIXED_SEVEN_LIMITS.payload_bytes);
  writer.u16(table.values.length);
  for (const value of table.values) { const bytes = Buffer.from(value, 'utf8'); writer.u16(bytes.length); writer.bytes(bytes); }
  writer.u16(references.length);
  for (const [from, kind, target] of references) { writer.u16(table.index.get(from)); writer.u16(table.index.get(kind)); writer.u16(table.index.get(target)); }
  writer.u16(records.length);
  for (const [category, id, fields] of records) {
    writer.u16(table.index.get(category)); writer.u16(table.index.get(id)); writer.u16(fields.length);
    for (const [key, value] of fields) { writer.u16(table.index.get(key)); writer.u16(table.index.get(value)); }
  }
  return writer.finish();
}

function semanticCatalogDigest(catalog) {
  return canonicalDigest(normalizedCatalog(catalog));
}

function requireCatalog(catalog, localization) {
  const errors = validateMixedSeven(catalog, localization);
  if (!Array.isArray(errors)) fail('MixedSeven validator returned malformed errors');
  if (errors.length) fail(`MixedSeven source catalog rejected:\n${errors.join('\n')}`);
}

export function cookMixedSeven({catalogBytes, localizationBytes}) {
  checkInput(catalogBytes, MIXED_SEVEN_LIMITS.catalog_bytes, 'catalog');
  checkInput(localizationBytes, MIXED_SEVEN_LIMITS.localization_bytes, 'localization');
  const catalog = parseJsonStrict(catalogBytes, {maxBytes: MIXED_SEVEN_LIMITS.catalog_bytes, maxNodes: 20_000});
  const localization = parseJsonStrict(localizationBytes, {maxBytes: MIXED_SEVEN_LIMITS.localization_bytes, maxNodes: 20_000});
  requireCatalog(catalog, localization);
  const normalized = normalizedCatalog(catalog);
  const records = recordsFor(normalized);
  const references = referencesFor(normalized);
  const table = stringTable(records, references);
  const payload = encodePayload(records, references, table);
  const header = Buffer.alloc(MIXED_SEVEN_FORMAT.header_bytes);
  header.writeUInt32LE(MIXED_SEVEN_FORMAT.magic, 0);
  header.writeUInt16LE(MIXED_SEVEN_FORMAT.version, 4);
  header.writeUInt16LE(MIXED_SEVEN_FORMAT.schema_version, 6);
  header.writeUInt32LE(normalized.profile.generation, 8);
  header.writeUInt32LE(payload.length, 12);
  header.writeUInt16LE(table.values.length, 16);
  header.writeUInt16LE(references.length, 18);
  header.writeUInt8(normalized.encounter_roster.length, 20);
  header.writeUInt8(normalized.actors.length, 21);
  header.writeUInt8(normalized.bosses.length, 22);
  header.writeUInt8(normalized.lore_records.length, 23);
  semanticCatalogDigest(catalog).copy(header, 24);
  canonicalDigest(localization).copy(header, 56);
  const transport = sha256(Buffer.concat([header.subarray(0, 88), payload]));
  transport.copy(header, 88);
  return {bytes: Buffer.concat([header, payload]), transport_sha256: transport.toString('hex'),
    source_catalog_sha256: header.subarray(24, 56).toString('hex'),
    source_localization_sha256: header.subarray(56, 88).toString('hex'),
    counts: {strings: table.values.length, references: references.length, records: records.length, lanes: normalized.encounter_roster.length}};
}

function readU16(bytes, offset, end) {
  if (offset + 2 > end) fail('cooked payload is truncated');
  return bytes.readUInt16LE(offset);
}

// Test-only decoder/verifier. It exposes no runtime authority or simulation API.
export function decodeAndVerifyMixedSeven(bytes) {
  if (!Buffer.isBuffer(bytes) || bytes.length < MIXED_SEVEN_FORMAT.header_bytes) fail('cooked envelope is truncated');
  if (bytes.readUInt32LE(0) !== MIXED_SEVEN_FORMAT.magic || bytes.readUInt16LE(4) !== MIXED_SEVEN_FORMAT.version ||
      bytes.readUInt16LE(6) !== MIXED_SEVEN_FORMAT.schema_version || bytes.readUInt32LE(8) !== MIXED_SEVEN_FORMAT.profile_generation) fail('cooked envelope header is unknown');
  const payloadBytes = bytes.readUInt32LE(12);
  if (payloadBytes > MIXED_SEVEN_LIMITS.payload_bytes || bytes.length !== MIXED_SEVEN_FORMAT.header_bytes + payloadBytes) fail('cooked envelope payload length is invalid');
  const expected = bytes.subarray(88, 120);
  const actual = sha256(Buffer.concat([bytes.subarray(0, 88), bytes.subarray(120)]));
  if (!crypto.timingSafeEqual(expected, actual)) fail('cooked envelope transport digest does not verify');
  const stringCount = bytes.readUInt16LE(16); const refCount = bytes.readUInt16LE(18);
  if (stringCount > MIXED_SEVEN_LIMITS.string_count || refCount > MIXED_SEVEN_LIMITS.reference_count ||
      bytes[20] !== 8 || bytes[21] !== 7 || bytes[22] !== 1 || bytes[23] !== 4) fail('cooked envelope bounded counts are invalid');
  let offset = MIXED_SEVEN_FORMAT.header_bytes;
  const end = bytes.length;
  if (readU16(bytes, offset, end) !== stringCount) fail('payload string count does not match header');
  offset += 2;
  const strings = [];
  for (let index = 0; index < stringCount; index += 1) {
    const length = readU16(bytes, offset, end); offset += 2;
    if (length === 0 || offset + length > end) fail('cooked string table is truncated');
    let value;
    try { value = new TextDecoder('utf-8', {fatal: true}).decode(bytes.subarray(offset, offset + length)); } catch { fail('cooked string table has invalid UTF-8'); }
    strings.push(value); offset += length;
  }
  if (readU16(bytes, offset, end) !== refCount) fail('payload reference count does not match header');
  offset += 2;
  const indexAt = () => { const value = readU16(bytes, offset, end); offset += 2; if (value >= strings.length) fail('cooked string reference is out of range'); return strings[value]; };
  const references = [];
  for (let index = 0; index < refCount; index += 1) references.push([indexAt(), indexAt(), indexAt()]);
  const recordCount = readU16(bytes, offset, end); offset += 2;
  if (recordCount > MIXED_SEVEN_LIMITS.record_count) fail('cooked record count exceeds limit');
  const records = [];
  for (let index = 0; index < recordCount; index += 1) {
    const category = indexAt(); const id = indexAt(); const fields = readU16(bytes, offset, end); offset += 2;
    if (fields > MIXED_SEVEN_LIMITS.field_count_per_record) fail('cooked record field count exceeds limit');
    const values = {};
    for (let field = 0; field < fields; field += 1) values[indexAt()] = indexAt();
    records.push({category, id, fields: values});
  }
  if (offset !== end) fail('cooked envelope has trailing payload data');
  return {format: 'MixedSevenV2Transport', runtime_authority: false, version: bytes.readUInt16LE(4),
    profile_generation: bytes.readUInt32LE(8), source_catalog_sha256: bytes.subarray(24, 56).toString('hex'),
    source_localization_sha256: bytes.subarray(56, 88).toString('hex'), transport_sha256: expected.toString('hex'), strings, references, records};
}

// Atomic publication is test/tooling-only. A cancelled hook leaves neither a
// partial target nor a temporary artifact behind.
export async function writeMixedSevenAtomically(outputFile, cooked, hooks = {}) {
  if (!cooked?.bytes || !Buffer.isBuffer(cooked.bytes)) fail('cooked bytes are required for publication');
  decodeAndVerifyMixedSeven(cooked.bytes);
  const destination = path.resolve(outputFile);
  await fs.promises.mkdir(path.dirname(destination), {recursive: true});
  const temporary = `${destination}.tmp-${process.pid}-${randomUUID()}`;
  try {
    const handle = await fs.promises.open(temporary, 'wx', 0o644);
    try { await handle.writeFile(cooked.bytes); await handle.sync(); } finally { await handle.close(); }
    if (hooks.beforeCommit) await hooks.beforeCommit(temporary);
    await fs.promises.rename(temporary, destination);
  } finally {
    await fs.promises.unlink(temporary).catch(() => {});
  }
  return {file: destination, bytes: cooked.bytes.length, transport_sha256: cooked.transport_sha256};
}
