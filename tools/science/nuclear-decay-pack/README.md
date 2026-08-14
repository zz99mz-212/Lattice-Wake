# Nuclear decay subset cooker

This is an offline, deterministic cooker for the bounded `isotope_decay_contract_v1`
data boundary. It intentionally accepts only the test-authored
`NDECAY-LEXICAL-V1` envelope. It is not a complete ENSDF or NUBASE parser and
does not download, embed, or infer third-party source data.

The envelope has one `FORMAT` line, one `SOURCE` line, `RECORD` lines, optional
`MODE` and `EMISSION` lines, and optional retained `CONFLICT` lines. Field names
are case-insensitive; values are strict and units are converted exactly to
attoseconds or nano-electron-volts. A source with a non-exact conversion,
unknown field/unit, missing daughter, fission mode, forged receipt, or
incomplete legal decision is rejected. Unresolved conflicts are retained in a
proposal output; a future trusted-admission path must resolve them before
runtime admission.

`cookSubset()` produces canonical JSON plus a SHA-256 cook receipt. It keeps
source, legal, parser, review, record, branch-normalization, and pack digests;
retains asymmetric uncertainty magnitudes and operators; keeps relative
emission intensity separate from normalized branch probability; and marks every
pack as an incomplete subset. Public calls are explicitly `proposal-only`.
Self-hashed receipts do not authorize a pack: approved legal/review receipts
require a private trusted external-review capability, which has no exported
minting constructor. Unresolved parser or cross-source conflicts are retained
verbatim in canonical `opinions` entries and block runtime admission. The output is metadata for a later
runtime adapter, not runtime simulation state.

The fixture under `tests/physics/nuclear/fixtures/` is synthetic and does not
represent evaluated physical values. A future upstream adapter may translate a
pinned ENSDF/NUBASE source into this envelope only after source-specific legal
review and a separate review receipt.

Focused gate:

```text
node --test tests/physics/nuclear/decay_pack.test.mjs
```

The integration owner can add the test to the native CTest graph without making
the native decay library depend on Node. The proposed hunk is recorded in the
handoff rather than applied here because the shared CMake file is outside this
assignment.
