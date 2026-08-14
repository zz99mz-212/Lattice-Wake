# Deterministic content cooker

This dependency-free Node tool is the sole source-to-`LTC1` producer candidate
for the current bounded D4 catalog, pending root packaging admission. The JSON
catalog and localization file remain authoring authorities. The normative
semantic validator is supplied and hashed by the build integration; the cooker
also enforces the structural schema's closed root and presentation objects. It
derives every native semantic bit from authored predicates and never accepts a
native bit field from JSON.

The payload is the existing native catalog's explicit little-endian canonical
encoding. Entries and typed references are sorted by stable identity, so JSON
object/member and collection order cannot change gameplay-facing bytes. The
reader in `native/src/content/cooker` re-admits the decoded candidate and
requires byte-for-byte canonical re-encoding before publication.

Publication is crash-safe without treating two filenames as a transaction:
the SHA-256-named `objects/*.ltc` payload is written and synchronized first,
then `catalog.receipt.json` is atomically replaced as the only head. An orphan
object is inert. The receipt binds raw and semantic source digests,
localization references, origin/license pins, derived predicates, performance
cost declarations, generation ancestry, full cooked SHA-256, and the native
FNV-1a-64 identity aid.

The receipt defines `N` as bounded validated JSON nodes and `R` as typed
stable-identity references. Parsing/validation/reference discovery is linear
in those units; stable entry/reference indexes add the advertised
`O(N log N + R)` upper bound. Current limits are 1 MiB and 100,000 nodes per
source document, 96 entries, 32 references per entry, and 64 KiB cooked bytes.

Example (write the output directory outside authoring trees):

```sh
node tools/content-cooker/src/cli.mjs \
  --catalog data/content/v1/slice_d4/catalog.json \
  --localization data/content/v1/slice_d4/localization/en-US.json \
  --validator tests/content/validate-d4-content.mjs \
  --output-dir /tmp/latticewake-d4-content
```

For generation two and later, pass the immediately preceding
`catalog.receipt.json` with `--parent-receipt`. Runtime file I/O and receipt
SHA-256 verification remain platform integration responsibilities; the native
reader intentionally accepts only an in-memory bounded span and owns no global
or simulation state.
