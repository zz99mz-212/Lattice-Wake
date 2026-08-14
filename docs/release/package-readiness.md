# Linux diagnostic package readiness

Requirements: `REL-PKG-001`, `CR-002`, and the C.6 receipt-input portion of
`REL-001`. The package stager is a fail-closed, **diagnostic
candidate only** path. It does not establish that the game is complete,
redistributable, self-contained, or ready for a store.

`tools/package-game/src/stage.mjs` accepts one strict JSON input descriptor and
copies supplied, already-built artifacts into a new destination atomically. It
never invokes a compiler, .NET publish, content cooker, shader compiler, or
dependency resolver. The native simulation remains the authority; the managed
application, cooked content, SPIR-V, and SDL declaration are consumers or
delivery artifacts.

The descriptor schema is `latticewake/package-input/v1` and admits only:
`managed_publish_dir`, `native_library` (`libarena_simulation.so`),
`content_publication_dir`, `sdl_runtime_declaration`, `provenance_ledger`,
`licenses_dir`, `default_config`, `artifact_pins`, `content_identity`,
`clean_export_validation_output`, `clean_export_validation_output_sha256`, and
optional `spirv`. `artifact_pins` must bind the supplied native library, whole
managed publish tree and managed `Latticewake.Game.dll`, cooked receipt, and provenance ledger with
SHA-256 before anything is copied. This prevents a stale or substituted input
from being silently staged. The managed publish may not carry an unreviewed
`libarena`, SDL, or Vulkan shared library; this scaffold currently packages
only the supplied simulation library and declares the managed surface's exact
SDL2 runtime SONAME as system-provided.
It does not claim a complete Linux shared-library closure.

The clean-export validation output is a separate, required, hash-pinned input.
The package consumer checks the strict v1 output/manifest/receipt fields,
requires `CR-001` and `CR-002`, recomputes the candidate-plan digest, and
requires every candidate-plan file to use an admitted class. The source-owned
v1 receipt calls that result `decision: "validated"`; the package does not
reinterpret it as legal clearance. Its package-local consumer schema is
`schemas/package-game/clean-export-validation-binding-v1.schema.json`.
Pending, provisional, malformed, unknown-field, mismatched-digest, and
non-admitted candidate plans reject. A raw provenance ledger with a valid
artifact pin is insufficient without this semantic receipt.

Private funding/marketing drafts are never valid package inputs. The stager
rejects any source path under `docs/marketing/private-drafts/` and rejects the
SHA-256 values of all thirteen currently indexed private concept PNGs even if a
copy is renamed or supplied from another directory. Each future staged
manifest carries the exact deny-set receipt, marked as stage-time enforcement
rather than rights, publication, runtime, or release clearance.

`content_identity` pins the reviewed current D4 source identity:
`catalog.slice-d4.1`, generation 1, canonical source SHA-256
`28bd887b656d8e28bc21229f27746a23271ec7bde766b396d5500165df48aaf4`, **66
authored array entries**, and **67 cooker catalog identities** (the catalog
record is the additional identity). The supplied receipt must agree exactly;
the package never derives this relation by counting a different source tree.
SDL must be an SDL2 system-runtime declaration. The default policy requires
60 Hz, offline/no telemetry, renderer `auto`, and `cpu_fallback: true`.

```sh
node tools/package-game/src/stage.mjs --input build/package-input.json --output-dir build/linux-diagnostic
```

The content receipt/object is verified byte-for-byte and address-bound. The
stager records both the 66/67 D4 identity relation and the source canonical
digest; it does not infer campaign completion from either count. The manifest
is canonical JSON with fixed copied file modes/timestamps and relative paths,
so equivalent input bytes produce equivalent manifests. It includes the
provenance-ledger and license-file paths/digests as attribution, explicitly
marked `included-not-legally-cleared`. It also copies the validation output and
binds its candidate-plan digest; all copied inputs are explicitly classified
as diagnostic runtime artifacts, not as fresh clean-export source or legal
approval.
All source members must be regular one-link files. Symlinks, hardlinks,
corruption, unknown descriptor/config/receipt fields, output replacement,
`source`/`bin`/`obj` path components, and extra content-publication members are
rejected. Publication is a same-filesystem atomic rename; the manifest records
SHA-256, byte count, CPU fallback, and the only rollback behavior: retain the
prior package and remove the unpublished staging directory.

