# D6 verifier-token registry v1

This is a native-only, proposal-stage trust seam for a future D6 activation
composition. It is not in the public C ABI, persistence codec, managed
interop, or `Simulation` target. It is neither a cryptographic authenticator
nor a wire format.

## Surface split

- `verifier_token_registry_v1.hpp` is the consumer header. It exposes an
  opaque generation-tagged handle, copied identity observation, verification,
  and release. It has no registration type, callback/context, tick provider,
  capability, or mint method. A consumer cannot choose `current_tick`.
- `verifier_token_composition_v1.hpp` is a private native-composition header.
  Its registration image includes the verifier plus a trusted live-session
  tick provider. Its registration entry is private to the named D6 session
  composition root; the only additional friend is the narrow hostile-test
  access type.
- This C++ source-level split is an ownership boundary, not protection against
  malicious in-process native code. There is no claim of cryptographic token
  authentication. No C or managed code may mint a token.

## Invariants

- There are 64 fixed in-registry slots (no per-token heap allocation). A
  handle is a one-based slot in the low 32 bits and a nonzero generation in the
  high 32 bits; stale generations fail closed.
- Registration copies every identity/attestation fact. Verifier, verifier
  context, trusted tick provider, and provider context are borrowed by the
  composition owner through release or automatic retirement.
- A token binds the exact session, completed D5 campaign/image, migration,
  policy/substrate evidence, authority identity, and external attestation.
  Every observation field is matched before provider or verifier dispatch.
- Expiry uses only the composition-bound trusted native tick provider. It is
  inclusive; a later provider sample atomically retires the token before any
  verifier callback. Thus an expired generation remains unusable even if a
  later faulty provider reports a lower tick. Provider failure or a backward
  sample fails closed.
- One shots have one use and leases have 2–32. A verifier callback attempt
  consumes one use even when its result is rejected or malformed. Exhaustion
  retires the generation immediately.
- Provider and verifier callbacks occur outside the registry mutex. A
  thread-local fence rejects same-thread registry reentry; concurrent callers
  receive `Busy` while either callback is in flight and cannot release its
  borrowed contexts.
- A successful verifier receipt must match the registered authority
  contract/head and attestation digest. Those digests are integrity witnesses,
  not signatures.
- The private `D6SessionCompositionRootV1` is noncopyable, owns one active
  registration, and requires explicit `close_v1()` after callbacks quiesce.
  It prevents a second borrowed-context registration; its destructor is only a
  best-effort final release and cannot make destruction during an in-flight
  callback safe.

## Admission requirement

Before a root owner can wire this into a D6 session, it must keep the consumer
and composition headers in separate targets, provide a real canonical native
live-session tick source, and add a production external-negative that compiles
an ordinary consumer against only the consumer header and proves it cannot
construct/register/mint. It must also run the hostile registry test under
strict GCC/Clang and ASan/UBSan, then independently audit composition,
lifetime, shutdown, ABI, and persistence consumers. Until then this is source
presence plus focused correctness only, not a live ABI or gameplay claim.
