#!/usr/bin/env node
// CR-001/CR-002 source-candidate materialization. This copies only the exact
// bytes named by a previously validated clean-export plan into a new tree. It
// does not grant legal clearance, publish a repository, build a package, or
// promote any runtime/release claim.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {
  OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS,
  OWNER_DECLARED_NON_CANDIDATE_ROOTS,
  canonical,
  digest
} from './plan.mjs';

const MODULE_FILE = fileURLToPath(import.meta.url);
const PLAN_SCHEMA = 'latticewake/clean-export-validation-output/v1';
const MANIFEST_SCHEMA = 'latticewake/clean-export-candidate-plan/v1';
const VALIDATION_RECEIPT_SCHEMA =
  'latticewake/clean-export-validation-receipt/v1';
const MATERIALIZATION_SCHEMA =
  'latticewake/clean-export-materialization-receipt/v1';
const RECEIPT_NAME = 'CLEAN_EXPORT_RECEIPT.json';
const SHA256 = /^[a-f0-9]{64}$/u;
const ORIGIN_ID = /^lw-origin-[a-z0-9][a-z0-9-]{2,127}$/u;
const MAX_PLAN_BYTES = 8 * 1024 * 1024;
const HARD_MAX_FILES = 10_000;
const HARD_MAX_FILE_BYTES = 8 * 1024 * 1024;
const HARD_MAX_TOTAL_BYTES = 64 * 1024 * 1024;

