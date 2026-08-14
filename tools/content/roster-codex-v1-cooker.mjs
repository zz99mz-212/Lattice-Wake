#!/usr/bin/env node
import { createHash, timingSafeEqual } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { defaultCodexPath, defaultSchemaPath, validateCodex } from './roster-codex-v1-validator.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const decoder = new TextDecoder('utf-8', { fatal: true });
const encoder = new TextEncoder();

export const FORMAT = Object.freeze({
  magic: 'LWRCV1LE', version: 1, headerBytes: 144, flags: 0,
  maxSemanticJsonBytes: 131072, maxLocalizationBytes: 32768, maxPayloadBytes: 163840,
  counts: ['dimensions', 'factions', 'champions', 'echo_types', 'enemy_lineages', 'world_bosses', 'lore', 'training_contracts', 'localizations'],
  layout: Object.freeze({ magic: 0, version: 8, headerBytes: 10, flags: 12, semanticBytes: 16, localizationBytes: 20, payloadBytes: 24, counts: 28, semanticDigest: 46, localizationDigest: 78, payloadDigest: 110, reserved: 142 })
});

const unorderedTables = new Map([
  ['factions', (value) => value.id], ['champions', (value) => value.id], ['echo_types', (value) => value.id],
  ['enemy_lineages', (value) => value.id], ['world_bosses', (value) => value.id], ['lore', (value) => value.id],
  ['training_contracts', (value) => `${value.actor_kind}:${value.entity_id}`]
]);

function sha256(bytes) { return createHash('sha256').update(bytes).digest(); }
function equalDigest(left, right) { return left.length === right.length && timingSafeEqual(left, right); }
function fail(message) { throw new Error(`roster-codex-v1 cooker: ${message}`); }
function isObject(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }

/** Strict JSON parsing that rejects duplicate object members before JSON.parse can discard them. */
export function parseUniqueJson(text, origin = 'JSON') {
  let cursor = 0;
  const whitespace = () => { while (/\s/.test(text[cursor] ?? '')) cursor += 1; };
  const string = () => {
    const start = cursor;
    if (text[cursor] !== '"') fail(`${origin}: expected string at byte ${cursor}`);
    cursor += 1;
    while (cursor < text.length) {
      if (text[cursor] === '\\') { cursor += 2; continue; }
      if (text[cursor] === '"') { cursor += 1; return JSON.parse(text.slice(start, cursor)); }
      if (text.charCodeAt(cursor) < 0x20) fail(`${origin}: control character in string`);
      cursor += 1;
    }
    fail(`${origin}: unterminated string`);
  };
  const primitive = () => {
    const start = cursor;
    while (cursor < text.length && !/[\s,\]}]/.test(text[cursor])) cursor += 1;
    try { return JSON.parse(text.slice(start, cursor)); } catch { fail(`${origin}: invalid primitive at byte ${start}`); }
  };
  const value = () => {
    whitespace();
    if (text[cursor] === '"') return string();
    if (text[cursor] === '{') {
      cursor += 1; whitespace(); const object = {}; const keys = new Set();
      if (text[cursor] === '}') { cursor += 1; return object; }
      while (true) {
        whitespace(); const key = string();
        if (keys.has(key)) fail(`${origin}: duplicate object member ${JSON.stringify(key)}`);
        keys.add(key); whitespace();
        if (text[cursor] !== ':') fail(`${origin}: expected ':' after ${JSON.stringify(key)}`);
        cursor += 1; object[key] = value(); whitespace();
        if (text[cursor] === '}') { cursor += 1; return object; }
        if (text[cursor] !== ',') fail(`${origin}: expected ',' or '}'`);
        cursor += 1;
      }
    }
    if (text[cursor] === '[') {
      cursor += 1; whitespace(); const array = [];
      if (text[cursor] === ']') { cursor += 1; return array; }
      while (true) {
        array.push(value()); whitespace();
        if (text[cursor] === ']') { cursor += 1; return array; }
        if (text[cursor] !== ',') fail(`${origin}: expected ',' or ']'`);
        cursor += 1;
      }
    }
    return primitive();
  };
  const result = value(); whitespace();
  if (cursor !== text.length) fail(`${origin}: trailing JSON data at byte ${cursor}`);
  return result;
}

function readStrictJson(path) {
  let text;
  try { text = decoder.decode(readFileSync(path)); } catch { fail(`${path}: invalid UTF-8`); }
  return parseUniqueJson(text, path);
}

function canonicalValue(value, path = []) {
  if (Array.isArray(value)) {
    const table = path.length === 1 ? unorderedTables.get(path[0]) : undefined;
    const copy = value.map((item, index) => canonicalValue(item, [...path, String(index)]));
    return table ? copy.sort((left, right) => table(left).localeCompare(table(right), 'en')) : copy;
  }
  if (isObject(value)) {
    const result = {};
    for (const key of Object.keys(value).sort((left, right) => left.localeCompare(right, 'en'))) result[key] = canonicalValue(value[key], [...path, key]);
    return result;
  }
  if (typeof value === 'string' || typeof value === 'number' || typeof value === 'boolean' || value === null) return value;
  fail(`unsupported semantic value at ${path.join('.')}`);
}

export function canonicalSemanticJson(codex) { return JSON.stringify(canonicalValue(codex)); }

function validateAdmission(codex, schema) {
  const result = validateCodex(codex, schema);
  if (!result.ok) fail(`validated authoring admission failed\n${result.errors.map((error) => `- ${error}`).join('\n')}`);
  if (codex.runtime_authority !== false) fail('runtime_authority must remain false');
}

function countValue(codex, name) { return name === 'localizations' ? 0 : codex[name].length; }

