# Clean-export candidate planner

This tool is intentionally not an exporter. It reads a v1 private ledger,
walks declared candidate roots with bounded resources, and atomically writes a
deterministic validation output only after all checks pass.

```bash
node tools/clean-export/plan.mjs --source-root . --ledger private-ledger.json --output candidate-plan.json
```

The output is safe to carry forward for review: it excludes private absolute
paths and contains only stable origin IDs, public destination paths, digests,
and admission classes. Its receipt binds the schema, private ledger manifest,
validator source, identity policy, deny-hash set, and candidate output manifest.
It neither creates a destination repository nor copies any candidate bytes.

`bootstrap.mjs` inventories the declared candidate roots into a **private,
provisional** ledger under `docs/clean-room/ledger/`. It excludes build/cache
directories, generated binaries, and quarantine, rejects untracked source by
default, and leaves every record pending human review. Its bounded summary has
counts and digests only. An optional root-owned reviewed overlay may promote
records that still bind the provisional path, digest, and C.2 attestation.

After the reviewed ledger and plan validate, `materialize.mjs` can create an
exact new source-candidate directory:

```bash
node tools/clean-export/materialize.mjs \
  --source-root . \
  --plan candidate-plan.json \
  --target /an/existing/parent/new-latticewake-source
node tools/clean-export/materialize.mjs \
  --verify-target /an/existing/parent/new-latticewake-source
```

The target must not already exist and must be outside the worksite. The tool
validates the plan digest and all source bytes before creating a sibling
staging directory, normalizes source modes to `0644` or `0755`, writes a
content-addressed `CLEAN_EXPORT_RECEIPT.json`, and atomically renames the tree
into place. Verification rejects missing, extra, changed, linked, or
mode-changed files. The materialized tree remains a source candidate: the
receipt explicitly grants no legal clearance, package approval, publication,
or release readiness. Its public SHA-256 digests provide reproducible integrity
checks, not signer identity or cryptographic authorization; a trusted review
boundary must authenticate the receipt before using it as release evidence.
