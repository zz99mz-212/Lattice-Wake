#!/usr/bin/env node
// Diagnostic Linux package staging.  This deliberately accepts pre-built,
// pre-cooked inputs only: it is not a build, publish, content-cooker, or
// dependency-resolution tool.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

const MAX_FILE_BYTES = 512 * 1024 * 1024;
const MAX_FILE_COUNT = 4096;
const MAX_METADATA_BYTES = 128 * 1024;
const MAX_CLEAN_EXPORT_OUTPUT_BYTES = 4 * 1024 * 1024;
const INPUT_SCHEMA = 'latticewake/package-input/v1';
const SDL_SCHEMA = 'latticewake/sdl-runtime-declaration/v1';
const CONFIG_SCHEMA = 'latticewake/game-default-config/v1';
const ARTIFACT_PINS_SCHEMA = 'latticewake/package-artifact-pins/v1';
const CONTENT_IDENTITY_SCHEMA = 'latticewake/d4-content-package-identity/v1';
const RUNTIME_RECEIPT_SCHEMA = 'latticewake/runtime-content-receipt-profile/v1';
const CLEAN_EXPORT_OUTPUT_SCHEMA = 'latticewake/clean-export-validation-output/v1';
const CLEAN_EXPORT_MANIFEST_SCHEMA = 'latticewake/clean-export-candidate-plan/v1';
const CLEAN_EXPORT_RECEIPT_SCHEMA = 'latticewake/clean-export-validation-receipt/v1';
const RECEIPT_FIELDS = new Set(['schema', 'recipe', 'source_schema', 'catalog_id',
  'content_generation', 'parent', 'source_files', 'source_canonical_json_sha256',
  'localization', 'origins', 'semantic_predicates', 'semantic_predicates_sha256',
  'performance_caps', 'performance_caps_sha256', 'counts', 'cooked', 'object']);
const OWN_FIELDS = new Set(['schema', 'managed_publish_dir', 'native_library',
  'content_publication_dir', 'sdl_runtime_declaration', 'provenance_ledger',
  'licenses_dir', 'default_config', 'artifact_pins', 'content_identity',
  'clean_export_validation_output', 'clean_export_validation_output_sha256', 'spirv']);
const CLEAN_EXPORT_OUTPUT_FIELDS = new Set(['schema', 'manifest', 'receipt']);
const CLEAN_EXPORT_MANIFEST_FIELDS = new Set(['schema', 'requirements', 'candidate_file_count', 'candidate_bytes', 'resource_caps', 'files']);
const CLEAN_EXPORT_CAP_FIELDS = new Set(['max_files', 'max_file_bytes', 'max_total_bytes']);
const CLEAN_EXPORT_FILE_FIELDS = new Set(['origin_id', 'destination_path', 'source_digest', 'admission_class', 'authorship_class', 'bytes', 'required_notices']);
const CLEAN_EXPORT_RECEIPT_FIELDS = new Set(['schema', 'requirements', 'decision', 'schema_sha256', 'complete_manifest_sha256', 'validator_source_sha256', 'forbidden_identity_policy_sha256', 'deny_hash_set_sha256', 'output_plan_sha256']);
const ADMITTED_CLEAN_EXPORT_CLASSES = new Set(['independent-owner-authored', 'assigned-contribution', 'procedurally-generated-admitted', 'counsel-approved-compatible-dependency']);
export const PRIVATE_MARKETING_DRAFT_ROOT = 'docs/marketing/private-drafts';
export const PRIVATE_MARKETING_DENIED_PNGS = Object.freeze([
  {path: 'assets/latticewake-consequence-concord-concept-v1.png', sha256: '58ce53f06536b661a1e362275a77b312308c269264a02e8a8fd791fcd6aa1899'},
  {path: 'assets/latticewake-counterfold-judge-encounter-concept-v1.png', sha256: 'cae3bced5b79705b5145a5fc0e8cba811ad360b38f7bb10fb043c718c91c494a'},
  {path: 'assets/latticewake-d6-mobius-threshold-concept-v1.png', sha256: 'd53542fd90c18dffce165782a09ff5f319f115fcc1fe2933aa58f08ea468ad95'},
  {path: 'assets/latticewake-funding-hero-v2.png', sha256: '5f1e33ea5f0899a29a792c4b28714af37d6ce6e2b6a724fc27499dc2acb898c8'},
  {path: 'assets/latticewake-key-art-concept-v1.png', sha256: 'f3c784c4ba3301bd936c0aff344cd4569a3cbce3c74950083058d87a70638e71'},
  {path: 'assets/latticewake-kindly-null-concept-v1.png', sha256: '75560b6c5a7564a32a211189d73a03a265a79ef1b63a6e91e9cb192ba80bb576'},
  {path: 'assets/latticewake-mixedseven-moral-counterplay-concept-v1.png', sha256: '5725026587794207e47a0db6f85c2c7b6bec10e40420be72b496d360fddc08ef'},
  {path: 'assets/latticewake-mobius-wave-universe-concept-v1.png', sha256: '64de268b6111339abcfa5ee0cd33528eec4355345cb71d07c46eca5b1c19001a'},
  {path: 'assets/latticewake-roster-concept-v1.png', sha256: '0d5a25e46bb82645af6c92be92d5b24d8ee76b726c1122adbafb6fd4dd5fbef2'},
  {path: 'assets/latticewake-roster-lineup-v2.png', sha256: 'ebbb1489d00cdc3b02d8db45d089b406d3e5a860b1248f3e9639c75c321a2a3b'},
  {path: 'assets/latticewake-twelvefold-courier-concept-v1.png', sha256: '1ad03fef7fa95e059aac617ece8fc9d7b880296a728dfe2f4f084714bd003e6e'},
  {path: 'assets/latticewake-twelvefold-meridian-concept-v1.png', sha256: '24bb8a1a11d627ec6a061c4b9d5c0b6618b326cdb562a6f148df503bdc0fc65f'},
  {path: 'assets/latticewake-universe-wave-transport-concept-v1.png', sha256: 'effbce122008f37387b16f9d461131c3df6d33c94585c826c38a0bdd81e5a5fe'}
]);
const PRIVATE_MARKETING_DENIED_HASHES = new Set(PRIVATE_MARKETING_DENIED_PNGS.map(item => item.sha256));

