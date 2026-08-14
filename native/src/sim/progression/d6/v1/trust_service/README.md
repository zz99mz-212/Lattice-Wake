# D6 native trust service V1

This is a fail-closed preflight, not a credential issuer. It derives an exact
D6 adapter proposal from the live D4-to-D5 campaign, validates the exact
product D5 policy, regenerates/admit-checks the production D6 policy and
substrate, and asks the D6 adapter to cold-validate the supplied SAV-004
migration.

This isolated preflight intentionally does not consume the two authorities
that now exist in the separate product-trust composition:

1. the canonical D5 false-to-true completion/provenance ledger; and
2. the product-owned, phase-aware monotonic Simulation tick provider and
   one-shot verifier-token lifetime.

Consequently `prepare_d6_native_trust_v1` returns
`PreparedAuthorityUnavailable` after a successful deterministic preflight.
It cannot activate D6, call a verifier, retain a callback/context, accept a
caller tick, create a token, or make a self-attested identity authoritative.

This source remains a negative-control target and must not be upgraded by
adding a second issuer. The separate `product_trust` composition is the sole
native owner of ledger validation, tick sampling, verifier registration,
one-shot consumption, and cold admission. No C ABI, managed, render, or
persistence surface may mint or inspect that private registration.

Resource budget: one fixed stack candidate and the existing bounded adapter
and substrate work only; no token allocation, heap allocation, callback, or
worker is introduced here. Rollback: omit this isolated source target.
