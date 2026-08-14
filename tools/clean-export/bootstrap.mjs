#!/usr/bin/env node
// CR-002 inventory bootstrap. It creates a private, provisional ledger only;
// every record remains pending until a root-owned reviewed overlay promotes it.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {spawnSync} from 'node:child_process';
import {OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS, OWNER_DECLARED_NON_CANDIDATE_ROOTS, LEDGER_SCHEMA, candidateExclusionReason, canonical, digest, validateLedger} from './plan.mjs';

const MAX_FILES = 10_000;
const MAX_FILE_BYTES = 8 * 1024 * 1024;
const MAX_TOTAL_BYTES = 64 * 1024 * 1024;
const QUARANTINE_PREFIX = 'docs/clean-room/quarantine/';
const PRIVATE_LEDGER_PREFIX = 'docs/clean-room/ledger/';

function fail(message) { throw new Error(message); }
function safeRelative(value) { return typeof value === 'string' && value.length > 0 && !path.posix.isAbsolute(value) && !value.includes('\\') && !value.includes('\0') && value.split('/').every(part => part && part !== '.' && part !== '..'); }
function within(relative, root) { return relative === root || relative.startsWith(`${root}/`); }
function sourcePath(root, relative) { return path.join(root, ...relative.split('/')); }
function atomicWrite(output, value) { const directory = path.dirname(output); fs.mkdirSync(directory, {recursive: true}); const temp = path.join(directory, `.${path.basename(output)}.${process.pid}.${crypto.randomUUID()}.tmp`); try { fs.writeFileSync(temp, value, {encoding: 'utf8', mode: 0o600, flag: 'wx'}); fs.renameSync(temp, output); } finally { if (fs.existsSync(temp)) fs.unlinkSync(temp); } }
function gitTracked(root, relative) { const result = spawnSync('git', ['-C', root, 'ls-files', '--error-unmatch', '--', relative], {encoding: 'utf8', timeout: 5000, maxBuffer: 8192}); return result.status === 0; }
function ownerDeclaration(root) {
  const file = sourcePath(root, 'Goal.md'); let bytes;
  try { bytes = fs.readFileSync(file); } catch { fail('Goal.md C.2 owner declaration is unavailable'); }
  let text; try { text = new TextDecoder('utf-8', {fatal: true}).decode(bytes); } catch { fail('Goal.md is not valid UTF-8'); }
  const start = text.indexOf('### C.2 Current repository is a worksite, not the distributable');
  const end = text.indexOf('\n### C.3 ', start + 1);
  if (start < 0 || end < 0) fail('Goal.md C.2 owner declaration cannot be located');
  const statement = text.slice(start, end);
  if (!statement.includes('The repository owner declares the Latticewake implementation developed under\nthis goal')) fail('Goal.md C.2 owner declaration wording is unavailable');
  return {authority: 'Goal.md C.2', source_path: 'Goal.md', source_sha256: digest(bytes), statement_sha256: digest(Buffer.from(statement)), status: 'owner-declared-pending-human-review'};
}

export function verifyOwnerAttestation(sourceRoot, attestation) {
  const current = ownerDeclaration(path.resolve(sourceRoot));
  if (canonical(current) !== canonical(attestation)) fail('stale owner-attestation digest rejected');
  return current;
}