function fail(message) { throw new Error(message); }
function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}
function exactKeys(value, expected, label) {
  if (!object(value) || Object.keys(value).some(key => !expected.has(key)) ||
      [...expected].some(key => !(key in value))) {
    fail(`${label} has an invalid shape`);
  }
}
function safeRelative(value) {
  return typeof value === 'string' && value.length > 0 && value.length <= 1024 &&
    !path.posix.isAbsolute(value) && !value.includes('\\') &&
    !value.includes('\0') && value.split('/').every(part =>
      part.length > 0 && part !== '.' && part !== '..');
}
function within(relative, root) {
  return relative === root || relative.startsWith(`${root}/`);
}
function withinAbsolute(candidate, root) {
  return candidate === root || candidate.startsWith(`${root}${path.sep}`);
}
function regularSingleLink(file, label) {
  const stat = fs.lstatSync(file, {throwIfNoEntry: false});
  if (!stat?.isFile() || stat.isSymbolicLink() || stat.nlink !== 1) {
    fail(`${label} is missing, linked, or non-regular`);
  }
  return stat;
}
function readBoundedJson(file, maximum, label) {
  const stat = regularSingleLink(file, label);
  if (stat.size === 0 || stat.size > maximum) fail(`${label} exceeds its byte bound`);
  let text;
  try {
    text = new TextDecoder('utf-8', {fatal: true}).decode(fs.readFileSync(file));
  } catch {
    fail(`${label} is not valid UTF-8`);
  }
  try { return {value: JSON.parse(text), bytes: Buffer.from(text)}; }
  catch { fail(`${label} is not valid JSON`); }
}
function boundedInteger(value, minimum, maximum, label) {
  if (!Number.isSafeInteger(value) || value < minimum || value > maximum)
    fail(`${label} is outside its bound`);
}
function validatePlan(plan) {
  exactKeys(plan, new Set(['schema', 'manifest', 'receipt']), 'validation output');
  if (plan.schema !== PLAN_SCHEMA) fail('validation output schema is unsupported');
  const {manifest, receipt} = plan;
  exactKeys(manifest, new Set([
    'schema', 'requirements', 'candidate_file_count', 'candidate_bytes',
    'resource_caps', 'files'
  ]), 'candidate manifest');
  if (manifest.schema !== MANIFEST_SCHEMA ||
      !Array.isArray(manifest.requirements) ||
      !manifest.requirements.includes('CR-001') ||
      !manifest.requirements.includes('CR-002')) {
    fail('candidate manifest does not bind CR-001 and CR-002');
  }
  exactKeys(manifest.resource_caps,
    new Set(['max_files', 'max_file_bytes', 'max_total_bytes']),
    'candidate resource caps');
  const caps = manifest.resource_caps;
  boundedInteger(caps.max_files, 1, HARD_MAX_FILES, 'max_files');
  boundedInteger(caps.max_file_bytes, 1, HARD_MAX_FILE_BYTES, 'max_file_bytes');
  boundedInteger(caps.max_total_bytes, 1, HARD_MAX_TOTAL_BYTES, 'max_total_bytes');
  if (!Array.isArray(manifest.files)) fail('candidate files are not an array');
  boundedInteger(manifest.candidate_file_count, 1, caps.max_files,
    'candidate_file_count');
  boundedInteger(manifest.candidate_bytes, 1, caps.max_total_bytes,
    'candidate_bytes');
  if (manifest.files.length !== manifest.candidate_file_count)
    fail('candidate file count does not match manifest');

  let previous = '';
  let totalBytes = 0;
  const origins = new Set();
  for (const [index, entry] of manifest.files.entries()) {
    exactKeys(entry, new Set([
      'origin_id', 'destination_path', 'source_digest', 'admission_class',
      'authorship_class', 'bytes', 'required_notices'
    ]), `candidate files[${index}]`);
    if (!ORIGIN_ID.test(entry.origin_id) || origins.has(entry.origin_id))
      fail(`candidate files[${index}] has an invalid or duplicate origin`);
    origins.add(entry.origin_id);
    if (!safeRelative(entry.destination_path) ||
        entry.destination_path === RECEIPT_NAME ||
        (previous && previous.localeCompare(entry.destination_path) >= 0)) {
      fail('candidate destinations must be safe, sorted, and unique');
    }
    previous = entry.destination_path;
    if (!OWNER_DECLARED_DEFAULT_CANDIDATE_ROOTS.some(root =>
          within(entry.destination_path, root)) ||
        OWNER_DECLARED_NON_CANDIDATE_ROOTS.some(root =>
          within(entry.destination_path, root))) {
      fail(`candidate destination is outside the source allowlist: ${entry.destination_path}`);
    }
    if (!SHA256.test(entry.source_digest)) fail('candidate source digest is invalid');
    boundedInteger(entry.bytes, 0, caps.max_file_bytes,
      `candidate bytes for ${entry.destination_path}`);
    if (!Array.isArray(entry.required_notices) ||
        !entry.required_notices.every(safeRelative)) {
      fail(`candidate notices are invalid: ${entry.destination_path}`);
    }
    totalBytes += entry.bytes;
    if (totalBytes > caps.max_total_bytes) fail('candidate bytes exceed manifest cap');
  }
  if (totalBytes !== manifest.candidate_bytes)
    fail('candidate byte total does not match manifest');

  exactKeys(receipt, new Set([
    'schema', 'requirements', 'decision', 'schema_sha256',
    'complete_manifest_sha256', 'validator_source_sha256',
    'forbidden_identity_policy_sha256', 'deny_hash_set_sha256',
    'output_plan_sha256'
  ]), 'validation receipt');
  if (receipt.schema !== VALIDATION_RECEIPT_SCHEMA ||
      receipt.decision !== 'validated' ||
      !Array.isArray(receipt.requirements) ||
      !receipt.requirements.includes('CR-001') ||
      !receipt.requirements.includes('CR-002')) {
    fail('validation receipt is not an admitted source plan');
  }
  for (const key of ['schema_sha256', 'complete_manifest_sha256',
    'validator_source_sha256', 'forbidden_identity_policy_sha256',
    'deny_hash_set_sha256', 'output_plan_sha256']) {
    if (!SHA256.test(receipt[key])) fail(`validation receipt ${key} is invalid`);
  }
  if (digest(Buffer.from(canonical(manifest))) !== receipt.output_plan_sha256)
    fail('validation receipt does not bind the candidate manifest');
  return plan;
}
function sourceMode(stat) { return (stat.mode & 0o111) === 0 ? 0o644 : 0o755; }
function treeDigest(entries) { return digest(Buffer.from(canonical(entries))); }
function ensureDestination(sourceRoot, target) {
  const root = fs.realpathSync(sourceRoot);
  const resolvedTarget = path.resolve(target);
  if (withinAbsolute(resolvedTarget, root) || withinAbsolute(root, resolvedTarget))
    fail('target tree must be outside and separate from the worksite');
  if (fs.lstatSync(resolvedTarget, {throwIfNoEntry: false}))
    fail('target tree already exists');
  const parent = path.dirname(resolvedTarget);
  const parentStat = fs.lstatSync(parent, {throwIfNoEntry: false});
  if (!parentStat?.isDirectory() || parentStat.isSymbolicLink() ||
      fs.realpathSync(parent) !== path.resolve(parent)) {
    fail('target parent must be an existing real directory');
  }
  return {root, target: resolvedTarget, parent};
}
function writeFile(root, relative, bytes, mode) {
  const output = path.join(root, ...relative.split('/'));
  fs.mkdirSync(path.dirname(output), {recursive: true, mode: 0o755});
  fs.writeFileSync(output, bytes, {flag: 'wx', mode});
  fs.chmodSync(output, mode);
}