/** Cook to a bounded little-endian transport. The payload is canonical semantic JSON followed by an optional localization JSON segment. */
export function cookCodex(codex, schema) {
  validateAdmission(codex, schema);
  const semantic = encoder.encode(canonicalSemanticJson(codex));
  const localization = new Uint8Array(0); // V1 authoring forbids localization indirection, but the transport reserves a verified segment.
  const payloadBytes = semantic.length + localization.length;
  if (semantic.length > FORMAT.maxSemanticJsonBytes) fail(`semantic JSON exceeds ${FORMAT.maxSemanticJsonBytes} byte budget`);
  if (localization.length > FORMAT.maxLocalizationBytes) fail(`localization JSON exceeds ${FORMAT.maxLocalizationBytes} byte budget`);
  if (payloadBytes > FORMAT.maxPayloadBytes) fail(`payload exceeds ${FORMAT.maxPayloadBytes} byte budget`);
  const bytes = new Uint8Array(FORMAT.headerBytes + payloadBytes);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  bytes.set(encoder.encode(FORMAT.magic), FORMAT.layout.magic);
  view.setUint16(FORMAT.layout.version, FORMAT.version, true);
  view.setUint16(FORMAT.layout.headerBytes, FORMAT.headerBytes, true);
  view.setUint32(FORMAT.layout.flags, FORMAT.flags, true);
  view.setUint32(FORMAT.layout.semanticBytes, semantic.length, true);
  view.setUint32(FORMAT.layout.localizationBytes, localization.length, true);
  view.setUint32(FORMAT.layout.payloadBytes, payloadBytes, true);
  FORMAT.counts.forEach((name, index) => view.setUint16(FORMAT.layout.counts + index * 2, countValue(codex, name), true));
  bytes.set(sha256(semantic), FORMAT.layout.semanticDigest);
  bytes.set(sha256(localization), FORMAT.layout.localizationDigest);
  bytes.set(semantic, FORMAT.headerBytes);
  bytes.set(localization, FORMAT.headerBytes + semantic.length);
  bytes.set(sha256(bytes.subarray(FORMAT.headerBytes)), FORMAT.layout.payloadDigest);
  return bytes;
}

function verifyHeader(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < FORMAT.headerBytes) fail('transport is truncated before fixed header');
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (decoder.decode(bytes.subarray(0, 8)) !== FORMAT.magic) fail('wrong magic');
  if (view.getUint16(FORMAT.layout.version, true) !== FORMAT.version) fail('wrong format version');
  if (view.getUint16(FORMAT.layout.headerBytes, true) !== FORMAT.headerBytes) fail('wrong fixed header size');
  if (view.getUint32(FORMAT.layout.flags, true) !== FORMAT.flags) fail('non-zero flags or runtime authority claim');
  if (bytes[FORMAT.layout.reserved] !== 0 || bytes[FORMAT.layout.reserved + 1] !== 0) fail('reserved header bytes must be zero');
  const semanticBytes = view.getUint32(FORMAT.layout.semanticBytes, true);
  const localizationBytes = view.getUint32(FORMAT.layout.localizationBytes, true);
  const payloadBytes = view.getUint32(FORMAT.layout.payloadBytes, true);
  if (semanticBytes > FORMAT.maxSemanticJsonBytes || localizationBytes > FORMAT.maxLocalizationBytes || payloadBytes > FORMAT.maxPayloadBytes) fail('declared byte budget exceeded');
  if (payloadBytes !== semanticBytes + localizationBytes) fail('payload segment lengths do not add up');
  if (bytes.length !== FORMAT.headerBytes + payloadBytes) fail('transport has truncation or trailing bytes');
  return { view, semanticBytes, localizationBytes, payloadBytes };
}

/** Decode only after validating every byte, digest, count, canonical order, and authoring admission invariant. */
export function decodeTransport(bytes, schema) {
  const { view, semanticBytes, localizationBytes } = verifyHeader(bytes);
  const payload = bytes.subarray(FORMAT.headerBytes);
  const semantic = payload.subarray(0, semanticBytes);
  const localization = payload.subarray(semanticBytes, semanticBytes + localizationBytes);
  if (!equalDigest(sha256(semantic), bytes.subarray(FORMAT.layout.semanticDigest, FORMAT.layout.semanticDigest + 32))) fail('semantic JSON digest mismatch');
  if (!equalDigest(sha256(localization), bytes.subarray(FORMAT.layout.localizationDigest, FORMAT.layout.localizationDigest + 32))) fail('localization digest mismatch');
  if (!equalDigest(sha256(payload), bytes.subarray(FORMAT.layout.payloadDigest, FORMAT.layout.payloadDigest + 32))) fail('payload digest mismatch');
  let semanticText;
  try { semanticText = decoder.decode(semantic); } catch { fail('semantic payload is not valid UTF-8'); }
  const codex = parseUniqueJson(semanticText, 'semantic payload');
  if (canonicalSemanticJson(codex) !== semanticText) fail('semantic payload is not canonical sorted JSON');
  if (localizationBytes !== 0) fail('V1 transport does not admit localization payloads');
  validateAdmission(codex, schema);
  FORMAT.counts.forEach((name, index) => {
    if (view.getUint16(FORMAT.layout.counts + index * 2, true) !== countValue(codex, name)) fail(`count mismatch for ${name}`);
  });
  return codex;
}

export function cookPaths(codexPath = defaultCodexPath, schemaPath = defaultSchemaPath) {
  return cookCodex(readStrictJson(codexPath), readStrictJson(schemaPath));
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const bytes = cookPaths(process.argv[2] ?? defaultCodexPath, process.argv[3] ?? defaultSchemaPath);
  const digest = sha256(bytes).toString('hex');
  process.stdout.write(`roster-codex-v1 cooked ${bytes.length} bytes sha256=${digest} (authoring-only; no artifact written)\n`);
}
