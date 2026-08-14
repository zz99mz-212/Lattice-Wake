#!/usr/bin/env node
// Verification and headless-launch harness for an already-staged diagnostic
// candidate. It never builds, publishes, installs, or silently replaces one.
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import {privateMarketingExclusionReceipt, privateMarketingHashDenied, validateCleanExportValidationOutput} from './stage.mjs';

const SCHEMA = 'latticewake/diagnostic-linux-package/v1';
const digest = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
const fail = message => { throw new Error(message); };

function canonical(value) {
  if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`;
  if (value && typeof value === 'object') return `{${Object.keys(value).sort().map(key => `${JSON.stringify(key)}:${canonical(value[key])}`).join(',')}}`;
  return JSON.stringify(value);
}
function regular(file) {
  const stat = fs.lstatSync(file, {throwIfNoEntry: false});
  if (!stat?.isFile() || stat.isSymbolicLink() || stat.nlink !== 1) fail(`${file} must be a one-link regular file`);
  return stat;
}
function safeRelative(relative) {
  return relative && !path.isAbsolute(relative) && !relative.startsWith(`..${path.sep}`) && !relative.includes('\0');
}
function packageFiles(root) {
  const result = [];
  const visit = directory => {
    for (const entry of fs.readdirSync(directory, {withFileTypes: true}).sort((a, b) => a.name.localeCompare(b.name))) {
      const file = path.join(directory, entry.name); const relative = path.relative(root, file).split(path.sep).join('/');
      if (entry.isDirectory()) { if (fs.lstatSync(file).isSymbolicLink()) fail(`${relative} is a symlink`); visit(file); continue; }
      regular(file); result.push({path: relative, bytes: fs.statSync(file).size, sha256: digest(fs.readFileSync(file))});
    }
  };
  visit(root); return result;
}
function treePin(root) {
  const members = packageFiles(root).map(item => ({path: item.path, bytes: item.bytes, sha256: item.sha256}));
  return digest(Buffer.from(canonical(members)));
}

export function verifyDiagnosticLinuxPackage(directory) {
  const root = path.resolve(directory); const manifestFile = path.join(root, 'manifest.json'); regular(manifestFile);
  const bytes = fs.readFileSync(manifestFile); let manifest;
  try { manifest = JSON.parse(bytes.toString('utf8')); } catch { fail('manifest is not UTF-8 JSON'); }
  if (`${canonical(manifest)}\n` !== bytes.toString('utf8')) fail('manifest is not canonical JSON');
  if (manifest.schema !== SCHEMA || manifest.package_kind !== 'diagnostic-candidate-only' || manifest.platform !== 'linux') fail('manifest is not a Linux diagnostic candidate');
  if (manifest.source_date_epoch !== 0 || manifest.launch?.mode !== 'framework-dependent-dotnet-8' ||
      manifest.launch.entrypoint !== 'game/Latticewake.Game.dll' || manifest.launch.native_library !== 'native/libarena_simulation.so' ||
      manifest.launch.offline !== true || manifest.launch.telemetry !== false) fail('manifest launch policy is unsafe or unsupported');
  if (manifest.renderer?.cpu_fallback !== true || manifest.renderer.selection !== 'cpu-fallback-required' ||
      manifest.renderer?.named_device_placement?.device !== 'AMD Radeon RX 6600' ||
      manifest.renderer?.named_device_placement?.status !== 'not-package-qualified') fail('GPU placement is not fail-closed');
  if (canonical(manifest.private_marketing_exclusion) !== canonical(privateMarketingExclusionReceipt())) fail('private marketing exclusion receipt is missing, stale, or invalid');
  if (manifest.content?.authored_array_entries !== 66 || manifest.content?.entries !== 67 ||
      !/^[a-f0-9]{64}$/u.test(manifest.content?.sha256 ?? '')) fail('content identity is incomplete');
  if (!['cooker-full-v1', 'runtime-minimal-v1'].includes(manifest.content?.receipt_profile)) fail('content receipt profile is unsupported');
  if (manifest.content.receipt_profile === 'runtime-minimal-v1') {
    const runtime = manifest.content.runtime_receipt;
    if (runtime?.schema !== 'latticewake/runtime-content-receipt-profile/v1' || runtime.cooked_sha256 !== manifest.content.sha256 ||
        !/^[a-f0-9]{16}$/u.test(runtime.cooked_fnv1a64 ?? '') || !Number.isSafeInteger(runtime.cooked_bytes) || runtime.cooked_bytes <= 0) {
      fail('minimal runtime receipt identity is incomplete');
    }
  }
  if (!Array.isArray(manifest.attribution?.license_files) || manifest.attribution.license_files.length === 0 ||
      manifest.attribution.status !== 'included-not-legally-cleared') fail('attribution is incomplete or overclaims clearance');
  const listed = new Map();
  if (!Array.isArray(manifest.files)) fail('manifest file list is invalid');
  for (const item of manifest.files) {
    if (!item || typeof item.path !== 'string' || !safeRelative(item.path) || !Number.isSafeInteger(item.bytes) || item.bytes <= 0 || !/^[a-f0-9]{64}$/u.test(item.sha256 ?? '') || listed.has(item.path)) fail('manifest file entry is invalid');
    listed.set(item.path, item);
  }
  const observed = packageFiles(root).filter(item => item.path !== 'manifest.json');
  if (observed.some(item => privateMarketingHashDenied(item.sha256))) fail('private marketing asset hash is present in staged package');
  if (observed.length !== listed.size) fail('package has an unlisted or missing file');
  for (const item of observed) {
    const expected = listed.get(item.path);
    if (!expected || expected.bytes !== item.bytes || expected.sha256 !== item.sha256) fail(`package file mismatch: ${item.path}`);
  }
  for (const item of manifest.attribution.license_files) if (!listed.has(item)) fail(`attribution file is not staged: ${item}`);
  for (const item of ['provenance/ledger.json', 'provenance/clean-export-validation-output.json', 'runtime/sdl2.declaration.json', 'config/default.json', 'content/catalog.receipt.json', manifest.launch.entrypoint, manifest.launch.native_library]) if (!listed.has(item)) fail(`required package member is absent: ${item}`);
  if (manifest.artifact_pins?.native_library_sha256 !== listed.get(manifest.launch.native_library).sha256 ||
      manifest.artifact_pins?.managed_entry_sha256 !== listed.get(manifest.launch.entrypoint).sha256 ||
      manifest.artifact_pins?.managed_publish_tree_sha256 !== treePin(path.join(root, 'game')) ||
      manifest.artifact_pins?.content_receipt_sha256 !== listed.get('content/catalog.receipt.json').sha256 ||
      manifest.artifact_pins?.provenance_ledger_sha256 !== listed.get('provenance/ledger.json').sha256) fail('staged artifact pins do not bind package members');
  const cleanExport = manifest.clean_export_validation;
  const cleanExportFields = new Set(['status', 'validation_output', 'validation_output_sha256', 'candidate_plan_sha256', 'receipt', 'admitted_file_count', 'diagnostic_runtime_artifacts']);
  if (!cleanExport || typeof cleanExport !== 'object' || Array.isArray(cleanExport) || Object.keys(cleanExport).some(key => !cleanExportFields.has(key)) || [...cleanExportFields].some(key => !(key in cleanExport)) ||
      cleanExport.status !== 'semantic-admitted-manifest-diagnostic-only-not-legal-clearance' || cleanExport.validation_output !== 'provenance/clean-export-validation-output.json' ||
      cleanExport.validation_output_sha256 !== listed.get(cleanExport.validation_output).sha256 || !/^[a-f0-9]{64}$/u.test(cleanExport.candidate_plan_sha256 ?? '') ||
      !Number.isSafeInteger(cleanExport.admitted_file_count) || cleanExport.admitted_file_count <= 0 ||
      cleanExport.receipt?.schema !== 'latticewake/clean-export-validation-receipt/v1' || cleanExport.receipt.decision !== 'validated' ||
      !Array.isArray(cleanExport.receipt.requirements) || !cleanExport.receipt.requirements.includes('CR-001') || !cleanExport.receipt.requirements.includes('CR-002') ||
      !Array.isArray(cleanExport.diagnostic_runtime_artifacts)) fail('clean-export validation binding is missing, invalid, or overclaims clearance');
  let validatedCleanExport;
  try { validatedCleanExport = validateCleanExportValidationOutput(path.join(root, cleanExport.validation_output), cleanExport.validation_output_sha256); }
  catch (error) { fail(`clean-export validation output is not semantically valid: ${error instanceof Error ? error.message : String(error)}`); }
  if (validatedCleanExport.output_plan_sha256 !== cleanExport.candidate_plan_sha256 || validatedCleanExport.decision !== cleanExport.receipt.decision ||
      canonical(validatedCleanExport.requirements) !== canonical(cleanExport.receipt.requirements) || validatedCleanExport.admitted_file_count !== cleanExport.admitted_file_count) fail('clean-export validation binding does not match the staged semantic receipt');
  const classified = new Map();
  for (const item of cleanExport.diagnostic_runtime_artifacts) {
    if (!item || typeof item.path !== 'string' || !safeRelative(item.path) || !/^[a-f0-9]{64}$/u.test(item.sha256 ?? '') || item.classification !== 'diagnostic-runtime-artifact-not-clean-export-source' || classified.has(item.path)) fail('diagnostic runtime artifact classification is invalid');
    classified.set(item.path, item.sha256);
  }
  if (classified.size !== listed.size || [...listed.entries()].some(([itemPath, item]) => classified.get(itemPath) !== item.sha256)) fail('clean-export validation binding does not classify exactly the staged diagnostic artifacts');
  return {schema: SCHEMA, file_count: observed.length, content_generation: manifest.content.generation, content_entries: manifest.content.entries, result: 'verified-diagnostic-candidate-only'};
}

export function launchHeadlessDiagnosticPackage(directory, {command = 'dotnet'} = {}) {
  const root = path.resolve(directory); const verified = verifyDiagnosticLinuxPackage(root); const home = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-package-home-'));
  try {
    const manifest = JSON.parse(fs.readFileSync(path.join(root, 'manifest.json'), 'utf8'));
    const environment = {PATH: process.env.PATH ?? '', HOME: home, DOTNET_CLI_HOME: home, DOTNET_CLI_TELEMETRY_OPTOUT: '1', DOTNET_SKIP_FIRST_TIME_EXPERIENCE: '1', LATTICEWAKE_OFFLINE: '1', ARENA_NATIVE_LIBRARY: path.join(root, manifest.launch.native_library), LATTICEWAKE_CONTENT_ROOT: path.join(root, 'content'), LATTICEWAKE_DEFAULT_CONFIG: path.join(root, 'config/default.json')};
    const result = spawnSync(command, [path.join(root, manifest.launch.entrypoint), ...manifest.launch.arguments], {cwd: root, env: environment, encoding: 'utf8', timeout: 30_000, maxBuffer: 128 * 1024});
    if (result.error) fail(`headless launch did not start: ${result.error.message}`);
    if (result.status !== 0) fail(`headless launch failed with ${result.status ?? 'signal'}: ${result.stderr}`);
    if (!result.stdout.includes('D4') || !result.stdout.includes('cancel')) fail('headless launch did not emit the expected D4 cancellation journey evidence');
    return {...verified, result: 'verified-and-headless-launched-diagnostic-candidate-only'};
  } finally { fs.rmSync(home, {recursive: true, force: true}); }
}

// Explicit installed-product rollback. The caller supplies a previously
// verified candidate in the same parent directory; the displaced package is
// retained as a recovery directory and never deleted by this harness.
export function rollbackInstalledDiagnosticPackage(installedDirectory, rollbackCandidateDirectory) {
  const installed = path.resolve(installedDirectory); const candidate = path.resolve(rollbackCandidateDirectory);
  if (installed === candidate || path.dirname(installed) !== path.dirname(candidate)) fail('rollback paths must be distinct siblings for atomic replacement');
  verifyDiagnosticLinuxPackage(installed); verifyDiagnosticLinuxPackage(candidate);
  const displaced = `${installed}.displaced-${process.pid}-${crypto.randomUUID()}`;
  fs.renameSync(installed, displaced);
  try {
    fs.renameSync(candidate, installed);
    verifyDiagnosticLinuxPackage(installed);
    return {result: 'rollback-installed-diagnostic-candidate-only', installed, displaced};
  } catch (error) {
    try {
      if (fs.existsSync(installed)) fs.renameSync(installed, candidate);
      fs.renameSync(displaced, installed);
    } catch (restoreError) {
      throw new Error(`rollback failed and automatic restore failed: ${restoreError instanceof Error ? restoreError.message : String(restoreError)}`);
    }
    throw error;
  }
}

function argumentsFor(argv) {
  if (argv.length === 2 && ['--verify', '--launch-headless'].includes(argv[0])) return {action: argv[0], directory: argv[1]};
  if (argv.length === 3 && argv[0] === '--rollback-installed') return {action: argv[0], directory: argv[1], candidate: argv[2]};
  fail('usage: verify.mjs --verify STAGED_DIR | --launch-headless STAGED_DIR | --rollback-installed INSTALLED_DIR VERIFIED_ROLLBACK_DIR');
}
if (import.meta.url === new URL(process.argv[1], 'file:').href) {
  try { const args = argumentsFor(process.argv.slice(2)); const result = args.action === '--verify' ? verifyDiagnosticLinuxPackage(args.directory) : args.action === '--launch-headless' ? launchHeadlessDiagnosticPackage(args.directory) : rollbackInstalledDiagnosticPackage(args.directory, args.candidate); process.stdout.write(`${JSON.stringify(result)}\n`); }
  catch (error) { process.stderr.write(`diagnostic package verification failed: ${error instanceof Error ? error.message : String(error)}\n`); process.exitCode = 1; }
}