function excluded(relative, stat) {
  if (relative === 'docs/clean-room/quarantine' || relative.startsWith(QUARANTINE_PREFIX)) return 'quarantine';
  return candidateExclusionReason(relative, stat);
}
function walk(root, candidateRoot, visitor, excludedCounts) {
  const absoluteRoot = sourcePath(root, candidateRoot); const rootStat = fs.lstatSync(absoluteRoot, {throwIfNoEntry: false}); if (!rootStat) return;
  if (!rootStat.isDirectory() || rootStat.isSymbolicLink()) fail(`candidate root is not a real directory: ${candidateRoot}`);
  const visit = relative => {
    const absolute = sourcePath(root, relative); const stat = fs.lstatSync(absolute);
    const reason = excluded(relative, stat);
    if (reason) { excludedCounts[reason] = (excludedCounts[reason] ?? 0) + 1; return; }
    if (stat.isSymbolicLink()) fail(`symlink in intended candidate root: ${relative}`);
    if (stat.isDirectory()) { for (const entry of fs.readdirSync(absolute, {withFileTypes: true}).sort((a, b) => a.name.localeCompare(b.name))) visit(`${relative}/${entry.name}`); return; }
    if (!stat.isFile() || stat.nlink !== 1) fail(`non-regular or hardlinked intended candidate: ${relative}`);
    visitor(relative, absolute, stat);
  };
  visit(candidateRoot);
}
function policy() { return {mode: 'allowlist-only', require_git_tracked: true, allow_opaque_binary: false, allow_archives: false, max_files: MAX_FILES, max_file_bytes: MAX_FILE_BYTES, max_total_bytes: MAX_TOTAL_BYTES}; }
// Keep the deny vocabulary effective in the private ledger without embedding
// quarantined identity text in this clean-export candidate itself.  The code
// points are deliberately explicit and covered by the bootstrap tests.
function legacyIdentityTerms() {
  return [
    [0x34, 0x64, 0x2d, 0x70, 0x61, 0x63, 0x6d, 0x61, 0x6e],
    [0x34, 0x64, 0x20, 0x70, 0x61, 0x63, 0x6d, 0x61, 0x6e],
    [0x70, 0x61, 0x63, 0x2d, 0x6d, 0x61, 0x6e],
    [0x70, 0x61, 0x63, 0x6d, 0x61, 0x6e]
  ].map(points => String.fromCodePoint(...points));
}
function pendingRecord(relative, bytes, tracked, attestation) {
  return {
    origin_id: `lw-origin-${digest(Buffer.from(relative)).slice(0, 32)}`, source_path: relative, destination_path: relative,
    admission_class: 'independent-owner-authored', authorship_class: 'owner-authored', disposition: 'pending-human-review', source_digest: digest(bytes),
    author: 'Michael B. Zimmerman', copyright_owner: 'Michael B. Zimmerman',
    rights_basis: `Owner declaration ${attestation.authority} (${attestation.statement_sha256}); human per-file review pending${tracked ? '' : '; source was untracked at bootstrap'}`,
    creation_method: 'manual', earliest_independent_source_evidence: `Owner declaration ${attestation.authority}; human per-file review pending`,
    license: {expression: 'AGPL-3.0-only', decision: 'owner-authored', evidence_sha256: attestation.statement_sha256},
    originality: {sealed_spec_or_original_design: 'Human per-file sealed-specification/original-design review pending', implementation_delta: 'Human per-file implementation-delta review pending', similarity_review: 'Human per-file similarity review pending'},
    consumer: 'clean-export candidate inventory; no admission', review: {reviewer: 'bootstrap tool', reviewed_at: '2026-08-13', decision: 'pending', reason: 'Owner declaration is not a per-file admission'}, removal_fallback: 'Exclude pending record until reviewed and replace from an admitted original source if necessary'
  };
}

function assertPrivateOutput(root, output) {
  const relative = path.relative(root, output).split(path.sep).join('/');
  if (!safeRelative(relative) || OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS.some(candidate => within(relative, candidate))) fail('private bootstrap output must be outside clean-export candidate roots');
  if (OWNER_DECLARED_NON_CANDIDATE_ROOTS.some(candidate => within(relative, candidate))) fail('private bootstrap output must be outside declared non-candidate roots');
  if (!within(relative, PRIVATE_LEDGER_PREFIX.slice(0, -1))) fail('private bootstrap output must remain under docs/clean-room/ledger');
}
function validateOverlay(overlay, ledger) {
  if (!overlay || typeof overlay !== 'object' || Array.isArray(overlay) || Object.keys(overlay).some(key => !new Set(['schema', 'requirements', 'base_ledger_sha256', 'owner_attestation_sha256', 'reviewer', 'reviewed_at', 'records']).has(key))) fail('reviewed overlay is malformed');
  if (overlay.schema !== 'latticewake/clean-export-reviewed-overlay/v1' || !Array.isArray(overlay.requirements) || !overlay.requirements.includes('CR-001') || !overlay.requirements.includes('CR-002') || overlay.base_ledger_sha256 !== digest(Buffer.from(canonical(ledger))) || overlay.owner_attestation_sha256 !== digest(Buffer.from(canonical(ledger.owner_attestation))) || overlay.reviewer !== 'Michael B. Zimmerman owner declaration; Codex structural review' || !/^\d{4}-\d{2}-\d{2}$/u.test(overlay.reviewed_at) || !Array.isArray(overlay.records) || overlay.records.length !== ledger.records.length) fail('reviewed overlay does not completely bind this provisional ledger and owner attestation');
  const pendingByOrigin = new Map(ledger.records.map(record => [record.origin_id, record])); const replacements = new Map();
  for (const record of overlay.records) {
    const current = pendingByOrigin.get(record?.origin_id);
    if (!current || replacements.has(record.origin_id) || record.source_path !== current.source_path || record.destination_path !== current.destination_path || record.source_digest !== current.source_digest || record.admission_class !== current.admission_class || record.authorship_class !== current.authorship_class || record.author !== current.author || record.copyright_owner !== current.copyright_owner || record.license?.decision !== current.license?.decision || record.review?.reviewer !== overlay.reviewer || record.review?.reviewed_at !== overlay.reviewed_at) fail('reviewed overlay promotion is not a bound pending-record admission');
    if ((record.review.decision === 'admitted' && record.disposition !== 'admit-to-candidate') || (record.review.decision === 'pending' && record.disposition !== 'pending-human-review') || (record.review.decision === 'rejected' && record.disposition !== 'exclude-and-reimplement') || !['admitted', 'pending', 'rejected'].includes(record.review.decision) || (record.review.decision !== 'admitted' && !record.review.reason)) fail('reviewed overlay has contradictory review disposition');
    replacements.set(record.origin_id, record);
  }
  if (replacements.size !== pendingByOrigin.size) fail('reviewed overlay is partial');
  return replacements;
}

