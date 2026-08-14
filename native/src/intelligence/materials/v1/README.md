# Physics-informed material surrogate contract v1

This directory is an E1, source-local proposal boundary for procedural matter.
It is not a Simulation, physics-law, training, persistence, renderer, or trust
authority.  The CPU reference is an integer-only deterministic stub with no
trained weights and no physical-accuracy claim.

## Trust and exact identity

Source, dataset, model, oracle, and deterministic-fallback receipts carry
claimed registry provenance: trust-domain ID, issuer-key ID, verification
revision, attestation digest, exact receipt ID/revision/canonical hash, and an
exact content digest.  Structural validation checks those fields and the
cross-receipt pins.  It does **not** authenticate a signature.  The public seal
helpers compute deterministic integrity witnesses only.
Successful public receipt and bundle validators return `ProposalReady`, never
`Ready`, so structurally valid provenance cannot be mistaken for trust.

V1 intentionally has no public trust-verifier constructor or callback.  Every
generated admission and inference value is marked `UnverifiedProposal` and
returns `ProposalReady`.  `validate_admission_receipt` returns
`ExternalTrustRequired`; changing the public trust-state field and resealing is
rejected.  A proposal therefore cannot self-attest or enter canonical gameplay.
An externally verified admission needs a later versioned adapter backed by an
opaque platform-owned verifier.

`BundleIdentityV1` is copied into admission and inference proposals.  It binds
all five receipt IDs, revisions, canonical hashes, content digests, issuer
keys, and trust domains, plus exact model/fallback identities and the universe
law generation/digest. Dataset and oracle receipts pin the exact source
revision/hash/content digest; the model pins exact source, dataset, and oracle
identities; and fallback provenance pins its exact source and oracle. Same-ID
resealed replacements therefore fail closed. The fallback must be present, available, unretracted,
unrevoked, and match the exact receipt revision/hash and algorithm
identity/version/digest pinned by the model.  Removal or revocation fails
closed before either primary or fallback inference.

## Typed inputs, invariants, and uncertainty

Only element IDs, phase IDs, units, properties, and law heads present in the
source/model/oracle bundle are accepted.  Composition and phase fractions name
an admitted fraction unit.  Temperature, pressure, and density each carry
their own admitted unit and uncertainty.  Applicability is bounded across
operational dimensions 4–12 and explicit thermodynamic ranges.

V1 executes two declared, typed invariants:

- `CompositionClosurePpm` measures the absolute difference between the summed
  composition and one million parts per million.  Admission requires that the
  residual fit both the component uncertainty envelope and the model's typed
  conservation tolerance.
- `OracleIntervalMidpointReflection` measures
  `abs(2 * candidate - lower - upper)` in the selected property's own unit.
  It is explicitly an oracle-interval reflection invariant, not a claim of a
  material's crystallographic symmetry.

Every property proposal carries four separate uncertainty channels:
property-unit uncertainty, composition uncertainty in fraction ppm, phase
uncertainty in fraction ppm, and the selected thermodynamic-axis uncertainty
with its own unit ID.  These channels are never added or converted implicitly.
If the oracle-derived property uncertainty exceeds that property's bound, V1
returns `UncertaintyExceeded`; it never clamps uncertainty downward.
The output also binds the canonical material-input hash and composition sum;
its validators recompute both typed residual equations from published values.

The oracle supplies both scalar and sorted piecewise-table bounds.  The
in-domain stub makes a deterministic bounded perturbation.  The exact admitted
fallback uses the oracle midpoint and table endpoint clamping.  Neither path
creates an element, phase, property, unit, fallback identity, or physical law.

## Execution and wire evidence

Immutable cancellation-at-admission, logical-deadline-at-admission, and
resource inputs carry exact receipt IDs,
revisions, digests, trust domains, and authority IDs.  The output binds those
receipts and records deterministic work units, scratch bytes, retained bytes,
worker count, and the admission logical tick. These are reference-contract
accounting measurements, not wall-clock or device-performance claims. The
immutable snapshots are checked only before work: V1 does not claim live
cancellation polling, mid-execution deadline observation, or a completion-time
measurement. Admission-snapshot and resource failures publish nothing.

Admission and inference proposals have versioned, bounded, canonical
little-endian wire encoders/hostile decoders.  Decoders check magic, version,
kind, exact declared length, capacities before loops, reserved fields,
canonical size/hash, and trailing bytes, and publish atomically only after full
validation.  Registry receipt transport remains owned by the future external
registry adapter; their semantic canonical hashes already use explicit
little-endian field encoding rather than native object bytes.

## Integration plan

1. Add a versioned platform adapter that owns an opaque registry-verifier
   capability and verifies all five detached attestations.  The verifier must
   bind the exact identities copied by `BundleIdentityV1`; this E1 contract
   must remain unable to mint that capability.
2. A future material-generation consumer may carry a `ProposalReady` value as
   advisory content only.  Promotion must require the externally verified
   admission, recheck fallback revocation, and enter through the ordinary
   content/command boundary.  This module cannot mutate canonical state.
3. Define a root-owned schema migration before persisting any proposal.  These
   source-local structures are not a save, replay, network, or C ABI format.
4. Trained or GPU implementations may accelerate the proposal calculation only
   behind identical receipts, typed invariants, uncertainty behavior, fallback,
   and integer/reference parity.  Provider/device identity stays noncanonical;
   matched transfer, compilation, synchronization, memory, I/O, and accuracy
   evidence is required before any promotion claim.

Evidence level: focused E1 source, strict GCC/Clang checks, hostile wire tests,
and ASan/UBSan.  No trusted registry integration, trained-model quality,
physical validity, GPU execution, Simulation consumer, or release readiness is
claimed.