export function materializeCleanExport({sourceRoot, planFile, targetDirectory}) {
  const source = fs.realpathSync(path.resolve(sourceRoot));
  const sourceStat = fs.lstatSync(source);
  if (!sourceStat.isDirectory() || sourceStat.isSymbolicLink())
    fail('source root must be a real directory');
  const planPath = path.resolve(planFile);
  const parsed = readBoundedJson(planPath, MAX_PLAN_BYTES, 'validation plan');
  const plan = validatePlan(parsed.value);
  const destination = ensureDestination(source, targetDirectory);

  // Capture all verified bytes before creating output. This is bounded by the
  // plan and prevents a source mutation between validation and copy.
  const files = [];
  for (const entry of plan.manifest.files) {
    const input = path.join(source, ...entry.destination_path.split('/'));
    const stat = regularSingleLink(input, `candidate ${entry.destination_path}`);
    if (stat.size !== entry.bytes) fail(`candidate size changed: ${entry.destination_path}`);
    const bytes = fs.readFileSync(input);
    if (digest(bytes) !== entry.source_digest)
      fail(`candidate digest changed: ${entry.destination_path}`);
    files.push({entry, bytes, mode: sourceMode(stat)});
  }

  const treeEntries = files.map(({entry, mode}) => ({
    destination_path: entry.destination_path,
    source_digest: entry.source_digest,
    bytes: entry.bytes,
    mode
  }));
  const materializationReceipt = {
    schema: MATERIALIZATION_SCHEMA,
    requirements: ['CR-001', 'CR-002'],
    decision: 'materialized-source-candidate-not-release',
    validation_output_sha256: digest(Buffer.from(canonical(plan))),
    candidate_manifest_sha256: digest(Buffer.from(canonical(plan.manifest))),
    materializer_source_sha256: digest(fs.readFileSync(MODULE_FILE)),
    normalized_mode_policy: '0644-data-0755-source-executable-v1',
    materialized_file_count: treeEntries.length,
    materialized_source_bytes: plan.manifest.candidate_bytes,
    tree_sha256: treeDigest(treeEntries),
    files: treeEntries
  };

  let staging;
  try {
    staging = fs.mkdtempSync(path.join(destination.parent,
      `.${path.basename(destination.target)}.materializing-`));
    fs.chmodSync(staging, 0o755);
    for (const file of files)
      writeFile(staging, file.entry.destination_path, file.bytes, file.mode);
    writeFile(staging, RECEIPT_NAME,
      Buffer.from(`${canonical(materializationReceipt)}\n`), 0o644);
    fs.renameSync(staging, destination.target);
    staging = undefined;
  } finally {
    if (staging && fs.lstatSync(staging, {throwIfNoEntry: false}))
      fs.rmSync(staging, {recursive: true, force: true});
  }
  verifyMaterializedCleanExport({targetDirectory: destination.target});
  return materializationReceipt;
}

