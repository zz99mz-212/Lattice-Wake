# D4 AI runtime bridge

`AI-RT-D4-001` composes the existing scalar policy and command-admission
contracts over a copied `CanonicalBaseState`. `Simulation` remains the only
mutation authority. The bridge retains no spans, pointers, model state, or
random state and emits only a bounded `Command` candidate plus replay receipt.

The first page contains the two real D4 residents, no inferred topology,
weather, or objective records, and one closed intent. The Counterfold ghost
exposes a `TelegraphAnchorStrike` only when its copied hostile-resident role,
admitted `ghost.counterfold` identity, and canonical WeatherClaim/
StrikeResolved window all agree; otherwise its legal catalog is one `Wait`.
The authored Pathfinder, Counterfold ghost, Prism Herald, and Counterfold Judge
identities are checked against the admitted content catalog. Enemy champion and
boss metadata are not resident actors and therefore fail closed before policy
work.

The scalar decision is recomputed for logical worker receipts 1, 2, and 4.
Each pass is linear in the bounded observation and legal-intent page. The
scheduler descriptor always names a scalar CPU fallback and remains a derived
consumer: asynchronous completion never mutates or publishes simulation state.

The resident ghost translates to an exact actor-1 `Wait` or
`TelegraphBossStrike` candidate. The bridge marks it non-submittable without a
matching `CanonicalActorAdmission`; policy or content code may not synthesize
that receipt. With an exact receipt bound to the copied stable identity,
canonical hash, lane, and next issuer head, the candidate enters normal
`Simulation` admission. Simulation then independently re-resolves actor 1 to
the live hostile ghost, checks its action allowlist, and commits the issuer
head through the same deterministic fixed-tick authority. The current
executor seam still needs one shared payload decision: command admission emits
the telegraph/commit mapping as an actor-target payload while the encounter
executor consumes an objective-target payload. Until that shared contract is
reconciled, the bridge does not synthesize or relabel payload bytes.

Receipt encoding is explicit packed little-endian data. It includes canonical
heads and hashes, stable actor/issuer sequence, policy and admission digests,
scheduler work metadata, operation counts, and the candidate command. It is a
deterministic replay witness, not a save format or authentication primitive.

## Live fixed-tick v6 opt-in

`live_d4_tick_v6.hpp` is an additive C++ composition seam over the existing
opaque simulation handle. Enabling it copies one admitted catalog and pins the
scalar policy identity, executor generations, work budget, cancellation poll,
and logical worker count in handle-local consumer state. Existing v1-v5 create,
submit, and advance calls do not enable or execute AI.

The v6 advance holds the registry/handle lock while it exports a copied base
state, builds the bounded observation, runs the scalar policy, appends one
actor-1 command to the fixed caller batch, and invokes the sole
`Simulation::advance_one_tick` mutation authority. A full batch, caller use of
the configured ghost lane, or stale expected hash rejects before consuming the
pending caller batch. Policy, scheduler, cancellation, deadline, or translation
failure derives a fresh identity-bound actor-1 `Wait`; if that fallback cannot
be formed, the tick does not advance.

The current save format records the resulting admitted command (Wait or, once
the executor payload seam is reconciled, the telegraph) in the normal command
transcript but cannot record the opt-in policy/configuration receipt.
Consequently cold replay is deterministic for ticks already executed, while a
resumed live-AI session must explicitly re-enable the same
`kLiveD4GhostAiPolicyIdentityV6` and catalog digest. Extending the save header
with that receipt is the next persistence-owner dependency; handle-local AI
configuration must not be inferred from canonical game state.

The production receipt-backed bootstrap v6 automatically performs the
canonical tick-one climate-proposal settlement, verifies the exported
Simulation content-setup catalog digest against the admitted receipt, and then
enables this exact policy before publishing its staged handle. Any enablement
failure destroys that staged handle and leaves caller outputs unpublished.

This closes the bounded policy/authority route at source and focused bridge
levels; the live behavioral commit remains an executor-integration dependency
because of the payload mismatch above. Cancellation, stale identity, missing
content, and every other policy failure still resolve to the identity-bound
actor-1 `Wait` fallback. Expanding the legal intent catalog and proving
player-visible pursuit/counterplay remain separate AI and gameplay
dependencies.
