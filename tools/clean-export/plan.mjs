#!/usr/bin/env node
// CR-001/CR-002 candidate validation. This is not an exporter: no candidate
// byte is copied, regenerated, staged, published, or treated as legally clear.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {spawnSync} from 'node:child_process';

export const LEDGER_SCHEMA = 'latticewake/clean-export-ledger/v1';
export const LEDGER_SCHEMA_V1 = LEDGER_SCHEMA;
export const LEDGER_SCHEMA_V2 = 'latticewake/clean-export-ledger/v2';
export const OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS = Object.freeze([
  'native', 'src/gui/Latticewake.Game', 'data', 'schemas', 'tools', 'tests', 'docs/architecture', 'shaders'
]);
// These roots are repository material, but never clean-export source
// candidates. Evidence has a separate execution/release review lane; private
// marketing drafts must never be treated as product source merely because they
// are present in the mixed worksite.
export const OWNER_DECLARED_NON_CANDIDATE_ROOTS = Object.freeze([
  'evidence', 'docs/marketing/private-drafts'
]);
// One shared exclusion vocabulary is consumed by both inventory and planning.
// Build/cache directories and generated binary products are neither source
// candidates nor a way to satisfy a ledger record.
export const EXCLUDED_CANDIDATE_DIRECTORY_NAMES = Object.freeze(new Set([
  'bin', 'obj', 'build', 'coverage', 'dist', 'out', '.git', 'node_modules'
]));
export const GENERATED_BINARY_EXTENSIONS =
  /\.(?:a|dll|dylib|exe|lib|o|obj|pdb|pyc|so|wasm)$/iu;
export function isExcludedCandidateDirectoryName(name) {
  const normalizedName = name.toLowerCase();
  return EXCLUDED_CANDIDATE_DIRECTORY_NAMES.has(normalizedName) ||
    /^build[-_.].*$/iu.test(name) ||
    /^cmake-build.*$/iu.test(name);
}
const MODULE_FILE = fileURLToPath(import.meta.url);
const LEDGER_SCHEMA_FILE = path.resolve(path.dirname(MODULE_FILE), '../../schemas/clean-export/clean-export-ledger-v1.schema.json');
const SHA256 = /^[a-f0-9]{64}$/u;
const ORIGIN_ID = /^lw-origin-[a-z0-9][a-z0-9-]{2,127}$/u;
const DATE = /^\d{4}-\d{2}-\d{2}$/u;
const MAX_FILES = 10_000;
const MAX_FILE_BYTES = 8 * 1024 * 1024;
const MAX_TOTAL_BYTES = 64 * 1024 * 1024;
const ADMISSION_CLASSES = new Set(['independent-owner-authored', 'assigned-contribution', 'procedurally-generated-admitted', 'non-shipped-system-dependency', 'counsel-approved-compatible-dependency', 'quarantined-reference', 'rejected']);
const ADMITTED_CLASSES = new Set(['independent-owner-authored', 'assigned-contribution', 'procedurally-generated-admitted', 'counsel-approved-compatible-dependency']);
const ARCHIVE_EXTENSIONS = /\.(?:7z|a|ar|bz2|cab|gz|jar|lz|rar|tar|tgz|txz|war|xz|zip|zst)$/iu;
const ARCHIVE_MAGIC = [Buffer.from('PK\x03\x04'), Buffer.from('7z\xbc\xaf\x27\x1c'), Buffer.from('Rar!\x1a\x07'), Buffer.from('\x1f\x8b'), Buffer.from('ustar')];
const CONFUSABLES = new Map(Object.entries({'\u0430': 'a', '\u0410': 'a', '\u0435': 'e', '\u0415': 'e', '\u043e': 'o', '\u041e': 'o', '\u0440': 'p', '\u0420': 'p', '\u0441': 'c', '\u0421': 'c', '\u0445': 'x', '\u0425': 'x', '\u0443': 'y', '\u0423': 'y', '\u03b1': 'a', '\u0391': 'a', '\u03b5': 'e', '\u0395': 'e', '\u03bf': 'o', '\u039f': 'o', '\u03c1': 'p', '\u03a1': 'p', '\u03c7': 'x', '\u03a7': 'x', '\u03c5': 'y', '\u03a5': 'y'}));

