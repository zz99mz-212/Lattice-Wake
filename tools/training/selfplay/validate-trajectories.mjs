#!/usr/bin/env node

import { readFile } from "node:fs/promises";
import { pathToFileURL } from "node:url";

export const TRAJECTORY_SCHEMA_VERSION = 1;
export const MAXIMUM_RECORDS = 4096;
export const MAXIMUM_CHUNK_RECORDS = 64;
export const MAXIMUM_LINE_BYTES = 16 * 1024;
export const MAXIMUM_LEGAL_INTENTS = 16;

const MASK_64 = (1n << 64n) - 1n;
const FNV_OFFSET = 14695981039346656037n;
const FNV_PRIME = 1099511628211n;

function fail(line, message) {
  throw new Error(`line ${line}: ${message}`);
}

function exactKeys(value, expected, line, label) {
  if (value === null || typeof value !== "object" || Array.isArray(value)) {
    fail(line, `${label} must be an object`);
  }
  const actual = Object.keys(value).sort();
  const wanted = [...expected].sort();
  if (actual.length !== wanted.length || actual.some((key, index) => key !== wanted[index])) {
    fail(line, `${label} has missing or unknown fields`);
  }
}

function positiveDecimal(value, line, label) {
  if (typeof value !== "string" || !/^[1-9][0-9]*$/.test(value)) {
    fail(line, `${label} must be a positive decimal string`);
  }
  const parsed = BigInt(value);
  if (parsed > MASK_64) fail(line, `${label} exceeds uint64`);
  return parsed;
}

function signedDecimal(value, line, label) {
  if (typeof value !== "string" || !/^-?(0|[1-9][0-9]*)$/.test(value)) {
    fail(line, `${label} must be a canonical signed decimal string`);
  }
  const parsed = BigInt(value);
  if (parsed < -(1n << 63n) || parsed > (1n << 63n) - 1n) {
    fail(line, `${label} exceeds int64`);
  }
  return parsed;
}

function digest(value, line, label) {
  if (typeof value !== "string" || !/^[0-9a-f]{16}$/.test(value) || value === "0000000000000000") {
    fail(line, `${label} must be a non-zero lowercase 64-bit hex digest`);
  }
  return value;
}

function integer(value, minimum, maximum, line, label) {
  if (!Number.isSafeInteger(value) || value < minimum || value > maximum) {
    fail(line, `${label} must be an integer in [${minimum}, ${maximum}]`);
  }
  return value;
}

function boolean(value, line, label) {
  if (typeof value !== "boolean") fail(line, `${label} must be boolean`);
  return value;
}

function mix64(input) {
  let value = (input + 0x9e3779b97f4a7c15n) & MASK_64;
  value = ((value ^ (value >> 30n)) * 0xbf58476d1ce4e5b9n) & MASK_64;
  value = ((value ^ (value >> 27n)) * 0x94d049bb133111ebn) & MASK_64;
  return (value ^ (value >> 31n)) & MASK_64;
}

function rotateLeft64(value, amount) {
  const shift = BigInt(amount);
  return ((value << shift) | (value >> (64n - shift))) & MASK_64;
}

function fnvText(values) {
  let state = FNV_OFFSET;
  for (const value of values) {
    for (const byte of new TextEncoder().encode(value)) {
      state ^= BigInt(byte);
      state = (state * FNV_PRIME) & MASK_64;
    }
  }
  return state.toString(16).padStart(16, "0");
}