Verify a completed staged tree before any launch. The verifier rejects a
noncanonical manifest, extra/missing/tampered/link files, mismatched artifact
pins, incomplete attribution, unsafe launch policy, or a GPU claim. Its
optional launch mode uses a fresh temporary `HOME`, only `PATH` plus explicit
package variables, .NET telemetry opt-out, and `LATTICEWAKE_OFFLINE=1`; it
runs only `dotnet game/Latticewake.Game.dll --headless d4-smoke`. A zero exit
with the expected D4 cancellation transcript is a staged headless smoke, not
a player, save, graphics, device, or legal-clearance result.

```sh
node tools/package-game/src/verify.mjs --verify build/linux-diagnostic
node tools/package-game/src/verify.mjs --launch-headless build/linux-diagnostic
```

An explicit sibling-only rollback is also available after both the installed
directory and the rollback candidate pass verification. It renames the current
directory aside, promotes the candidate, verifies it again, and retains the
displaced directory rather than deleting it. It is intentionally opt-in and
does not validate save/schema compatibility by itself.

```sh
node tools/package-game/src/verify.mjs --rollback-installed build/installed build/verified-rollback
```

The manifest fixes CPU fallback as required. It records the AMD Radeon RX 6600
as `not-package-qualified`: this release lane has no package-specific
GPU-parity/total-path placement receipt, so a staged candidate cannot select
or claim Vulkan acceleration. SDL is system-provided for the optional windowed
consumer; headless smoke does not establish SDL presence or windowed launch.

Focused E1 checks:

```sh
node --test tests/package-game/stage.test.mjs
```

`evidence/release/linux-diagnostic-package-e2-real.json` records one real,
hash-pinned Linux candidate. It was staged from a .NET publish, a native
library, and an LTC1 publication; its verifier, scrubbed headless D4 journey,
and X11/SDL2 250 ms auto-close journey all exited successfully. This is **E2
integrated staged-runtime evidence**, not installed-product evidence: the
window check proves a copied CPU Scene3D v5 frame reached one host display, but
does not prove a player journey or device qualification.

That historical input predates the mandatory clean-export-validation field and
is no longer a stageable input under this gate. It is retained only as prior
E2 evidence, not as evidence that the current receipt-bound package contract
has passed. `evidence/release/clean-export-validation-2026-08-14.json` now
contains a real source-plan validation output for the current 753-file,
11,469,077-byte structurally admitted source candidate. The fail-closed
materializer copied exactly that plan into a separate tree, independently
verified its 753 source files, and that tree passed 142/142 native CTests plus
a zero-warning/error managed Release build. This remains source-candidate and
integrity evidence, not legal clearance or a package receipt. A future real
package candidate must
hash-pin that exact validation output (or a newer fully regenerated one) along
with all runtime artifacts; the focused package test continues to use a
synthetic admitted-manifest receipt solely to exercise this diagnostic
contract.

Remaining E5 blockers: install this exact candidate on named supported Linux
consumer devices, capture full ELF/.NET/system runtime closure and SDL2
absence/fallback controls, generate an SBOM and complete per-file license
review, test save-compatible installed upgrade/rollback and crash/save
recovery, reproduce hashes from a clean build environment, and execute the
declared device/performance/accessibility journeys. The directory rollback
harness is not save compatibility or a release gate.
Windows packaging, self-contained runtime policy, a complete D4-D12 campaign,
full controller/accessibility journeys, GPU/device parity, and legal clearance
remain outside this diagnostic scaffold.