function fail(message) { throw new Error(message); }
function isObject(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }
export function canonical(value) { if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`; if (isObject(value)) return `{${Object.keys(value).sort().map(key => `${JSON.stringify(key)}:${canonical(value[key])}`).join(',')}}`; return JSON.stringify(value); }
export function digest(bytes) { return crypto.createHash('sha256').update(bytes).digest('hex'); }
function safeRelative(value) { return typeof value === 'string' && value.length > 0 && value.length <= 1024 && !path.posix.isAbsolute(value) && !value.includes('\\') && !value.includes('\0') && value.split('/').every(part => part && part !== '.' && part !== '..'); }
function normalized(value) { return value.normalize('NFKC').toLowerCase().replace(/[\u0430\u0410\u0435\u0415\u043e\u041e\u0440\u0420\u0441\u0421\u0445\u0425\u0443\u0423\u03b1\u0391\u03b5\u0395\u03bf\u039f\u03c1\u03a1\u03c7\u03a7\u03c5\u03a5]/gu, character => CONFUSABLES.get(character) ?? character); }
function containsForbidden(value, terms) { const haystack = normalized(value); return terms.find(term => haystack.includes(normalized(term))); }
function requireString(value, label) { if (typeof value !== 'string' || value.length === 0) fail(`${label} must be a non-empty string`); }
function requireKeys(value, allowed, label) { if (!isObject(value)) fail(`${label} must be an object`); for (const key of Object.keys(value)) if (!allowed.has(key)) fail(`${label} has unknown field ${key}`); }
function requireDigest(value, label) { if (!SHA256.test(value)) fail(`${label} must be lowercase SHA-256`); }
function admitted(record) { return ADMITTED_CLASSES.has(record.admission_class) && record.disposition === 'admit-to-candidate' && record.review.decision === 'admitted'; }
function insideRoot(relative, root) { return relative === root || relative.startsWith(`${root}/`); }
function rootsOverlap(left, right) { return insideRoot(left, right) || insideRoot(right, left); }
export function candidateExclusionReason(relative, stat) {
  if (relative.split('/').some(part =>
    isExcludedCandidateDirectoryName(part))) {
    return 'build-or-generated-directory';
  }
  if (stat?.isFile() && GENERATED_BINARY_EXTENSIONS.test(relative)) {
    return 'generated-binary';
  }
  return undefined;
}

function validateGenerated(record, label) {
  requireKeys(record.generator, new Set(['source_origin_id', 'source_digest', 'training_and_reference_inputs', 'prompt_or_conditioning', 'seed_or_nondeterminism', 'tool_versions', 'reproduction', 'similarity_rejection', 'human_promotion']), `${label}.generator`);
  if (!ORIGIN_ID.test(record.generator.source_origin_id)) fail(`${label}.generator.source_origin_id is invalid`);
  requireDigest(record.generator.source_digest, `${label}.generator.source_digest`);
  if (!Array.isArray(record.generator.training_and_reference_inputs) || record.generator.training_and_reference_inputs.length === 0) fail(`${label}.generator needs admitted training/reference provenance`);
  for (const [index, input] of record.generator.training_and_reference_inputs.entries()) {
    requireKeys(input, new Set(['input_id', 'digest', 'rights_basis', 'disposition']), `${label}.generator.training_and_reference_inputs[${index}]`);
    requireString(input.input_id, `${label}.generator input_id`); requireDigest(input.digest, `${label}.generator input digest`); requireString(input.rights_basis, `${label}.generator input rights_basis`);
    if (input.disposition !== 'admitted') fail(`${label}.generator has unadmitted training/reference input`);
  }
  for (const key of ['prompt_or_conditioning', 'seed_or_nondeterminism', 'reproduction', 'similarity_rejection']) requireString(record.generator[key], `${label}.generator.${key}`);
  if (!Array.isArray(record.generator.tool_versions) || record.generator.tool_versions.length === 0 || !record.generator.tool_versions.every(value => typeof value === 'string' && value.length > 0)) fail(`${label}.generator.tool_versions is incomplete`);
  requireKeys(record.generator.human_promotion, new Set(['reviewer', 'modified_or_approved', 'reviewed_at']), `${label}.generator.human_promotion`);
  if (!record.generator.human_promotion.reviewer || !['human-modified', 'human-approved'].includes(record.generator.human_promotion.modified_or_approved) || !DATE.test(record.generator.human_promotion.reviewed_at)) fail(`${label}.generator lacks human promotion`);
}

function validateDependencyClosure(record, label) {
  if (!isObject(record.dependency_closure)) fail(`${label}.dependency_closure is required for v2 admission`);
  requireKeys(record.dependency_closure, new Set(['entries', 'digest']), `${label}.dependency_closure`);
  const {entries} = record.dependency_closure;
  if (!Array.isArray(entries) || entries.length > 512) fail(`${label}.dependency_closure.entries is bounded array`);
  requireDigest(record.dependency_closure.digest, `${label}.dependency_closure.digest`);
  let previous = '';
  for (const [closureIndex, entry] of entries.entries()) {
    requireKeys(entry, new Set(['path', 'digest']), `${label}.dependency_closure.entries[${closureIndex}]`);
    if (!safeRelative(entry.path) || entry.path === record.source_path || entry.path <= previous) fail(`${label}.dependency_closure must be sorted, unique, and non-self`);
    requireDigest(entry.digest, `${label}.dependency_closure.entries[${closureIndex}].digest`); previous = entry.path;
  }
  if (digest(Buffer.from(canonical(entries))) !== record.dependency_closure.digest) fail(`${label}.dependency_closure digest mismatch`);
}

function validateRecord(record, index, forbidden, version) {
  const label = `records[${index}]`;
  requireKeys(record, new Set(['origin_id', 'source_path', 'destination_path', 'admission_class', 'authorship_class', 'disposition', 'source_digest', 'author', 'copyright_owner', 'rights_basis', 'creation_method', 'earliest_independent_source_evidence', 'license', 'generator', 'required_notices', 'dependency_closure', 'originality', 'consumer', 'review', 'removal_fallback']), label);
  for (const key of ['origin_id', 'source_path', 'destination_path', 'admission_class', 'authorship_class', 'disposition', 'source_digest', 'author', 'copyright_owner', 'rights_basis', 'creation_method', 'earliest_independent_source_evidence', 'consumer', 'removal_fallback']) requireString(record[key], `${label}.${key}`);
  if (!ORIGIN_ID.test(record.origin_id)) fail(`${label}.origin_id is not a stable origin ID`);
  if (!safeRelative(record.source_path) || !safeRelative(record.destination_path)) fail(`${label} has unsafe path`);
  if (!ADMISSION_CLASSES.has(record.admission_class)) fail(`${label}.admission_class is invalid`);
  if (!['owner-authored', 'assigned-human-contribution', 'third-party-dependency', 'generated-output', 'unknown-or-disputed'].includes(record.authorship_class)) fail(`${label}.authorship_class is invalid`);
  if (!['pending-human-review', 'admit-to-candidate', 'retain-private-quarantine', 'exclude-and-reimplement', 'exclude-not-shipped'].includes(record.disposition)) fail(`${label}.disposition is invalid`);
  requireDigest(record.source_digest, `${label}.source_digest`);
  const forbiddenField = ['origin_id', 'source_path', 'destination_path', 'author', 'copyright_owner', 'rights_basis', 'consumer', 'removal_fallback'].map(field => containsForbidden(record[field], forbidden)).find(Boolean);
  if (forbiddenField) fail(`${label} contains forbidden identity ${forbiddenField}`);
  requireKeys(record.license, new Set(['expression', 'decision', 'evidence_sha256']), `${label}.license`); requireString(record.license.expression, `${label}.license.expression`); requireDigest(record.license.evidence_sha256, `${label}.license.evidence_sha256`);
  if (!['owner-authored', 'assigned', 'compatible-approved', 'not-shipped', 'unresolved'].includes(record.license.decision)) fail(`${label}.license.decision is invalid`);
  requireKeys(record.originality, new Set(['sealed_spec_or_original_design', 'implementation_delta', 'similarity_review']), `${label}.originality`);
  for (const key of ['sealed_spec_or_original_design', 'implementation_delta', 'similarity_review']) requireString(record.originality[key], `${label}.originality.${key}`);
  requireKeys(record.review, new Set(['reviewer', 'reviewed_at', 'decision', 'reason']), `${label}.review`);
  if (!record.review.reviewer || !DATE.test(record.review.reviewed_at) || !['pending', 'admitted', 'quarantined', 'rejected'].includes(record.review.decision)) fail(`${label}.review is incomplete`);
  if (record.review.decision !== 'admitted' && !record.review.reason) fail(`${label}.review requires a rejection/quarantine reason`);
  const needsGenerator = record.creation_method === 'generated' || record.admission_class === 'procedurally-generated-admitted' || record.authorship_class === 'generated-output';
  if (needsGenerator) validateGenerated(record, label); else if (record.generator !== undefined) fail(`${label}.generator is only valid for generated material`);
  if (record.required_notices !== undefined && (!Array.isArray(record.required_notices) || !record.required_notices.every(safeRelative))) fail(`${label}.required_notices is invalid`);
  if (admitted(record)) {
    if (version === LEDGER_SCHEMA_V2) validateDependencyClosure(record, label);
    if (record.authorship_class === 'unknown-or-disputed' || record.license.decision === 'unresolved') fail(`${label} has unresolved authorship or rights`);
    if (record.admission_class === 'independent-owner-authored' && (record.authorship_class !== 'owner-authored' || record.license.decision !== 'owner-authored')) fail(`${label} owner-authored admission contradicts rights`);
    if (record.admission_class === 'assigned-contribution' && (record.authorship_class !== 'assigned-human-contribution' || record.license.decision !== 'assigned')) fail(`${label} assigned admission contradicts rights`);
    if (record.admission_class === 'counsel-approved-compatible-dependency' && (record.authorship_class !== 'third-party-dependency' || record.license.decision !== 'compatible-approved' || !record.required_notices?.length)) fail(`${label} dependency needs approval and required notice`);
    if (record.admission_class === 'procedurally-generated-admitted' && record.authorship_class !== 'generated-output') fail(`${label} generated admission contradicts authorship class`);
  } else if (record.review.decision === 'admitted') fail(`${label} admitted review contradicts disposition or class`);
  else if (record.dependency_closure !== undefined && version === LEDGER_SCHEMA_V1) fail(`${label}.dependency_closure is unavailable in v1`);
}

export function validateLedger(ledger) {
  requireKeys(ledger, new Set(['schema', 'requirements', 'candidate_policy', 'default_candidate_roots', 'owner_attestation', 'forbidden_identity_policy', 'legacy_denylist', 'records']), 'ledger');
  if (![LEDGER_SCHEMA, LEDGER_SCHEMA_V2].includes(ledger.schema)) fail('ledger schema is unsupported');
  if (!Array.isArray(ledger.requirements) || !ledger.requirements.includes('CR-001') || !ledger.requirements.includes('CR-002')) fail('ledger must bind CR-001 and CR-002');
  requireKeys(ledger.candidate_policy, new Set(['mode', 'require_git_tracked', 'allow_opaque_binary', 'allow_archives', 'max_files', 'max_file_bytes', 'max_total_bytes']), 'candidate_policy');
  const policy = ledger.candidate_policy;
  if (policy.mode !== 'allowlist-only' || policy.require_git_tracked !== true || policy.allow_opaque_binary !== false || policy.allow_archives !== false || !Number.isInteger(policy.max_files) || !Number.isInteger(policy.max_file_bytes) || !Number.isInteger(policy.max_total_bytes) || policy.max_files < 1 || policy.max_files > MAX_FILES || policy.max_file_bytes < 1 || policy.max_file_bytes > MAX_FILE_BYTES || policy.max_total_bytes < 1 || policy.max_total_bytes > MAX_TOTAL_BYTES) fail('candidate_policy exceeds fail-closed resource or identity bounds');
  if (!Array.isArray(ledger.default_candidate_roots) || ledger.default_candidate_roots.length === 0 || !ledger.default_candidate_roots.every(safeRelative) || new Set(ledger.default_candidate_roots).size !== ledger.default_candidate_roots.length) fail('default_candidate_roots must be unique safe paths');
  for (const root of OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS) if (!ledger.default_candidate_roots.includes(root)) fail(`owner-declared default candidate root is missing: ${root}`);
  for (const candidateRoot of ledger.default_candidate_roots) for (const excludedRoot of OWNER_DECLARED_NON_CANDIDATE_ROOTS) {
    if (rootsOverlap(candidateRoot, excludedRoot)) fail(`candidate root overlaps declared non-candidate root: ${candidateRoot}`);
  }
  requireKeys(ledger.owner_attestation, new Set(['authority', 'source_path', 'source_sha256', 'statement_sha256', 'status']), 'owner_attestation');
  if (ledger.owner_attestation.authority !== 'Goal.md C.2' || ledger.owner_attestation.source_path !== 'Goal.md' || ledger.owner_attestation.status !== 'owner-declared-pending-human-review') fail('owner_attestation does not bind the C.2 owner declaration');
  requireDigest(ledger.owner_attestation.source_sha256, 'owner_attestation.source_sha256'); requireDigest(ledger.owner_attestation.statement_sha256, 'owner_attestation.statement_sha256');
  requireKeys(ledger.forbidden_identity_policy, new Set(['policy_id', 'terms']), 'forbidden_identity_policy');
  requireString(ledger.forbidden_identity_policy.policy_id, 'forbidden_identity_policy.policy_id');
  if (!Array.isArray(ledger.forbidden_identity_policy.terms) || ledger.forbidden_identity_policy.terms.length === 0 || !ledger.forbidden_identity_policy.terms.every(term => typeof term === 'string' && term.length > 1 && term.length <= 128) || new Set(ledger.forbidden_identity_policy.terms).size !== ledger.forbidden_identity_policy.terms.length) fail('forbidden_identity_policy.terms is invalid');
  requireKeys(ledger.legacy_denylist, new Set(['paths', 'sha256']), 'legacy_denylist');
  if (!Array.isArray(ledger.legacy_denylist.paths) || !ledger.legacy_denylist.paths.every(safeRelative) || !Array.isArray(ledger.legacy_denylist.sha256) || !ledger.legacy_denylist.sha256.every(value => SHA256.test(value))) fail('legacy_denylist is invalid');
  if (!Array.isArray(ledger.records) || ledger.records.length === 0 || ledger.records.length > policy.max_files) fail('records must be a bounded non-empty array');
  const origins = new Set(); const sources = new Set(); const destinations = new Set();
  ledger.records.forEach((record, index) => {
    validateRecord(record, index, ledger.forbidden_identity_policy.terms, ledger.schema);
    if (admitted(record)) {
      const forbiddenPath = OWNER_DECLARED_NON_CANDIDATE_ROOTS.find(root => insideRoot(record.source_path, root) || insideRoot(record.destination_path, root));
      if (forbiddenPath) fail(`admitted record is within declared non-candidate root: ${record.source_path} -> ${record.destination_path}`);
    }
    for (const [value, seen, name] of [[record.origin_id, origins, 'origin_id'], [record.source_path, sources, 'source_path'], [record.destination_path, destinations, 'destination_path']]) { if (seen.has(value)) fail(`duplicate record ${name}: ${value}`); seen.add(value); }
  });
  return ledger;
}

function hasArchiveMagic(bytes) { return ARCHIVE_MAGIC.some(magic => magic.equals(Buffer.from('ustar')) ? bytes.subarray(257, 262).equals(magic) : bytes.subarray(0, magic.length).equals(magic)); }
function textBytes(bytes) { if (bytes.includes(0)) throw new Error('NUL byte'); return new TextDecoder('utf-8', {fatal: true}).decode(bytes); }
function gitTracked(root, relative) { const result = spawnSync('git', ['-C', root, 'ls-files', '--error-unmatch', '--', relative], {encoding: 'utf8', timeout: 5000, maxBuffer: 8192}); return result.status === 0; }
function walkCandidateRoot(root, relativeRoot, visitor) {
  const absolute = path.join(root, relativeRoot); const rootStat = fs.lstatSync(absolute, {throwIfNoEntry: false}); if (!rootStat) return;
  if (!rootStat.isDirectory() || rootStat.isSymbolicLink()) fail(`candidate root ${relativeRoot} is not a real directory`);
  const visit = relative => { const absolutePath = path.join(root, relative); const stat = fs.lstatSync(absolutePath); if (candidateExclusionReason(relative, stat)) return; if (stat.isSymbolicLink()) fail(`symlink rejected: ${relative}`); if (stat.isDirectory()) { for (const entry of fs.readdirSync(absolutePath, {withFileTypes: true}).sort((a, b) => a.name.localeCompare(b.name))) visit(`${relative}/${entry.name}`); return; } if (!stat.isFile() || stat.nlink !== 1) fail(`non-regular or hardlinked candidate rejected: ${relative}`); visitor(relative, absolutePath, stat); };
  visit(relativeRoot);
}
function assertOutputOutsideCandidates(sourceRoot, output, roots) { const relative = path.relative(sourceRoot, output).split(path.sep).join('/'); if (safeRelative(relative) && roots.some(root => insideRoot(relative, root))) fail('output must be outside candidate roots'); }
function writeAtomically(output, serialized) { const directory = path.dirname(output); fs.mkdirSync(directory, {recursive: true}); const temporary = path.join(directory, `.${path.basename(output)}.${process.pid}.${crypto.randomUUID()}.tmp`); try { fs.writeFileSync(temporary, serialized, {encoding: 'utf8', mode: 0o600, flag: 'wx'}); fs.renameSync(temporary, output); } finally { if (fs.existsSync(temporary)) fs.unlinkSync(temporary); } }

export function createExportCandidatePlan({sourceRoot, ledgerFile, outputFile}) {
  const root = path.resolve(sourceRoot); const ledgerPath = path.resolve(ledgerFile); const output = path.resolve(outputFile);
  const rootStat = fs.lstatSync(root, {throwIfNoEntry: false}); if (!rootStat?.isDirectory() || rootStat.isSymbolicLink()) fail('source-root must be a real directory');
  let ledger; try { ledger = JSON.parse(fs.readFileSync(ledgerPath, 'utf8')); } catch (error) { fail(`ledger is not valid UTF-8 JSON: ${error.message}`); }
  validateLedger(ledger); assertOutputOutsideCandidates(root, output, ledger.default_candidate_roots);
  const records = new Map(ledger.records.map(record => [record.source_path, record])); const observed = []; let totalBytes = 0;
  for (const candidateRoot of ledger.default_candidate_roots) walkCandidateRoot(root, candidateRoot, (relative, absolute, stat) => {
    if (observed.length >= ledger.candidate_policy.max_files) fail(`candidate file cap (${ledger.candidate_policy.max_files}) exceeded`);
    if (stat.size > ledger.candidate_policy.max_file_bytes) fail(`candidate file exceeds ${ledger.candidate_policy.max_file_bytes} bytes: ${relative}`);
    totalBytes += stat.size; if (totalBytes > ledger.candidate_policy.max_total_bytes) fail(`candidate byte cap (${ledger.candidate_policy.max_total_bytes}) exceeded`);
    if (!gitTracked(root, relative)) fail(`untracked candidate rejected: ${relative}`);
    const bytes = fs.readFileSync(absolute); if (ARCHIVE_EXTENSIONS.test(relative) || hasArchiveMagic(bytes)) fail(`archive rejected: ${relative}`);
    let content; try { content = textBytes(bytes); } catch { fail(`opaque binary rejected: ${relative}`); }
    const record = records.get(relative); if (!record) fail(`unledgered candidate rejected: ${relative}`);
    if (!admitted(record)) fail(`non-admitted candidate present: ${relative}`);
    if (ledger.schema === LEDGER_SCHEMA_V2) for (const dependency of record.dependency_closure.entries) {
      if (!ledger.default_candidate_roots.some(rootPath => insideRoot(dependency.path, rootPath))) fail(`dependency outside allowed root: ${dependency.path}`);
      if (!gitTracked(root, dependency.path)) fail(`untracked dependency rejected: ${dependency.path}`);
      const dependencyRecord = records.get(dependency.path); if (!dependencyRecord || !admitted(dependencyRecord)) fail(`dependency is not admitted: ${dependency.path}`);
      const dependencyBytes = fs.readFileSync(path.join(root, dependency.path)); if (digest(dependencyBytes) !== dependency.digest || dependencyRecord.source_digest !== dependency.digest) fail(`stale dependency rejected: ${dependency.path}`);
    }
    if (ledger.legacy_denylist.paths.includes(relative) || ledger.legacy_denylist.paths.includes(record.destination_path)) fail(`legacy denylisted path rejected: ${relative}`);
    const actualDigest = digest(bytes); if (actualDigest !== record.source_digest) fail(`stale digest rejected: ${relative}`);
    if (ledger.legacy_denylist.sha256.includes(actualDigest)) fail(`legacy denylisted digest rejected: ${relative}`);
    const forbidden = containsForbidden(`${relative}\n${record.destination_path}\n${content}`, ledger.forbidden_identity_policy.terms); if (forbidden) fail(`forbidden identity ${forbidden} rejected: ${relative}`);
    observed.push({origin_id: record.origin_id, destination_path: record.destination_path, source_digest: actualDigest, admission_class: record.admission_class, authorship_class: record.authorship_class, bytes: stat.size, required_notices: record.required_notices ?? []});
  });
  for (const record of ledger.records) if (admitted(record)) { if (!ledger.default_candidate_roots.some(rootPath => insideRoot(record.source_path, rootPath))) fail(`admitted record outside candidate roots: ${record.source_path}`); if (!observed.some(item => item.origin_id === record.origin_id)) fail(`admitted record missing from source tree: ${record.source_path}`); }
  const origins = new Set(observed.map(item => item.origin_id));
  for (const item of observed) for (const notice of item.required_notices) { const noticeRecord = records.get(notice); if (!noticeRecord || !admitted(noticeRecord) || !origins.has(noticeRecord.origin_id)) fail(`required notice missing from candidate: ${notice}`); }
  observed.sort((a, b) => a.destination_path.localeCompare(b.destination_path));
  const manifest = {schema: 'latticewake/clean-export-candidate-plan/v1', requirements: ['CR-001', 'CR-002'], candidate_file_count: observed.length, candidate_bytes: totalBytes, resource_caps: {max_files: ledger.candidate_policy.max_files, max_file_bytes: ledger.candidate_policy.max_file_bytes, max_total_bytes: ledger.candidate_policy.max_total_bytes}, files: observed};
  const receipt = {
    schema: 'latticewake/clean-export-validation-receipt/v1', requirements: ['CR-001', 'CR-002'], decision: 'validated',
    schema_sha256: digest(fs.readFileSync(LEDGER_SCHEMA_FILE)), complete_manifest_sha256: digest(Buffer.from(canonical(ledger))),
    validator_source_sha256: digest(fs.readFileSync(MODULE_FILE)),
    forbidden_identity_policy_sha256: digest(Buffer.from(canonical(ledger.forbidden_identity_policy))),
    deny_hash_set_sha256: digest(Buffer.from(canonical(ledger.legacy_denylist.sha256)),),
    output_plan_sha256: digest(Buffer.from(canonical(manifest)))
  };
  const plan = {schema: 'latticewake/clean-export-validation-output/v1', manifest, receipt};
  writeAtomically(output, `${canonical(plan)}\n`);
  return plan;
}

function argumentsFor(argv) { if (argv.length !== 6 || argv[0] !== '--source-root' || argv[2] !== '--ledger' || argv[4] !== '--output') fail('usage: plan.mjs --source-root WORKSITE --ledger LEDGER.json --output RECEIPT.json'); return {sourceRoot: argv[1], ledgerFile: argv[3], outputFile: argv[5]}; }
if (import.meta.url === new URL(process.argv[1], 'file:').href) { try { process.stdout.write(`${JSON.stringify(createExportCandidatePlan(argumentsFor(process.argv.slice(2))))}\n`); } catch (error) { process.stderr.write(`clean-export candidate rejected: ${error instanceof Error ? error.message : String(error)}\n`); process.exitCode = 1; } }