function requireThat(condition, message) { if (!condition) throw new Error(message); }
function sha256(bytes) { return crypto.createHash('sha256').update(bytes).digest('hex'); }
function canonical(value) {
  if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`;
  if (value && typeof value === 'object') return `{${Object.keys(value).sort().map(k => `${JSON.stringify(k)}:${canonical(value[k])}`).join(',')}}`;
  return JSON.stringify(value);
}
function privateDraftPath(file) {
  const parts = path.resolve(file).split(path.sep);
  for (let index = 0; index + 2 < parts.length; index += 1) {
    if (parts[index] === 'docs' && parts[index + 1] === 'marketing' && parts[index + 2] === 'private-drafts') return true;
  }
  return false;
}
export function privateMarketingExclusionReceipt() {
  const deniedPngSha256 = PRIVATE_MARKETING_DENIED_PNGS.map(item => item.sha256).sort();
  return {
    schema: 'latticewake/private-marketing-package-exclusion/v1',
    source_root: PRIVATE_MARKETING_DRAFT_ROOT,
    source_path_policy: 'reject-private-draft-path',
    denied_png_count: deniedPngSha256.length,
    denied_png_sha256: deniedPngSha256,
    denied_png_sha256_set_sha256: sha256(Buffer.from(canonical(deniedPngSha256))),
    status: 'enforced-at-stage-time-not-rights-or-publication-clearance'
  };
}
export function privateMarketingHashDenied(value) {
  return typeof value === 'string' && PRIVATE_MARKETING_DENIED_HASHES.has(value);
}
function rejectPrivateMarketingInput(file) {
  requireThat(!privateDraftPath(file), `private marketing draft path is forbidden from package input: ${file}`);
  const contentHash = sha256(fs.readFileSync(file));
  requireThat(!privateMarketingHashDenied(contentHash), `private marketing asset hash is forbidden from package input: ${file}`);
}
function safeJson(file, maximum = MAX_METADATA_BYTES) {
  regular(file, maximum);
  try { return JSON.parse(fs.readFileSync(file, 'utf8')); } catch { throw new Error(`${file} is not UTF-8 JSON`); }
}
function regular(file, maximum = MAX_FILE_BYTES) {
  const stat = fs.lstatSync(file, {throwIfNoEntry: false});
  requireThat(stat?.isFile() && !stat.isSymbolicLink(), `${file} must be a regular file, not a link`);
  requireThat(stat.nlink === 1, `${file} must have exactly one link`);
  requireThat(stat.size > 0 && stat.size <= maximum, `${file} has an invalid bounded size`);
  rejectPrivateMarketingInput(file);
  return stat;
}
function relativeSafe(relative) {
  return relative !== '' && !relative.startsWith('../') && !path.isAbsolute(relative) &&
    !relative.split(path.sep).some(part => part === 'bin' || part === 'obj' || part === 'source');
}
function listTree(root, {allow = () => true} = {}) {
  const absolute = path.resolve(root); const result = [];
  requireThat(fs.lstatSync(absolute, {throwIfNoEntry: false})?.isDirectory(), `${absolute} must be a directory`);
  function visit(directory) {
    for (const entry of fs.readdirSync(directory, {withFileTypes: true}).sort((a, b) => a.name.localeCompare(b.name))) {
      const walk = path.join(directory, entry.name); const relative = path.relative(absolute, walk);
      const stat = fs.lstatSync(walk);
      requireThat(!stat.isSymbolicLink(), `${walk} must not be a symlink`);
      requireThat(relativeSafe(relative), `${walk} contains a forbidden source/bin/obj path component`);
      if (stat.isDirectory()) { visit(walk); continue; }
      requireThat(stat.isFile(), `${walk} must be a regular file`);
      regular(walk); requireThat(allow(relative), `${walk} is not an allowed package input`);
      result.push({source: walk, relative, bytes: stat.size});
      requireThat(result.length <= MAX_FILE_COUNT, 'input exceeds the package file-count budget');
    }
  }
  visit(absolute);
  return result;
}
function copy(source, target, executable = false) {
  fs.mkdirSync(path.dirname(target), {recursive: true, mode: 0o755});
  const bytes = fs.readFileSync(source); fs.writeFileSync(target, bytes, {mode: executable ? 0o755 : 0o644, flag: 'wx'});
  fs.chmodSync(target, executable ? 0o755 : 0o644); fs.utimesSync(target, 0, 0); return bytes;
}
function validateInput(inputFile) {
  const input = safeJson(inputFile);
  requireThat(input && typeof input === 'object' && !Array.isArray(input), 'package input root is invalid');
  requireThat(Object.keys(input).every(key => OWN_FIELDS.has(key)), 'package input has unknown fields');
  requireThat(input.schema === INPUT_SCHEMA, 'package input schema is unknown');
  for (const field of OWN_FIELDS) {
    if (field === 'schema' || field === 'spirv' || field === 'artifact_pins' || field === 'content_identity' || field === 'clean_export_validation_output_sha256') continue;
    requireThat(typeof input[field] === 'string' && input[field].length > 0, `package input ${field} is missing`);
  }
  requireThat(input.spirv === undefined || typeof input.spirv === 'string', 'package input spirv must be a path when supplied');
  requireThat(input.artifact_pins && typeof input.artifact_pins === 'object' && !Array.isArray(input.artifact_pins), 'package input artifact_pins is missing');
  requireThat(input.content_identity && typeof input.content_identity === 'object' && !Array.isArray(input.content_identity), 'package input content_identity is missing');
  digestPin(input.clean_export_validation_output_sha256, 'package input clean_export_validation_output_sha256');
  return input;
}

function digestPin(value, where) {
  requireThat(typeof value === 'string' && /^[a-f0-9]{64}$/u.test(value), `${where} must be a lowercase SHA-256`);
}
function validatePins(pins) {
  const fields = new Set(['schema', 'native_library_sha256', 'managed_entry_sha256', 'managed_publish_tree_sha256', 'content_receipt_sha256', 'provenance_ledger_sha256']);
  requireThat(Object.keys(pins).every(k => fields.has(k)) && [...fields].every(k => k in pins), 'artifact pins have missing or unknown fields');
  requireThat(pins.schema === ARTIFACT_PINS_SCHEMA, 'artifact pin schema is unknown');
  for (const field of [...fields].filter(k => k !== 'schema')) digestPin(pins[field], `artifact pin ${field}`);
  return pins;
}
function distinctStrings(value, where, {allowEmpty = false} = {}) {
  requireThat(Array.isArray(value) && (allowEmpty || value.length > 0) && value.every(item => typeof item === 'string' && item.length > 0) && new Set(value).size === value.length, `${where} must be a ${allowEmpty ? 'unique' : 'non-empty unique'} string array`);
}
function boundedPositiveInteger(value, where) { requireThat(Number.isSafeInteger(value) && value > 0, `${where} must be a positive safe integer`); }
export function validateCleanExportValidationOutput(file, expectedDigest) {
  regular(file, MAX_CLEAN_EXPORT_OUTPUT_BYTES);
  const bytes = fs.readFileSync(file); requireThat(sha256(bytes) === expectedDigest, 'clean-export validation output does not match its input SHA-256');
  let output;
  try { output = JSON.parse(bytes.toString('utf8')); } catch { throw new Error('clean-export validation output is not UTF-8 JSON'); }
  requireThat(output && typeof output === 'object' && !Array.isArray(output) && Object.keys(output).every(key => CLEAN_EXPORT_OUTPUT_FIELDS.has(key)) && [...CLEAN_EXPORT_OUTPUT_FIELDS].every(key => key in output) && output.schema === CLEAN_EXPORT_OUTPUT_SCHEMA, 'clean-export validation output has missing or unknown fields');
  const manifest = output.manifest;
  requireThat(manifest && typeof manifest === 'object' && !Array.isArray(manifest) && Object.keys(manifest).every(key => CLEAN_EXPORT_MANIFEST_FIELDS.has(key)) && [...CLEAN_EXPORT_MANIFEST_FIELDS].every(key => key in manifest) && manifest.schema === CLEAN_EXPORT_MANIFEST_SCHEMA, 'clean-export candidate manifest has missing or unknown fields');
  distinctStrings(manifest.requirements, 'clean-export candidate requirements');
  requireThat(manifest.requirements.includes('CR-001') && manifest.requirements.includes('CR-002'), 'clean-export candidate manifest lacks CR-001/CR-002 authority');
  requireThat(Number.isSafeInteger(manifest.candidate_file_count) && manifest.candidate_file_count >= 0 && Number.isSafeInteger(manifest.candidate_bytes) && manifest.candidate_bytes >= 0, 'clean-export candidate manifest counts are invalid');
  const caps = manifest.resource_caps;
  requireThat(caps && typeof caps === 'object' && !Array.isArray(caps) && Object.keys(caps).every(key => CLEAN_EXPORT_CAP_FIELDS.has(key)) && [...CLEAN_EXPORT_CAP_FIELDS].every(key => key in caps), 'clean-export candidate resource caps have missing or unknown fields');
  for (const field of CLEAN_EXPORT_CAP_FIELDS) boundedPositiveInteger(caps[field], `clean-export candidate resource cap ${field}`);
  requireThat(manifest.candidate_file_count <= caps.max_files && manifest.candidate_bytes <= caps.max_total_bytes, 'clean-export candidate manifest exceeds its resource caps');
  requireThat(Array.isArray(manifest.files) && manifest.files.length > 0 && manifest.files.length === manifest.candidate_file_count, 'clean-export candidate manifest file count is invalid');
  const origins = new Set(); const destinations = new Set(); let totalBytes = 0;
  for (const [index, item] of manifest.files.entries()) {
    requireThat(item && typeof item === 'object' && !Array.isArray(item) && Object.keys(item).every(key => CLEAN_EXPORT_FILE_FIELDS.has(key)) && [...CLEAN_EXPORT_FILE_FIELDS].every(key => key in item), `clean-export candidate file ${index} has missing or unknown fields`);
    requireThat(typeof item.origin_id === 'string' && item.origin_id.length > 0 && !origins.has(item.origin_id), `clean-export candidate file ${index} origin is invalid or duplicated`);
    requireThat(typeof item.destination_path === 'string' && relativeSafe(item.destination_path) && !destinations.has(item.destination_path), `clean-export candidate file ${index} destination is invalid or duplicated`);
    digestPin(item.source_digest, `clean-export candidate file ${index} source_digest`);
    requireThat(ADMITTED_CLEAN_EXPORT_CLASSES.has(item.admission_class), `clean-export candidate file ${index} is not admitted`);
    requireThat(typeof item.authorship_class === 'string' && item.authorship_class.length > 0, `clean-export candidate file ${index} authorship class is invalid`);
    boundedPositiveInteger(item.bytes, `clean-export candidate file ${index} bytes`); requireThat(item.bytes <= caps.max_file_bytes, `clean-export candidate file ${index} exceeds its resource cap`);
    distinctStrings(item.required_notices, `clean-export candidate file ${index} required_notices`, {allowEmpty: true});
    origins.add(item.origin_id); destinations.add(item.destination_path); totalBytes += item.bytes;
  }
  requireThat(totalBytes === manifest.candidate_bytes, 'clean-export candidate manifest byte count is invalid');
  const receipt = output.receipt;
  requireThat(receipt && typeof receipt === 'object' && !Array.isArray(receipt) && Object.keys(receipt).every(key => CLEAN_EXPORT_RECEIPT_FIELDS.has(key)) && [...CLEAN_EXPORT_RECEIPT_FIELDS].every(key => key in receipt) && receipt.schema === CLEAN_EXPORT_RECEIPT_SCHEMA, 'clean-export validation receipt has missing or unknown fields');
  distinctStrings(receipt.requirements, 'clean-export validation receipt requirements');
  requireThat(canonical(receipt.requirements) === canonical(manifest.requirements), 'clean-export validation receipt requirements do not bind the candidate manifest');
  // The source-owned v1 receipt uses "validated". Admission is semantic here:
  // every candidate member above must use an admitted class, not merely a pinned ledger.
  requireThat(receipt.decision === 'validated', 'clean-export validation receipt is not a validated admitted-manifest decision');
  for (const field of [...CLEAN_EXPORT_RECEIPT_FIELDS].filter(key => key.endsWith('_sha256'))) digestPin(receipt[field], `clean-export validation receipt ${field}`);
  requireThat(receipt.output_plan_sha256 === sha256(Buffer.from(canonical(manifest))), 'clean-export validation receipt does not bind its candidate manifest');
  return {sha256: expectedDigest, output_plan_sha256: receipt.output_plan_sha256, requirements: receipt.requirements, decision: receipt.decision, admitted_file_count: manifest.files.length};
}
function treePin(root) {
  return sha256(Buffer.from(canonical(listTree(root).map(item => ({path: item.relative.split(path.sep).join('/'), bytes: item.bytes, sha256: sha256(fs.readFileSync(item.source))})))));
}
function validateContentIdentity(identity) {
  const fields = new Set(['schema', 'catalog_id', 'content_generation', 'source_canonical_json_sha256', 'authored_array_entries', 'catalog_identity_entries', 'runtime_receipt']);
  requireThat(Object.keys(identity).every(k => fields.has(k)) &&
    [...fields].filter(k => k !== 'runtime_receipt').every(k => k in identity),
  'content identity has missing or unknown fields');
  requireThat(identity.schema === CONTENT_IDENTITY_SCHEMA && identity.catalog_id === 'catalog.slice-d4.1' &&
    identity.content_generation === 1 && identity.authored_array_entries === 66 && identity.catalog_identity_entries === 67,
  'content identity is not the reviewed D4 slice');
  digestPin(identity.source_canonical_json_sha256, 'content identity source_canonical_json_sha256');
  if (identity.runtime_receipt === undefined) return {...identity, receipt_profile: 'cooker-full-v1'};
  const runtime = identity.runtime_receipt;
  const runtimeFields = new Set(['schema', 'cooked_sha256', 'cooked_fnv1a64', 'cooked_bytes']);
  requireThat(runtime && typeof runtime === 'object' && !Array.isArray(runtime) &&
    Object.keys(runtime).every(k => runtimeFields.has(k)) && [...runtimeFields].every(k => k in runtime),
  'runtime receipt identity has missing or unknown fields');
  requireThat(runtime.schema === RUNTIME_RECEIPT_SCHEMA, 'runtime receipt identity schema is unknown');
  digestPin(runtime.cooked_sha256, 'runtime receipt cooked SHA-256');
  requireThat(typeof runtime.cooked_fnv1a64 === 'string' && /^[a-f0-9]{16}$/u.test(runtime.cooked_fnv1a64) &&
    Number.isSafeInteger(runtime.cooked_bytes) && runtime.cooked_bytes > 0 && runtime.cooked_bytes <= MAX_FILE_BYTES,
  'runtime receipt cooked identity is invalid');
  return {...identity, receipt_profile: 'runtime-minimal-v1'};
}
function validateSdl(file) {
  const declaration = safeJson(file);
  requireThat(Object.keys(declaration).every(k => ['schema', 'runtime', 'policy', 'required_sonames'].includes(k)), 'SDL declaration has unknown fields');
  requireThat(declaration.schema === SDL_SCHEMA && declaration.runtime === 'SDL2' && declaration.policy === 'system-provided', 'SDL declaration is unsupported');
  requireThat(Array.isArray(declaration.required_sonames) && declaration.required_sonames.length > 0 && declaration.required_sonames.length <= 8 && declaration.required_sonames.every(v => typeof v === 'string' && /^libSDL2-2\.0\.so(?:\.\d+)*$/u.test(v)), 'SDL declaration sonames are invalid');
  return declaration;
}
function validateConfig(file) {
  const config = safeJson(file);
  const fields = new Set(['schema', 'target_tick_hz', 'preferred_renderer', 'cpu_fallback', 'telemetry']);
  requireThat(Object.keys(config).every(k => fields.has(k)), 'default config has unknown fields');
  requireThat(config.schema === CONFIG_SCHEMA && config.target_tick_hz === 60 && config.preferred_renderer === 'auto' && config.cpu_fallback === true && config.telemetry === false, 'default config violates diagnostic CPU/offline policy');
  return config;
}
function stageContent(root, target, hashes, identity, pins) {
  const receiptPath = path.join(root, 'catalog.receipt.json'); const receipt = safeJson(receiptPath);
  const minimalFields = new Set(['schema', 'content_generation', 'cooked', 'object']);
  const fullReceipt = identity.receipt_profile === 'cooker-full-v1';
  requireThat(Object.keys(receipt).every(k => (fullReceipt ? RECEIPT_FIELDS : minimalFields).has(k)) &&
    [...minimalFields].every(k => k in receipt) && (!fullReceipt || [...RECEIPT_FIELDS].every(k => k in receipt)),
  'content receipt has missing or unknown fields');
  requireThat(receipt.schema === 'latticewake/content-cooker-receipt/v1' && Number.isSafeInteger(receipt.content_generation) && receipt.content_generation > 0, 'content receipt is invalid');
  if (fullReceipt) {
    requireThat(receipt.source_schema === 'latticewake/content-catalog/v1' && typeof receipt.catalog_id === 'string' && receipt.catalog_id.length > 0, 'content source identity is invalid');
    requireThat(receipt.counts && receipt.counts.entries === 67 && Number.isSafeInteger(receipt.counts.references) && Number.isSafeInteger(receipt.counts.localization_references) && Number.isSafeInteger(receipt.counts.performance_caps), 'content receipt is not the 67-entry diagnostic slice');
  }
  requireThat(typeof receipt.object === 'string' && /^objects\/[a-f0-9]{64}\.ltc$/u.test(receipt.object), 'content object path is invalid');
  requireThat(receipt.cooked?.format === 'LTC1' && (!fullReceipt || receipt.cooked.byte_order === 'little-endian') &&
    Number.isSafeInteger(receipt.cooked.bytes) && receipt.cooked.bytes > 0 && receipt.cooked.bytes <= MAX_FILE_BYTES &&
    typeof receipt.cooked.sha256 === 'string' && /^[a-f0-9]{64}$/u.test(receipt.cooked.sha256) &&
    /^[a-f0-9]{16}$/u.test(receipt.cooked.fnv1a64), 'content digest is invalid');
  requireThat(receipt.object === `objects/${receipt.cooked.sha256}.ltc`, 'content address does not bind digest');
  if (fullReceipt) {
    requireThat(receipt.catalog_id === identity.catalog_id && receipt.content_generation === identity.content_generation &&
      receipt.source_canonical_json_sha256 === identity.source_canonical_json_sha256 && receipt.counts.entries === identity.catalog_identity_entries,
    'content receipt does not match the pinned D4 authoring identity');
  } else {
    const runtime = identity.runtime_receipt;
    requireThat(receipt.content_generation === identity.content_generation && receipt.cooked.sha256 === runtime.cooked_sha256 &&
      receipt.cooked.fnv1a64 === runtime.cooked_fnv1a64 && receipt.cooked.bytes === runtime.cooked_bytes,
    'minimal runtime receipt does not match its external pinned D4 identity');
  }
  requireThat(sha256(fs.readFileSync(receiptPath)) === pins.content_receipt_sha256, 'content receipt does not match its artifact pin');
  const members = listTree(root, {allow: relative => relative === 'catalog.receipt.json' || relative === receipt.object});
  requireThat(members.length === 2, 'content publication must contain exactly receipt and addressed object');
  const object = path.join(root, receipt.object); regular(object);
  const objectBytes = fs.readFileSync(object);
  requireThat(objectBytes.length === receipt.cooked.bytes && sha256(objectBytes) === receipt.cooked.sha256, 'content object does not match receipt');
  for (const member of members) addCopy(member.source, path.join(target, member.relative), hashes);
  return {generation: receipt.content_generation, entries: 67, object: receipt.object, sha256: receipt.cooked.sha256,
    authored_array_entries: identity.authored_array_entries, source_canonical_json_sha256: identity.source_canonical_json_sha256,
    receipt_profile: identity.receipt_profile,
    ...(identity.runtime_receipt === undefined ? {} : {runtime_receipt: identity.runtime_receipt})};
}
function addCopy(source, target, hashes, executable = false) { const bytes = copy(source, target, executable); hashes.push({path: path.relative(hashes.root, target).split(path.sep).join('/'), bytes: bytes.length, sha256: sha256(bytes)}); }
function stageTree(source, target, hashes, executable = () => false) { for (const item of listTree(source)) addCopy(item.source, path.join(target, item.relative), hashes, executable(item.relative)); }
function stageLicenses(source, target, hashes) {
  const stat = fs.lstatSync(source, {throwIfNoEntry: false});
  if (stat?.isDirectory()) {
    const members = listTree(source);
    requireThat(members.length > 0, 'licenses directory must contain at least one attribution file');
    for (const member of members) addCopy(member.source, path.join(target, member.relative), hashes);
    return members.map(member => member.relative.split(path.sep).join('/')).sort();
  }
  regular(source, MAX_METADATA_BYTES);
  const leaf = path.basename(source);
  requireThat(leaf.length > 0 && leaf !== '.' && leaf !== '..', 'license file has an invalid name');
  addCopy(source, path.join(target, leaf), hashes);
  return [leaf];
}

export function stageDiagnosticLinuxPackage(inputFile, outputDirectory) {
  const input = validateInput(inputFile); const output = path.resolve(outputDirectory);
  requireThat(path.dirname(output) !== output && !fs.existsSync(output), 'output must be a new non-root directory');
  const managed = path.resolve(input.managed_publish_dir); const native = path.resolve(input.native_library);
  const content = path.resolve(input.content_publication_dir); const licenses = path.resolve(input.licenses_dir);
  const pins = validatePins(input.artifact_pins); const contentIdentity = validateContentIdentity(input.content_identity);
  const cleanExportValidation = validateCleanExportValidationOutput(path.resolve(input.clean_export_validation_output), input.clean_export_validation_output_sha256);
  requireThat(path.basename(native) === 'libarena_simulation.so', 'native library must be libarena_simulation.so'); regular(native);
  requireThat(sha256(fs.readFileSync(native)) === pins.native_library_sha256, 'native library does not match its artifact pin');
  const sdl = validateSdl(path.resolve(input.sdl_runtime_declaration)); validateConfig(path.resolve(input.default_config));
  const provenance = path.resolve(input.provenance_ledger); regular(provenance);
  requireThat(sha256(fs.readFileSync(provenance)) === pins.provenance_ledger_sha256, 'provenance ledger does not match its artifact pin');
  const managedEntry = path.join(managed, 'Latticewake.Game.dll'); regular(managedEntry);
  requireThat(sha256(fs.readFileSync(managedEntry)) === pins.managed_entry_sha256, 'managed entry does not match its artifact pin');
  const managedMembers = listTree(managed);
  requireThat(treePin(managed) === pins.managed_publish_tree_sha256, 'managed publish tree does not match its artifact pin');
  requireThat(!managedMembers.some(item => /(?:^|\/)lib(?:SDL|vulkan|arena_).*\.so(?:\.\d+)*$/u.test(item.relative)),
    'managed publish contains an undeclared native shared library');
  const temporary = `${output}.staging-${process.pid}-${crypto.randomUUID()}`; const hashes = []; hashes.root = temporary;
  try {
    stageTree(managed, path.join(temporary, 'game'), hashes, relative => relative === 'Latticewake.Game');
    addCopy(native, path.join(temporary, 'native', 'libarena_simulation.so'), hashes);
    const receipt = stageContent(content, path.join(temporary, 'content'), hashes, contentIdentity, pins);
    addCopy(path.resolve(input.sdl_runtime_declaration), path.join(temporary, 'runtime', 'sdl2.declaration.json'), hashes);
    addCopy(path.resolve(input.default_config), path.join(temporary, 'config', 'default.json'), hashes);
    addCopy(provenance, path.join(temporary, 'provenance', 'ledger.json'), hashes);
    const licenseMembers = stageLicenses(licenses, path.join(temporary, 'licenses'), hashes);
    let spirv = {included: false, cpu_fallback: true};
    if (input.spirv !== undefined) { regular(path.resolve(input.spirv)); addCopy(path.resolve(input.spirv), path.join(temporary, 'renderer', path.basename(input.spirv)), hashes); spirv = {included: true, cpu_fallback: true, path: `renderer/${path.basename(input.spirv)}`}; }
    addCopy(path.resolve(input.clean_export_validation_output), path.join(temporary, 'provenance', 'clean-export-validation-output.json'), hashes);
    const diagnosticRuntimeArtifacts = hashes.map(item => ({path: item.path, sha256: item.sha256, classification: 'diagnostic-runtime-artifact-not-clean-export-source'}));
    const manifest = {schema: 'latticewake/diagnostic-linux-package/v1', package_kind: 'diagnostic-candidate-only', platform: 'linux',
      source_date_epoch: 0, content: receipt, sdl_runtime: sdl,
      private_marketing_exclusion: privateMarketingExclusionReceipt(),
      renderer: {...spirv, selection: 'cpu-fallback-required', named_device_placement: {device: 'AMD Radeon RX 6600', status: 'not-package-qualified', reason: 'no package-specific device parity or total-path placement receipt'}},
      launch: {mode: 'framework-dependent-dotnet-8', entrypoint: 'game/Latticewake.Game.dll', arguments: ['--headless', 'd4-smoke'], native_library: 'native/libarena_simulation.so', offline: true, telemetry: false},
      attribution: {provenance_ledger: 'provenance/ledger.json', license_files: licenseMembers.map(item => `licenses/${item}`).sort(), status: 'included-not-legally-cleared'},
      clean_export_validation: {status: 'semantic-admitted-manifest-diagnostic-only-not-legal-clearance', validation_output: 'provenance/clean-export-validation-output.json', validation_output_sha256: cleanExportValidation.sha256, candidate_plan_sha256: cleanExportValidation.output_plan_sha256, receipt: {schema: CLEAN_EXPORT_RECEIPT_SCHEMA, decision: cleanExportValidation.decision, requirements: cleanExportValidation.requirements}, admitted_file_count: cleanExportValidation.admitted_file_count, diagnostic_runtime_artifacts: diagnosticRuntimeArtifacts},
      artifact_pins: pins, rollback: {strategy: 'replace-directory-only-after-hash-verification', prior_package_mutated: false}, files: hashes.sort((a, b) => a.path.localeCompare(b.path))};
    const bytes = Buffer.from(`${canonical(manifest)}\n`); fs.writeFileSync(path.join(temporary, 'manifest.json'), bytes, {mode: 0o644, flag: 'wx'}); fs.chmodSync(path.join(temporary, 'manifest.json'), 0o644); fs.utimesSync(path.join(temporary, 'manifest.json'), 0, 0);
    fs.renameSync(temporary, output);
    return {schema: manifest.schema, file_count: manifest.files.length, content_generation: receipt.generation, content_entries: receipt.entries, package_kind: manifest.package_kind};
  } catch (error) { fs.rmSync(temporary, {recursive: true, force: true}); throw error; }
}

function args(argv) { if (argv.length !== 4 || argv[0] !== '--input' || argv[2] !== '--output-dir') throw new Error('usage: stage.mjs --input PACKAGE_INPUT.json --output-dir NEW_STAGE_DIR'); return {input: argv[1], output: argv[3]}; }
if (import.meta.url === new URL(process.argv[1], 'file:').href) { try { process.stdout.write(`${JSON.stringify(stageDiagnosticLinuxPackage(args(process.argv.slice(2)).input, args(process.argv.slice(2)).output))}\n`); } catch (error) { process.stderr.write(`diagnostic game staging failed: ${error instanceof Error ? error.message : String(error)}\n`); process.exitCode = 1; } }
