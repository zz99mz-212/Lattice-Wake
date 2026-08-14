# Acoustic v2 transport adapter (proposal)

`acoustic_transport_adapter_v1` is an isolated E1 presentation adapter.  It
accepts only immutable, already-admitted **phonon** observations made by
`physics/transport/acoustics/v2`, the original emission, sparse D4-D12 paths,
and copied law/medium/proper-time/material-evolution receipts.  It emits
fixed-cap spatial-audio transport descriptors and one copied receipt.  It does
not emit PCM, touch an audio device or callback, schedule work, retain
canonical pointers, advance a tick, change material age/decay, or issue any
authority.

## Admission boundary

V2 context validation and its digest are necessary structural checks, not a
production trust root.  Composition must provide a non-null immutable trusted
authority handle and verifier.  The verifier receives only const input
pointers and must bind the copied observation witness, context/admission,
paths, and v2 observation batch to a real observation authority.  Missing or
rejecting authority fails closed.  There is intentionally no issuer, signer,
sealer, or test authority in `native/src`; the test-only verifier is confined
to `native/tests/audio/runtime/acoustic_v2`.

The `UniverseCarrierV1` tag is deliberately not a generic sonification hint:
the adapter accepts `Phonon` only and returns `PhotonNotAccepted` for a photon.
Electromagnetic observations must remain with their own renderer/visual
consumer.  The output declares `Phonon` again so downstream consumers cannot
lose that distinction.

## Transport fidelity and bounded work

The authority verifier supplies provenance only; it cannot substitute for
replay.  Before it considers a descriptor, the adapter re-runs the full v2
transport function with the supplied immutable context, admission, emission,
and paths.  It field-compares every v2 receipt and band observation (including
all energy partitions, delays, phase, frequency, direction and reserved
fields) to the admitted batch.  The witness `issued_tick` must equal both the
context proper-time epoch and the emission tick.  Consequently, a coherent
energy rebalance, material/law change, path mutation, or nonexistent Möbius
seam cannot reuse a stale observation receipt.

For every path, the adapter copies the producer-resolved proper distance,
source/arrival material ages, universe and observer-proper delay, energy,
frequency, arrival direction, and observed spectral phase.  Its sparse path
pass counts admitted Möbius seam crossings and carries half-twist parity as
the spectral-conjugation flag; it never replaces that physical phase with a
codec-only label.  The v2 transport remains responsible for the actual
seam/law operation, absorption, Doppler, interfaces, and energy partition.

The adapter validates a coordinate-axis sparse D4-D12 path and does exactly
one charged validation unit per `(path step, band)` plus one per emitted
descriptor.  Maximum storage is 256 descriptors and 16 path summaries; the
maximum work is 65,536 units.  A caller may lower the work budget but never
raise the hard cap through this interface.  Cancellation is polled in stable
path/step/band order.  Assembly uses a local candidate and copy-commits only
on success, leaving output byte-for-byte unchanged on rejection, cancellation,
or budget exhaustion.  `AcousticTransportAdapterScratchV1` requires
caller-owned v2 band scratch, recomputed-observation storage, path summaries,
and a complete output transaction.  This keeps the large candidate/result
batches out of the adapter's production stack frame.  The adapter polls before
replay, immediately after replay, through descriptor work, and immediately
before output commit; all scratch remains expendable on a failed call.
The owning-target O2 `-fstack-usage` bound is 2 KiB
(`kMaximumAdapterStackBytesV1`); transaction initialization and commit use
in-place caller-storage operations so Clang cannot materialize a full output
aggregate temporary.  `AcousticTransportAdapterControlV1` also provides a
pre-commit delegate used by the focused test to set cancellation after a
successful replay and before any output publication.

When spatialization is unavailable, `AccessibilityAudioFirstV1` requires
audio-first mode plus nonzero caption, visual, and haptic equivalents.  The
same lawful descriptor is emitted with `AudioFirstScalarFallback`; a later
device layer may render it as scalar audio and the equivalent cues.  This
adapter itself never treats an audio cue as the only required cue.

## Deliberate limitations

This is source-presence/focused-correctness evidence only.  It has no C ABI or
C# binding, engine composition, save/replay wiring, device recovery, HRTF,
SOFA, PCM, callback, GPU/SIMD, or real-time measurement evidence.  Its trusted
verifier is an injection point awaiting production composition; it is not a
cryptographic authority and cannot make the E1 v2 digest non-forgeable by
itself.  It also does not prove production-quality wave physics, accessibility
journeys, or named-device latency.

## Root integration recipe (do not add from this proposal lane)

After root selects the production observation authority, add a source-local
library and focused test target:

```cmake
add_library(latticewake_acoustic_transport_adapter_v1 STATIC
  src/audio/runtime/acoustic_v2/acoustic_transport_adapter_v1.cpp)
target_include_directories(latticewake_acoustic_transport_adapter_v1 PUBLIC src)
target_link_libraries(latticewake_acoustic_transport_adapter_v1
  PUBLIC latticewake_acoustic_law_transport_v2)
latticewake_warnings(latticewake_acoustic_transport_adapter_v1)

latticewake_test(acoustic_transport_adapter_v1_test
  tests/audio/runtime/acoustic_v2/acoustic_transport_adapter_v1_test.cpp)
target_link_libraries(acoustic_transport_adapter_v1_test PRIVATE
  latticewake_acoustic_transport_adapter_v1)
```

For GCC/Clang sanitizers, compile this adapter, v2 transport, and the focused
test together with `-fsanitize=address,undefined -fno-omit-frame-pointer`, then
run the test binary.  Root owns CMake and broad validation; this proposal does
not modify those shared surfaces.
