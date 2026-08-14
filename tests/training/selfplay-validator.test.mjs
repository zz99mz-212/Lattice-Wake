import assert from "node:assert/strict";
import test from "node:test";

import {
  validateTrajectoryJsonl,
} from "../../tools/training/selfplay/validate-trajectories.mjs";

function validRecord(episode = 1, sequence = 0, suffix = 1) {
  const hex = (value) => BigInt(value).toString(16).padStart(16, "0");
  return {
    schema_version: 1,
    episode_id: String(episode),
    episode_seed: String(100 + episode),
    tick: String(1000 + sequence),
    sequence_in_episode: sequence,
    identity: {
      content_id_digest: hex(200 + suffix),
      content_generation: "1",
      policy_contract_digest: hex(201),
      actor_class: "ghost",
    },
    curriculum: {
      dimension_count: 4,
      active_axis_mask: 15,
      boundary: "mixed",
      team_size: 2,
      adversarial_flags: 37,
      world_identity_digest: hex(300 + episode),
      world_law_digest: hex(301),
      climate_manifest_digest: hex(302),
      ability_kit_digest: hex(303),
      difficulty: {
        observation_horizon_units: 20,
        decision_cadence_ticks: 2,
        planning_depth: 3,
        coordination_units: 500,
        player_skill_cohort: 4,
      },
    },
    provenance: {
      source_artifact_digest: hex(400 + episode),
      source_license_digest: hex(401),
      generator_build_digest: hex(402),
      replay_verifier_digest: hex(403),
      privacy_policy_digest: hex(0),
      consent_receipt_digest: hex(0),
      license_class: "project_generated",
      rights_cleared: true,
      private_player_data: false,
      network_source: false,
      poison_scan_passed: true,
    },
    authority: {
      replay_schema_version: 1,
      observation_schema_version: 1,
      intent_schema_version: 1,
      replay_digest: hex(500 + episode),
      observation_digest: hex(510 + suffix),
      canonical_checkpoint_digest: hex(520 + suffix),
      legal_catalog_digest: hex(530 + suffix),
      observation_bytes: 512,
      observed_record_count: 8,
      replay_verified: true,
      checkpoint_verified: true,
      admitted_local_only: true,
      future_state_absent: true,
      hidden_state_absent: true,
      secret_rng_absent: true,
      presentation_data_absent: true,
    },
    legal_intents: [
      { intent_id: "10", intent_digest: hex(600) },
      { intent_id: "20", intent_digest: hex(601) },
    ],
    selected_legal_intent: 1,
    reward_contract_digest: hex(700),
    reward_microunits: "-50",
    record_digest: hex(800 + suffix),
  };
}

const jsonl = (...records) => records.map((record) => JSON.stringify(record)).join("\n");

test("preflight canonicalizes record order and split receipts reproducibly", () => {
  const a = validRecord(10, 0, 1);
  const b = validRecord(20, 0, 2);
  const c = validRecord(30, 0, 3);
  const left = validateTrajectoryJsonl(jsonl(a, b, c), { masterSeed: 91 });
  const right = validateTrajectoryJsonl(jsonl(c, a, b), { masterSeed: 91 });
  assert.deepEqual(left.canonical_record_digests, right.canonical_record_digests);
  assert.deepEqual(left.split_counts, right.split_counts);
  assert.equal(left.preflight_digest, right.preflight_digest);
  assert.equal(left.scalar_cpu_preflight, true);
  assert.equal(left.native_digest_verified, false);
});

test("strict schema, duplicate, hidden-state, poison, and legal-label controls reject", () => {
  const unknown = validRecord();
  unknown.unexpected = true;
  assert.throws(() => validateTrajectoryJsonl(jsonl(unknown)), /missing or unknown/);

  const duplicate = validRecord();
  assert.throws(() => validateTrajectoryJsonl(jsonl(duplicate, duplicate)),
    /duplicate record_digest/);

  const hidden = validRecord();
  hidden.authority.hidden_state_absent = false;
  assert.throws(() => validateTrajectoryJsonl(jsonl(hidden)),
    /hidden_state_absent must be true/);

  const poison = validRecord();
  poison.provenance.poison_scan_passed = false;
  assert.throws(() => validateTrajectoryJsonl(jsonl(poison)), /poison scan/);

  const illegal = validRecord();
  illegal.legal_intents[1].intent_id = "10";
  assert.throws(() => validateTrajectoryJsonl(jsonl(illegal)),
    /intent IDs must increase/);
});

test("privacy, resource, cancellation, and episode order controls reject", () => {
  assert.throws(() => validateTrajectoryJsonl(""), /no records/);

  const privateRecord = validRecord();
  privateRecord.provenance.private_player_data = true;
  assert.throws(() => validateTrajectoryJsonl(jsonl(privateRecord)), /consent/);
  privateRecord.provenance.privacy_policy_digest = "0000000000000ca1";
  privateRecord.provenance.consent_receipt_digest = "0000000000000ca2";
  assert.equal(validateTrajectoryJsonl(jsonl(privateRecord)).records, 1);

  assert.throws(() => validateTrajectoryJsonl(
    jsonl(validRecord(1, 0, 1), validRecord(2, 0, 2)),
    { maximumRecords: 1, chunkRecords: 1 }),
  /record cap exceeded/);

  assert.throws(() => validateTrajectoryJsonl(jsonl(validRecord()), {
    cancelAfterWorkUnits: 1,
    cancellationPollWorkUnits: 1,
  }), /cancelled/);

  const first = validRecord(8, 4, 1);
  const gap = validRecord(8, 6, 1);
  gap.record_digest = "0000000000000bee";
  assert.throws(() => validateTrajectoryJsonl(jsonl(first, gap)),
    /sequence is not contiguous/);
});

test("pinned sources stay in holdout and cannot share an episode with training", () => {
  const pinned = validRecord(70, 0, 1);
  const next = validRecord(70, 1, 2);
  next.curriculum.world_identity_digest = "0000000000000abc";
  next.provenance.source_artifact_digest = "0000000000000abd";
  const options = {
    masterSeed: 1,
    holdoutWorldDigests: [pinned.curriculum.world_identity_digest],
    weights: { training: 9997, validation: 1, evaluation: 1, holdout: 1 },
  };
  assert.throws(() => validateTrajectoryJsonl(jsonl(pinned, next), options),
    /episode crosses seed, authority, identity, world, or split boundary/);
});

test("future dimensions and declared adversarial curriculum remain bounded", () => {
  const d12 = validRecord(90, 0, 9);
  d12.curriculum.dimension_count = 12;
  d12.curriculum.active_axis_mask = 0xfff;
  d12.curriculum.adversarial_flags = 63;
  assert.equal(validateTrajectoryJsonl(jsonl(d12)).records, 1);

  const unknownFlag = validRecord(91, 0, 10);
  unknownFlag.curriculum.adversarial_flags = 64;
  assert.throws(() => validateTrajectoryJsonl(jsonl(unknownFlag)), /adversarial_flags/);
});
