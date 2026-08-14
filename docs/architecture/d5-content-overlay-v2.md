# D5 content overlay v2

## Purpose and authority

Overlay v2 is an immutable, additive D5 content-admission foundation. Its only
consumer is the future content integration seam. It is not yet wired into the
simulation, D5 cutover, world generation, encounters, save/replay, public ABI,
or C# presentation; those authorities remain unchanged.

The overlay makes x5 operational as `causal-phase`. It supplies two distinct
route choices, a recovery fountain, two Wayfarer champions, one Echo, a
finite-phase boss, two seasons, and exactly two explicit aftermath choices.
The content expresses original Latticewake identity and does not accept
restricted legacy public identities.

## Parent provenance and immutable transport

`D4ParentEvidence` contains fixed-size canonical D4 bytes and a pin of their
generation, FNV-1a-64 digest, and byte length. Admission independently
re-encodes the supplied already-admitted D4 catalog and requires exact byte
equality. The D5 receipt carries the parent evidence beside bounded canonical
little-endian overlay bytes, while the overlay canonical header binds the
parent generation/digest/size. This prevents a similarly shaped or merely
same-generation parent from being substituted.

`cook_d5_overlay_receipt` is an offline cooker/test seam. It can create a
receipt only from an admitted D4 catalog. `load_d5_overlay_receipt` is an
in-memory, fixed-size loader with no JSON parser and no dynamic allocation. It
checks receipt generation, overlay size and digest, parent metadata and bytes,
canonical decoding/re-encoding, then repeats overlay admission before
publication.

## Admission rules

- At most 96 entries and 16 references per entry; canonical overlay bytes are
  capped at 64 KiB. Work is O(entries + references), with fixed arrays only.
- Every entry has a stable original identity and an origin. Unknown categories,
  malformed or restricted identities, dirty unused storage, duplicate IDs, and
  unresolved or wrong-category references fail closed.
- D5 requires axes `x1` through `x5`, dimension five, and `causal-phase`
  semantics. A D4 parent must be admitted, exact, and bounded.
- Worlds require D5 and seasonal semantics; tells require redundant
  accessibility semantics. Champions, Echoes, and bosses require tell,
  counterplay, deterministic fallback, and bounded-AI declarations.
- Each of the two routes requires a visible accessible preview and fallback;
  the boss references an admitted route. Both aftermath choices must be
  explicit and bind the boss and faction. Fountains require both a tell and a
  fallback.

## Status and integration seam

This is E1 focused contract evidence only. It does not prove player reach,
content cooking on disk, a signed package, legal clearance, or D5 runtime
consumption. Root may add `overlay_v2.cpp` and `d5_receipt_loader.cpp` to the
content library and their two tests to CMake after reviewing this seam. The
future integrator must pass the same admitted D4 catalog used by cutover and
must retain the receipt identity in any save/replay/content binding contract.