function parseRecord(value, line) {
  exactKeys(value, [
    "schema_version", "episode_id", "episode_seed", "tick",
    "sequence_in_episode", "identity", "curriculum", "provenance",
    "authority", "legal_intents", "selected_legal_intent",
    "reward_contract_digest", "reward_microunits", "record_digest",
  ], line, "trajectory");
  if (value.schema_version !== TRAJECTORY_SCHEMA_VERSION) {
    fail(line, "unsupported trajectory schema_version");
  }
  const episodeId = positiveDecimal(value.episode_id, line, "episode_id");
  const episodeSeed = positiveDecimal(value.episode_seed, line, "episode_seed");
  positiveDecimal(value.tick, line, "tick");
  integer(value.sequence_in_episode, 0, 0xffffffff, line, "sequence_in_episode");

  exactKeys(value.identity, ["content_id_digest", "content_generation",
    "policy_contract_digest", "actor_class"], line, "identity");
  digest(value.identity.content_id_digest, line, "identity.content_id_digest");
  positiveDecimal(value.identity.content_generation, line, "identity.content_generation");
  digest(value.identity.policy_contract_digest, line, "identity.policy_contract_digest");
  if (!["allied_champion", "ghost", "enemy_champion", "boss"].includes(value.identity.actor_class)) {
    fail(line, "identity.actor_class is unknown");
  }

  exactKeys(value.curriculum, ["dimension_count", "active_axis_mask", "boundary",
    "team_size", "adversarial_flags", "world_identity_digest",
    "world_law_digest", "climate_manifest_digest", "ability_kit_digest",
    "difficulty"], line, "curriculum");
  const dimensions = integer(value.curriculum.dimension_count, 4, 12, line,
    "curriculum.dimension_count");
  const axisMask = integer(value.curriculum.active_axis_mask, 1, 0xfff, line,
    "curriculum.active_axis_mask");
  if ((axisMask & ~((1 << dimensions) - 1)) !== 0) {
    fail(line, "curriculum.active_axis_mask exceeds declared dimensions");
  }
  if (!["closed", "portal", "seam", "mixed"].includes(value.curriculum.boundary)) {
    fail(line, "curriculum.boundary is unknown");
  }
  integer(value.curriculum.team_size, 1, 16, line, "curriculum.team_size");
  integer(value.curriculum.adversarial_flags, 0, 63, line,
    "curriculum.adversarial_flags");
  for (const field of ["world_identity_digest", "world_law_digest",
    "climate_manifest_digest", "ability_kit_digest"]) {
    digest(value.curriculum[field], line, `curriculum.${field}`);
  }
  exactKeys(value.curriculum.difficulty, ["observation_horizon_units",
    "decision_cadence_ticks", "planning_depth", "coordination_units",
    "player_skill_cohort"], line, "curriculum.difficulty");
  integer(value.curriculum.difficulty.observation_horizon_units, 1, 0xffffffff,
    line, "curriculum.difficulty.observation_horizon_units");
  integer(value.curriculum.difficulty.decision_cadence_ticks, 1, 0xffffffff,
    line, "curriculum.difficulty.decision_cadence_ticks");
  integer(value.curriculum.difficulty.planning_depth, 1, 0xffffffff,
    line, "curriculum.difficulty.planning_depth");
  integer(value.curriculum.difficulty.coordination_units, 0, 1000,
    line, "curriculum.difficulty.coordination_units");
  integer(value.curriculum.difficulty.player_skill_cohort, 0, 15,
    line, "curriculum.difficulty.player_skill_cohort");

  exactKeys(value.provenance, ["source_artifact_digest", "source_license_digest",
    "generator_build_digest", "replay_verifier_digest", "privacy_policy_digest",
    "consent_receipt_digest", "license_class", "rights_cleared", "private_player_data",
    "network_source", "poison_scan_passed"], line, "provenance");
  for (const field of ["source_artifact_digest", "source_license_digest",
    "generator_build_digest", "replay_verifier_digest"]) {
    digest(value.provenance[field], line, `provenance.${field}`);
  }
  for (const field of ["privacy_policy_digest", "consent_receipt_digest"]) {
    if (typeof value.provenance[field] !== "string" ||
        !/^[0-9a-f]{16}$/.test(value.provenance[field])) {
      fail(line, `provenance.${field} must be a lowercase 64-bit hex digest`);
    }
  }
  if (!["project_generated", "first_party", "approved_third_party"].includes(
    value.provenance.license_class)) fail(line, "provenance.license_class is unknown");
  for (const field of ["rights_cleared", "private_player_data",
    "network_source", "poison_scan_passed"]) {
    boolean(value.provenance[field], line, `provenance.${field}`);
  }
  if (!value.provenance.rights_cleared || value.provenance.network_source) {
    fail(line, "provenance is not offline and rights-cleared");
  }
  if (!value.provenance.poison_scan_passed) fail(line, "poison scan did not pass");
  if (value.provenance.private_player_data &&
      (value.provenance.privacy_policy_digest === "0000000000000000" ||
       value.provenance.consent_receipt_digest === "0000000000000000")) {
    fail(line, "private player data has no privacy policy and consent receipt");
  }

  exactKeys(value.authority, ["replay_schema_version", "observation_schema_version",
    "intent_schema_version", "replay_digest", "observation_digest",
    "canonical_checkpoint_digest", "legal_catalog_digest", "observation_bytes",
    "observed_record_count", "replay_verified", "checkpoint_verified",
    "admitted_local_only", "future_state_absent", "hidden_state_absent",
    "secret_rng_absent", "presentation_data_absent"], line, "authority");
  for (const field of ["replay_schema_version", "observation_schema_version",
    "intent_schema_version"]) integer(value.authority[field], 1, 0xffffffff, line,
      `authority.${field}`);
  for (const field of ["replay_digest", "observation_digest",
    "canonical_checkpoint_digest", "legal_catalog_digest"]) {
    digest(value.authority[field], line, `authority.${field}`);
  }
  integer(value.authority.observation_bytes, 1, 4096, line,
    "authority.observation_bytes");
  integer(value.authority.observed_record_count, 0, 40, line,
    "authority.observed_record_count");
  for (const field of ["replay_verified", "checkpoint_verified",
    "admitted_local_only", "future_state_absent", "hidden_state_absent",
    "secret_rng_absent", "presentation_data_absent"]) {
    if (!boolean(value.authority[field], line, `authority.${field}`)) {
      fail(line, `authority.${field} must be true`);
    }
  }

  if (!Array.isArray(value.legal_intents) || value.legal_intents.length < 1 ||
      value.legal_intents.length > MAXIMUM_LEGAL_INTENTS) {
    fail(line, "legal_intents exceeds bounded catalog");
  }
  let previousIntent = 0n;
  for (const [index, intent] of value.legal_intents.entries()) {
    exactKeys(intent, ["intent_id", "intent_digest"], line,
      `legal_intents[${index}]`);
    const id = positiveDecimal(intent.intent_id, line,
      `legal_intents[${index}].intent_id`);
    if (id <= previousIntent) fail(line, "legal intent IDs must increase strictly");
    previousIntent = id;
    digest(intent.intent_digest, line, `legal_intents[${index}].intent_digest`);
  }
  integer(value.selected_legal_intent, 0, value.legal_intents.length - 1, line,
    "selected_legal_intent");
  digest(value.reward_contract_digest, line, "reward_contract_digest");
  signedDecimal(value.reward_microunits, line, "reward_microunits");
  digest(value.record_digest, line, "record_digest");
  return { value, line, episodeId, episodeSeed };
}

