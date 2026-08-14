# D6 product trust composition v1

`D6-PRODUCT-TRUST-001` is the private native production cutover owner.  It
never accepts a caller verifier, callback, clock, token, migration document,
or trust boolean.  It copies the canonical completed D5 campaign from one
`Simulation`, revalidates its completion/provenance, derives the exact
SAV-004 D5→D6 migration, seals the proposal, and binds that frozen evidence to
a one-shot verifier token.

Status: **private composition; independently audited for bounded native
correctness, not yet exposed through a player-facing ABI**.
`D5CompletionProvenanceV1` is issued atomically by the canonical D5
false→true transition and carried in the campaign image/hash. Before a token
is registered, this composition cold-reimports that image to replay the edge;
its frozen verifier then requires the D6 v3 attestation to bind the issued
ledger digest/sequence, canonical campaign version/hash, and completed D5
image. The authority head is that canonical campaign hash, never a
composition-local digest. The native lane has passed its independent audit;
it remains absent from the player-facing shared ABI until the root-owned
semantic/cold-journey integration and its negative controls pass.

The SAV-004 actor record derives `lore_pin` from the immutable D4 canonical
content digest and `climate_pin` from the immutable D4 climate-manifest
digest. Product, worldgen, and environment duplicates must agree; an enabled
climate needs a complete matching canonical context, while an explicitly
no-climate anchor admits only zero climate metadata. No fixture pin or caller
value is accepted.

The token's provider checks the same `Simulation` identity, frozen campaign
generation, phase-aware completed-D5 tick, and monotonic samples. The registry
invokes no caller callback: its verifier checks both the immutable issued
ledger and the expected activation attestation. Any changed campaign
generation, tick rollback, forged completion/migration/attestation,
cancellation, or token lifecycle failure rejects before D6 publication.

Bounded resources: one SAV-004 source and successor pair, each already capped
at 3 MiB; one fixed D6 proposal; one registry slot; and under 32 KiB of fixed
composition/receipt state excluding the bounded migration vectors.  The
rollback is the existing `Simulation::cut_over_to_d6` candidate boundary:
there is no D6 state publication before the final success assignment.  A
consumed token is intentionally not reusable after a rejected downstream
cutover; a new attempt derives all evidence again.

This is focused correctness evidence only.  It does not promote D6 combat,
physics, persistence, audio, rendering, device journeys, or release status.