function collectFiles(root, relative, output) {
  const absolute = relative ? path.join(root, ...relative.split('/')) : root;
  const stat = fs.lstatSync(absolute);
  if (stat.isSymbolicLink()) fail(`materialized symlink rejected: ${relative}`);
  if (stat.isDirectory()) {
    for (const entry of fs.readdirSync(absolute, {withFileTypes: true})
      .sort((left, right) => left.name.localeCompare(right.name))) {
      collectFiles(root, relative ? `${relative}/${entry.name}` : entry.name,
        output);
    }
    return;
  }
  if (!stat.isFile() || stat.nlink !== 1)
    fail(`materialized non-regular or hardlinked file rejected: ${relative}`);
  output.push({relative, absolute, stat});
}
function validateMaterializationReceipt(receipt) {
  exactKeys(receipt, new Set([
    'schema', 'requirements', 'decision', 'validation_output_sha256',
    'candidate_manifest_sha256', 'materializer_source_sha256',
    'normalized_mode_policy', 'materialized_file_count',
    'materialized_source_bytes', 'tree_sha256', 'files'
  ]), 'materialization receipt');
  if (receipt.schema !== MATERIALIZATION_SCHEMA ||
      receipt.decision !== 'materialized-source-candidate-not-release' ||
      !Array.isArray(receipt.requirements) ||
      !receipt.requirements.includes('CR-001') ||
      !receipt.requirements.includes('CR-002') ||
      receipt.normalized_mode_policy !== '0644-data-0755-source-executable-v1') {
    fail('materialization receipt is unsupported');
  }
  for (const key of ['validation_output_sha256', 'candidate_manifest_sha256',
    'materializer_source_sha256', 'tree_sha256']) {
    if (!SHA256.test(receipt[key])) fail(`materialization ${key} is invalid`);
  }
  if (!Array.isArray(receipt.files)) fail('materialization files are invalid');
  boundedInteger(receipt.materialized_file_count, 1, HARD_MAX_FILES,
    'materialized_file_count');
  boundedInteger(receipt.materialized_source_bytes, 1, HARD_MAX_TOTAL_BYTES,
    'materialized_source_bytes');
  if (receipt.files.length !== receipt.materialized_file_count)
    fail('materialization file count mismatch');
  let previous = '';
  let bytes = 0;
  for (const [index, entry] of receipt.files.entries()) {
    exactKeys(entry,
      new Set(['destination_path', 'source_digest', 'bytes', 'mode']),
      `materialization files[${index}]`);
    if (!safeRelative(entry.destination_path) ||
        entry.destination_path === RECEIPT_NAME ||
        (previous && previous.localeCompare(entry.destination_path) >= 0))
      fail('materialization destinations must be safe, sorted, and unique');
    previous = entry.destination_path;
    if (!SHA256.test(entry.source_digest) ||
        ![0o644, 0o755].includes(entry.mode))
      fail(`materialization identity is invalid: ${entry.destination_path}`);
    boundedInteger(entry.bytes, 0, HARD_MAX_FILE_BYTES,
      `materialized bytes for ${entry.destination_path}`);
    bytes += entry.bytes;
  }
  if (bytes !== receipt.materialized_source_bytes ||
      treeDigest(receipt.files) !== receipt.tree_sha256)
    fail('materialization tree receipt is inconsistent');
  return receipt;
}

export function verifyMaterializedCleanExport({targetDirectory}) {
  const target = path.resolve(targetDirectory);
  const stat = fs.lstatSync(target, {throwIfNoEntry: false});
  if (!stat?.isDirectory() || stat.isSymbolicLink())
    fail('materialized target must be a real directory');
  const receiptPath = path.join(target, RECEIPT_NAME);
  const parsed = readBoundedJson(receiptPath, MAX_PLAN_BYTES,
    'materialization receipt');
  const receipt = validateMaterializationReceipt(parsed.value);
  const expected = new Map(receipt.files.map(entry =>
    [entry.destination_path, entry]));
  const observed = [];
  collectFiles(target, '', observed);
  if (observed.length !== receipt.materialized_file_count + 1)
    fail('materialized tree contains missing or extra files');
  for (const file of observed) {
    if (file.relative === RECEIPT_NAME) continue;
    const entry = expected.get(file.relative);
    if (!entry) fail(`materialized extra file rejected: ${file.relative}`);
    if (file.stat.size !== entry.bytes ||
        (file.stat.mode & 0o777) !== entry.mode ||
        digest(fs.readFileSync(file.absolute)) !== entry.source_digest) {
      fail(`materialized file mismatch: ${file.relative}`);
    }
    expected.delete(file.relative);
  }
  if (expected.size !== 0) fail('materialized tree is incomplete');
  return receipt;
}

function argumentsFor(argv) {
  if (argv.length === 2 && argv[0] === '--verify-target')
    return {mode: 'verify', targetDirectory: argv[1]};
  if (argv.length === 6 && argv[0] === '--source-root' &&
      argv[2] === '--plan' && argv[4] === '--target') {
    return {mode: 'materialize', sourceRoot: argv[1], planFile: argv[3],
      targetDirectory: argv[5]};
  }
  fail('usage: materialize.mjs --source-root WORKSITE --plan VALIDATION.json --target NEW_DIRECTORY | --verify-target DIRECTORY');
}

if (import.meta.url === new URL(process.argv[1], 'file:').href) {
  try {
    const options = argumentsFor(process.argv.slice(2));
    const receipt = options.mode === 'verify'
      ? verifyMaterializedCleanExport(options)
      : materializeCleanExport(options);
    process.stdout.write(`${JSON.stringify(receipt)}\n`);
  } catch (error) {
    process.stderr.write(`clean-export materialization rejected: ${
      error instanceof Error ? error.message : String(error)}\n`);
    process.exitCode = 1;
  }
}
