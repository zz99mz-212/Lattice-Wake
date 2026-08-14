# D4 receipt-to-live bootstrap v6

`interop/bootstrap_v6.*` is the production composition candidate between the
installed content package and the authoritative native `Simulation`.

1. `load_catalog_receipt` descriptor-loads `catalog.receipt.json` and its
   address-bound LTC1 object. It rejects links, writable or stale files,
   SHA-256/FNV disagreement, malformed LTC1, and noncanonical catalog output.
2. v6 pins the current D4 content contract to generation 1, digest
   `68db9e8b8671df5b`, 10,109 canonical bytes, and 67 catalog identities
   represented by 66 authored arrays. No caller supplies catalog entry IDs,
   kit IDs, or a content head.
3. The caller supplies an owned `ClimateManifestSpec` and at most four copied
   weather events. The factory rebuilds the immutable manifest, gives the
   temporary event span only to `make_d4_bootstrap`, and pins an explicit
   proposal universe tick. No wall clock, pointer, renderer, or device value
   participates in admission.
4. A successful candidate owns the admitted catalog, immutable climate
   manifest, weather storage, and `D4BootstrapResult`. Its only live factory
   calls `make_d4_bootstrap_simulation`, which copies the setup into the sole
   native simulation before return. The candidate is then consumed.

The v6 C header exports only a plain-data handoff receipt. It deliberately
does not expose `Simulation` or create a second handle table. `arena_simulation`
currently owns the sole process-local generation-tagged registry privately in
`simulation_c_api.cpp`. Root integration needs one append-only C++-internal
hook owned by that file, conceptually:

```cpp
arena_result publish_bootstrapped_simulation_v6(
    latticewake::sim::Simulation&& simulation,
    arena_simulation_handle* out_handle) noexcept;
```

The hook must lock the existing registry, allocate a `HandleRecord` from the
moved simulation only after a free slot is found, and write `out_handle` only
after successful construction. It must preserve the existing destroy/stale
generation rules. Do not add a registry in `bootstrap_v6.cpp`.

With that hook linked, production composition calls
`publish_d4_bootstrap_candidate_v6`. It builds a private `Simulation` from the
validated candidate, passes it to the existing registry, and marks the
candidate consumed only after the registry has published a handle. A registry
failure therefore leaves the caller's output handle unchanged and does not
publish partial bootstrap state.

`Candidate` is an owning native C++ composition object, not a C ABI handle:
its allocation and destruction are ordinary C++ RAII, and callers must
serialize use of each instance. The factory makes no callbacks and creates no
threads. The C handoff is caller-owned copied bytes, naturally aligned, and
valid only for the duration chosen by that caller; it has no deallocation API.
The semantic receipt payload remains explicitly little-endian, while the outer
C struct is host ABI and must never be written as a save or replay record.

The v6 receipt is diagnostics and composition evidence, not a save/replay
format. Saves/replays need a separately versioned climate/content environment
encoding before content-enabled bootstrap sessions can be restored through the
v5 persistence bridge.
