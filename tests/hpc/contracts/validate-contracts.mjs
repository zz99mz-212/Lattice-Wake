import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const testDir = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(testDir, "../../..");
const schemaPath = path.join(root, "schemas/hpc/lattice-hpc-contract-v1.schema.json");
const fixtureDir = path.join(root, "schemas/hpc/fixtures");
const validPath = path.join(fixtureDir, "valid-contract.json");
const studyPath = path.join(root, "schemas/hpc/new-horizons-study-record-v1.json");

const readJson = (value) => JSON.parse(fs.readFileSync(value, "utf8"));
const clone = (value) => structuredClone(value);
const digest = (value) => crypto.createHash("sha256").update(fs.readFileSync(value)).digest("hex");
const fail = (message) => { throw new Error(message); };
const exactKeys = (value, keys, where) => {
  assert(value && typeof value === "object" && !Array.isArray(value), `${where}: object required`);
  assert.deepEqual(Object.keys(value).sort(), [...keys].sort(), `${where}: unknown or missing field`);
};
const safeCount = (value, where) => {
  assert(Number.isSafeInteger(value) && value >= 0, `${where}: resource outside exact bounded range`);
};
const positive = (value, maximum, where) => {
  assert(Number.isSafeInteger(value) && value >= 1 && value <= maximum, `${where}: bounded positive integer required`);
};
const idPattern = /^[a-z0-9][a-z0-9._:-]{0,63}$/;
const digestPattern = /^[0-9a-f]{64}$/;

const resourceKeys = ["cpu_slots", "native_threads", "file_descriptors", "control_bytes", "input_bytes", "output_bytes", "retained_bytes", "scratch_bytes", "pinned_host_bytes", "device_bytes", "io_bytes", "io_operations", "gpu_queues", "codec_surfaces"];
const executorIds = new Set(["scalar-cpu", "deterministic-parallel-cpu", "simd-cpu", "fortran-kernel", "spirv-compute", "storage-io", "audio-dsp", "lan-transport"]);
const backendFor = new Map([["scalar-cpu", "scalar-cpu"], ["deterministic-parallel-cpu", "parallel-cpu"], ["simd-cpu", "simd-cpu"], ["fortran-kernel", "fortran"], ["spirv-compute", "spirv"], ["storage-io", "storage"], ["audio-dsp", "audio"], ["lan-transport", "network"]]);
const accelerators = new Set(["parallel-cpu", "simd-cpu", "fortran", "spirv"]);
const workloads = new Set(["simulation-partition", "world-generation", "ai-inference", "physics-candidate", "projection", "render-derived", "codec-derived", "training-offline"]);
const serviceClasses = new Set(["recovery", "simulation", "audio", "render-critical", "world-streaming", "lan", "background", "offline"]);

function validateResources(value, where) {
  exactKeys(value, resourceKeys, where);
  for (const key of resourceKeys) safeCount(value[key], `${where}.${key}`);
}

function validateRef(value, where) {
  exactKeys(value, ["id", "generation"], where);
  assert(executorIds.has(value.id), `${where}: unknown executor id`);
  positive(value.generation, 0xffffffff, `${where}.generation`);
}

function addFits(left, right, limit, where) {
  for (const key of resourceKeys) {
    const total = left[key] + right[key];
    assert(Number.isSafeInteger(total) && total <= limit[key], `${where}: resource overcommit`);
    left[key] = total;
  }
}