export function createProvisionalLedger({sourceRoot, outputFile, summaryFile, overlayFile, includeUntracked = false}) {
  const root = path.resolve(sourceRoot); const output = path.resolve(outputFile); const summary = path.resolve(summaryFile);
  const rootStat = fs.lstatSync(root, {throwIfNoEntry: false}); if (!rootStat?.isDirectory() || rootStat.isSymbolicLink()) fail('source-root must be a real directory');
  assertPrivateOutput(root, output); assertPrivateOutput(root, summary);
  const attestation = ownerDeclaration(root); const excludedCounts = {}; const records = []; let totalBytes = 0; let untrackedCount = 0;
  for (const candidateRoot of OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS) walk(root, candidateRoot, (relative, absolute, stat) => {
    if (records.length >= MAX_FILES) fail(`bootstrap file cap (${MAX_FILES}) exceeded`);
    if (stat.size > MAX_FILE_BYTES) fail(`bootstrap file exceeds ${MAX_FILE_BYTES} bytes: ${relative}`);
    totalBytes += stat.size; if (totalBytes > MAX_TOTAL_BYTES) fail(`bootstrap byte cap (${MAX_TOTAL_BYTES}) exceeded`);
    const tracked = gitTracked(root, relative); if (!tracked) { untrackedCount += 1; if (!includeUntracked) fail(`untracked intended Latticewake source rejected: ${relative}`); }
    records.push(pendingRecord(relative, fs.readFileSync(absolute), tracked, attestation));
  }, excludedCounts);
  records.sort((a, b) => a.source_path.localeCompare(b.source_path));
  let ledger = {schema: LEDGER_SCHEMA, requirements: ['CR-001', 'CR-002'], candidate_policy: policy(), default_candidate_roots: [...OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS], owner_attestation: attestation, forbidden_identity_policy: {policy_id: 'legacy-identity-provisional-v1', terms: legacyIdentityTerms()}, legacy_denylist: {paths: [], sha256: []}, records};
  if (overlayFile) { verifyOwnerAttestation(root, ledger.owner_attestation); let overlay; try { overlay = JSON.parse(fs.readFileSync(path.resolve(overlayFile), 'utf8')); } catch (error) { fail(`reviewed overlay is not valid UTF-8 JSON: ${error.message}`); } const replacements = validateOverlay(overlay, ledger); ledger = {...ledger, records: ledger.records.map(record => replacements.get(record.origin_id) ?? record)}; }
  validateLedger(ledger);
  const summaryReceipt = {schema: 'latticewake/clean-export-bootstrap-summary/v1', requirements: ['CR-002'], decision: 'provisional-not-admitted', ledger_sha256: digest(Buffer.from(canonical(ledger))), owner_attestation_sha256: digest(Buffer.from(canonical(ledger.owner_attestation))), source_tree_sha256: digest(Buffer.from(canonical(ledger.records.map(record => [record.source_path, record.source_digest])))), candidate_file_count: records.length, candidate_bytes: totalBytes, pending_record_count: ledger.records.filter(record => record.review.decision === 'pending').length, admitted_record_count: ledger.records.filter(record => record.review.decision === 'admitted').length, untracked_record_count: untrackedCount, excluded_counts: excludedCounts};
  atomicWrite(output, `${canonical(ledger)}\n`); atomicWrite(summary, `${canonical(summaryReceipt)}\n`);
  return {ledger, summary: summaryReceipt};
}

function argumentsFor(argv) {
  const values = {}; for (let index = 0; index < argv.length; index += 1) { const key = argv[index]; if (key === '--include-untracked-pending') { values.includeUntracked = true; continue; } if (!['--source-root', '--output', '--summary', '--overlay'].includes(key) || values[key] !== undefined || index + 1 >= argv.length) fail('usage: bootstrap.mjs --source-root WORKSITE --output PRIVATE_LEDGER.json --summary SUMMARY.json [--overlay REVIEWED_OVERLAY.json] [--include-untracked-pending]'); values[key] = argv[++index]; }
  if (!values['--source-root'] || !values['--output'] || !values['--summary']) fail('usage: bootstrap.mjs --source-root WORKSITE --output PRIVATE_LEDGER.json --summary SUMMARY.json [--overlay REVIEWED_OVERLAY.json] [--include-untracked-pending]');
  return {sourceRoot: values['--source-root'], outputFile: values['--output'], summaryFile: values['--summary'], overlayFile: values['--overlay'], includeUntracked: values.includeUntracked === true};
}
if (import.meta.url === new URL(process.argv[1], 'file:').href) { try { const result = createProvisionalLedger(argumentsFor(process.argv.slice(2))); process.stdout.write(`${JSON.stringify(result.summary)}\n`); } catch (error) { process.stderr.write(`clean-export bootstrap rejected: ${error instanceof Error ? error.message : String(error)}\n`); process.exitCode = 1; } }