function deriveSplit(record, options) {
  if (options.holdoutWorldDigests.has(record.value.curriculum.world_identity_digest) ||
      options.holdoutSourceDigests.has(record.value.provenance.source_artifact_digest)) {
    return "holdout";
  }
  const bucket = Number(mix64(options.masterSeed ^ record.episodeId ^
    rotateLeft64(record.episodeSeed, 29)) % 10000n);
  if (bucket < options.weights.training) return "training";
  if (bucket < options.weights.training + options.weights.validation) return "validation";
  if (bucket < options.weights.training + options.weights.validation +
      options.weights.evaluation) return "evaluation";
  return "holdout";
}

export function validateTrajectoryJsonl(text, suppliedOptions = {}) {
  if (typeof text !== "string") throw new TypeError("trajectory input must be text");
  const options = {
    masterSeed: BigInt(suppliedOptions.masterSeed ?? 1),
    maximumRecords: suppliedOptions.maximumRecords ?? MAXIMUM_RECORDS,
    chunkRecords: suppliedOptions.chunkRecords ?? 32,
    maximumWorkUnits: BigInt(suppliedOptions.maximumWorkUnits ?? 1_000_000),
    cancelAfterWorkUnits: suppliedOptions.cancelAfterWorkUnits === undefined
      ? null : BigInt(suppliedOptions.cancelAfterWorkUnits),
    cancellationPollWorkUnits: BigInt(suppliedOptions.cancellationPollWorkUnits ?? 1),
    weights: suppliedOptions.weights ?? {
      training: 7000, validation: 1500, evaluation: 1000, holdout: 500,
    },
    holdoutWorldDigests: new Set(suppliedOptions.holdoutWorldDigests ?? []),
    holdoutSourceDigests: new Set(suppliedOptions.holdoutSourceDigests ?? []),
  };
  if (options.masterSeed <= 0n || options.masterSeed > MASK_64 ||
      !Number.isSafeInteger(options.maximumRecords) || options.maximumRecords < 1 ||
      options.maximumRecords > MAXIMUM_RECORDS || !Number.isSafeInteger(options.chunkRecords) ||
      options.chunkRecords < 1 || options.chunkRecords > MAXIMUM_CHUNK_RECORDS ||
      options.chunkRecords > options.maximumRecords || options.maximumWorkUnits < 1n ||
      options.cancellationPollWorkUnits < 1n) {
    throw new Error("invalid bounded validator configuration");
  }
  const weightValues = Object.values(options.weights);
  if (Object.keys(options.weights).sort().join(",") !==
      "evaluation,holdout,training,validation" ||
      weightValues.some((weight) => !Number.isInteger(weight) || weight <= 0) ||
      weightValues.reduce((sum, weight) => sum + weight, 0) !== 10000) {
    throw new Error("split weights must be positive integers summing to 10000");
  }

  const records = [];
  const digests = new Set();
  const episodes = new Map();
  let workUnits = 0n;
  const rawLines = text.split(/\r?\n/);
  for (let index = 0; index < rawLines.length; index += 1) {
    const raw = rawLines[index];
    if (raw.trim() === "") continue;
    const line = index + 1;
    if (Buffer.byteLength(raw, "utf8") > MAXIMUM_LINE_BYTES) {
      fail(line, "record exceeds maximum encoded line bytes");
    }
    if (records.length >= options.maximumRecords) fail(line, "record cap exceeded");
    let value;
    try { value = JSON.parse(raw); } catch { fail(line, "invalid JSON"); }
    const parsed = parseRecord(value, line);
    const units = 24n + BigInt(value.legal_intents.length);
    const next = workUnits + units;
    if (next > options.maximumWorkUnits) fail(line, "work-unit cap exceeded");
    if (options.cancelAfterWorkUnits !== null) {
      const threshold = options.cancelAfterWorkUnits;
      const remainder = threshold % options.cancellationPollWorkUnits;
      const checkpoint = remainder === 0n ? threshold : threshold +
        options.cancellationPollWorkUnits - remainder;
      if (checkpoint >= threshold && checkpoint <= next) fail(line, "cancelled");
    }
    workUnits = next;
    if (digests.has(value.record_digest)) fail(line, "duplicate record_digest");
    digests.add(value.record_digest);
    const split = deriveSplit(parsed, options);
    const prior = episodes.get(value.episode_id);
    if (prior) {
      if (prior.seed !== value.episode_seed || prior.split !== split ||
          prior.replayDigest !== value.authority.replay_digest ||
          prior.worldDigest !== value.curriculum.world_identity_digest ||
          prior.contentDigest !== value.identity.content_id_digest) {
        fail(line, "episode crosses seed, authority, identity, world, or split boundary");
      }
      if (value.sequence_in_episode !== prior.sequence + 1) {
        fail(line, "episode sequence is not contiguous");
      }
      prior.sequence = value.sequence_in_episode;
    } else {
      episodes.set(value.episode_id, {
        seed: value.episode_seed, split, sequence: value.sequence_in_episode,
        replayDigest: value.authority.replay_digest,
        worldDigest: value.curriculum.world_identity_digest,
        contentDigest: value.identity.content_id_digest,
      });
    }
    records.push({ value, split });
  }
  records.sort((left, right) => {
    const splitOrder = ["training", "validation", "evaluation", "holdout"];
    const split = splitOrder.indexOf(left.split) - splitOrder.indexOf(right.split);
    if (split !== 0) return split;
    const episode = BigInt(left.value.episode_id) - BigInt(right.value.episode_id);
    if (episode !== 0n) return episode < 0n ? -1 : 1;
    if (left.value.sequence_in_episode !== right.value.sequence_in_episode) {
      return left.value.sequence_in_episode - right.value.sequence_in_episode;
    }
    return left.value.record_digest.localeCompare(right.value.record_digest);
  });
  if (records.length === 0) throw new Error("dataset contains no records");
  const counts = { training: 0, validation: 0, evaluation: 0, holdout: 0 };
  for (const record of records) counts[record.split] += 1;
  return {
    schema_version: TRAJECTORY_SCHEMA_VERSION,
    scalar_cpu_preflight: true,
    native_digest_verified: false,
    records: records.length,
    chunks: Math.ceil(records.length / options.chunkRecords),
    work_units: workUnits.toString(),
    split_counts: counts,
    canonical_record_digests: records.map((record) => record.value.record_digest),
    preflight_digest: fnvText(records.map((record) => record.value.record_digest)),
  };
}

async function main() {
  const [, , input, masterSeed = "1"] = process.argv;
  if (!input) throw new Error("usage: validate-trajectories.mjs <jsonl> [master-seed]");
  const result = validateTrajectoryJsonl(await readFile(input, "utf8"), { masterSeed });
  process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  main().catch((error) => {
    process.stderr.write(`${error.message}\n`);
    process.exitCode = 1;
  });
}