function validateContract(value) {
  exactKeys(value, ["format", "schema_version", "scheduler_instance_id", "policy", "executors", "jobs"], "root");
  assert.equal(value.format, "lattice-hpc-contract/v1", "unknown format");
  assert.equal(value.schema_version, 1, "unknown schema version");
  assert(idPattern.test(value.scheduler_instance_id), "invalid scheduler ID");
  exactKeys(value.policy, ["maximum_active_jobs", "maximum_dependencies", "maximum_dependents", "maximum_candidates", "maximum_executors", "maximum_receipts", "maximum_fair_lanes", "host_budget", "starvation_dispatch_bounds"], "policy");
  assert.deepEqual([value.policy.maximum_active_jobs, value.policy.maximum_dependencies, value.policy.maximum_dependents, value.policy.maximum_candidates, value.policy.maximum_executors, value.policy.maximum_receipts, value.policy.maximum_fair_lanes], [48, 4, 8, 3, 8, 32, 8], "prototype caps changed without schema version");
  assert.deepEqual(value.policy.starvation_dispatch_bounds, [1, 2, 4, 8, 12, 16, 24, 32], "fairness bounds changed without schema version");
  validateResources(value.policy.host_budget, "policy.host_budget");
  assert(Array.isArray(value.executors) && value.executors.length >= 1 && value.executors.length <= 8, "executor cap");
  const registry = new Map();
  for (const [index, executor] of value.executors.entries()) {
    exactKeys(executor, ["ref", "backend", "implementation_digest", "binary_digest", "maximum_workers", "capability_present", "certified", "cpu_parity_passed", "measured_benefit", "quarantined", "measurement_digest", "total_path_p95_ns"], `executors.${index}`);
    validateRef(executor.ref, `executors.${index}.ref`);
    assert.equal(executor.backend, backendFor.get(executor.ref.id), "executor ID/backend mismatch");
    assert(digestPattern.test(executor.implementation_digest) && digestPattern.test(executor.binary_digest), "executor digest required");
    positive(executor.maximum_workers, 1024, "maximum_workers");
    if (executor.backend === "scalar-cpu") assert.equal(executor.maximum_workers, 1, "scalar worker count");
    const key = `${executor.ref.id}:${executor.ref.generation}`;
    assert(!registry.has(key), "duplicate executor generation");
    registry.set(key, executor);
    if (accelerators.has(executor.backend) && !executor.quarantined && executor.capability_present && executor.certified && executor.measured_benefit) {
      assert(executor.cpu_parity_passed, "accelerator missing CPU parity");
      assert(digestPattern.test(executor.measurement_digest ?? ""), "accelerator missing measurement digest");
      positive(executor.total_path_p95_ns, Number.MAX_SAFE_INTEGER, "accelerator total path p95");
    }
  }
  assert(Array.isArray(value.jobs) && value.jobs.length <= 48, "job cap");
  const jobs = new Map();
  for (const [index, job] of value.jobs.entries()) {
    exactKeys(job, ["id", "submission_sequence", "workload", "service_class", "fair_lane", "fair_weight", "deadline_tick", "expected_duration_ns", "reproducibility_key", "input_digest", "output_contract_digest", "work_units", "maximum_batch_units", "cancellation_poll_units", "output_admission", "resources", "parent_lease", "dependencies", "candidates", "scalar_fallback"], `jobs.${index}`);
    assert(idPattern.test(job.id), "invalid job ID");
    assert(!jobs.has(job.id), "duplicate job id");
    jobs.set(job.id, job);
    positive(job.submission_sequence, Number.MAX_SAFE_INTEGER, "submission sequence");
    assert(workloads.has(job.workload) && serviceClasses.has(job.service_class), "unknown workload/service class");
    assert(Number.isSafeInteger(job.fair_lane) && job.fair_lane >= 0 && job.fair_lane < 8, "fair lane cap");
    positive(job.fair_weight, 16, "fair weight");
    if (job.deadline_tick !== null) positive(job.deadline_tick, Number.MAX_SAFE_INTEGER, "deadline");
    positive(job.expected_duration_ns, Number.MAX_SAFE_INTEGER, "duration");
    assert(digestPattern.test(job.reproducibility_key) && digestPattern.test(job.input_digest) && digestPattern.test(job.output_contract_digest), "job digest required");
    positive(job.work_units, 0xffffffff, "work units");
    positive(job.maximum_batch_units, job.work_units, "batch exceeds work");
    positive(job.cancellation_poll_units, job.maximum_batch_units, "cancellation cadence exceeds batch");
    assert(new Set(["derived-consumer", "validated-canonical-candidate"]).has(job.output_admission), "unknown output admission");
    validateResources(job.resources, `jobs.${index}.resources`);
    assert(job.resources.cpu_slots > 0 && job.resources.native_threads > 0, "CPU fallback needs admitted workers");
    assert(job.parent_lease === null || idPattern.test(job.parent_lease), "invalid parent lease");
    assert(Array.isArray(job.dependencies) && job.dependencies.length <= 4 && new Set(job.dependencies).size === job.dependencies.length, "dependency cap/duplicate");
    assert(Array.isArray(job.candidates) && job.candidates.length >= 1 && job.candidates.length <= 3, "candidate cap");
    job.candidates.forEach((ref, candidate) => validateRef(ref, `jobs.${index}.candidates.${candidate}`));
    assert.equal(new Set(job.candidates.map((ref) => `${ref.id}:${ref.generation}`)).size,
      job.candidates.length, "duplicate executor candidate");
    validateRef(job.scalar_fallback, `jobs.${index}.scalar_fallback`);
    const fallback = registry.get(`${job.scalar_fallback.id}:${job.scalar_fallback.generation}`);
    assert(fallback?.backend === "scalar-cpu" && fallback.capability_present && fallback.certified && !fallback.quarantined, "missing usable scalar fallback");
    for (const ref of job.candidates) assert(registry.has(`${ref.id}:${ref.generation}`), "candidate generation not registered");
  }
  const reverseFanout = new Map();
  for (const job of jobs.values()) {
    for (const dependency of job.dependencies) {
      const next = (reverseFanout.get(dependency) ?? 0) + 1;
      assert(next <= value.policy.maximum_dependents, "dependency reverse fan-out exceeds maximum_dependents");
      reverseFanout.set(dependency, next);
    }
  }
  const color = new Map();
  const visit = (id) => {
    if (color.get(id) === 1) fail("job graph cycle");
    if (color.get(id) === 2) return;
    color.set(id, 1);
    const job = jobs.get(id);
    if (job.parent_lease !== null) {
      assert(jobs.has(job.parent_lease) && job.parent_lease !== id, "unknown/self parent lease");
      visit(job.parent_lease);
    }
    for (const dependency of job.dependencies) {
      assert(jobs.has(dependency) && dependency !== id, "unknown/self dependency");
      visit(dependency);
    }
    color.set(id, 2);
  };
  for (const id of jobs.keys()) visit(id);
  const rootUse = Object.fromEntries(resourceKeys.map((key) => [key, 0]));
  const childUse = new Map();
  for (const job of jobs.values()) {
    if (job.parent_lease === null) addFits(rootUse, job.resources, value.policy.host_budget, "host budget");
    else {
      const used = childUse.get(job.parent_lease) ?? Object.fromEntries(resourceKeys.map((key) => [key, 0]));
      addFits(used, job.resources, jobs.get(job.parent_lease).resources, "parent lease");
      childUse.set(job.parent_lease, used);
    }
  }
}

function setMutation(target, dottedPath, mutation) {
  const parts = dottedPath.split(".");
  let cursor = target;
  for (let index = 0; index < parts.length - 1; ++index) cursor = cursor[parts[index]];
  const key = parts.at(-1);
  if (Object.hasOwn(mutation, "copy")) {
    let source = target;
    for (const part of mutation.copy.split(".")) source = source[part];
    cursor[key] = clone(source);
  } else cursor[key] = mutation.value;
}

const schema = readJson(schemaPath);
assert.equal(schema.$schema, "https://json-schema.org/draft/2020-12/schema");
assert.equal(schema.properties.format.const, "lattice-hpc-contract/v1");
assert.equal(schema.properties.policy.properties.maximum_active_jobs.const, 48);
assert.equal(schema.properties.jobs.maxItems, 48);
validateContract(readJson(validPath));

for (const name of fs.readdirSync(fixtureDir).filter((value) => value.startsWith("hostile-")).sort()) {
  const hostile = readJson(path.join(fixtureDir, name));
  const candidate = clone(readJson(path.join(fixtureDir, hostile.base)));
  setMutation(candidate, hostile.mutation.path, hostile.mutation);
  for (const mutation of hostile.also ?? []) setMutation(candidate, mutation.path, mutation);
  assert.throws(() => validateContract(candidate), new RegExp(hostile.expected_error, "i"), `${name} must reject`);
}

const study = readJson(studyPath);
assert.equal(study.format, "lattice-hpc-study-record/v1");
assert.equal(study.inventory_state, "dirty");
assert.equal(study.disposition, "quarantined");
assert.equal(study.license_state, "requires-file-classification");
const observedHead = execFileSync("git", ["-C", study.repository, "rev-parse", "HEAD"], {encoding: "utf8"}).trim();
assert.equal(observedHead, study.revision, "study revision drift");
for (const entry of [...study.files, ...study.license_evidence]) {
  const absolute = path.join(study.repository, entry.path);
  assert(fs.statSync(absolute).isFile(), `missing study evidence: ${entry.path}`);
  assert.equal(digest(absolute), entry.sha256, `study digest drift: ${entry.path}`);
  const status = execFileSync("git", ["-C", study.repository, "status", "--porcelain=v1", "--", entry.path], {encoding: "utf8"}).trim();
  const observedState = status.startsWith("??") ? "untracked" : status === "" ? "clean" : "modified";
  assert.equal(observedState, entry.state, `study state drift: ${entry.path}`);
}

const architecture = fs.readFileSync(path.join(root, "docs/architecture/lattice-hpc.md"), "utf8");
const provenance = fs.readFileSync(path.join(root, "docs/provenance/hpc-clean-room.md"), "utf8");
for (const reference of ["schemas/hpc/lattice-hpc-contract-v1.schema.json", "docs/provenance/hpc-clean-room.md", "schemas/hpc/new-horizons-study-record-v1.json"]) {
  assert(architecture.includes(reference) || provenance.includes(reference), `missing document reference: ${reference}`);
  assert(fs.existsSync(path.join(root, reference)), `broken document reference: ${reference}`);
}
assert(provenance.includes(study.revision), "provenance document revision mismatch");
for (const entry of study.files) assert(provenance.includes(entry.sha256), `provenance document missing digest: ${entry.path}`);

console.log("Lattice HPC contract, hostile fixtures, links, and study provenance passed");
