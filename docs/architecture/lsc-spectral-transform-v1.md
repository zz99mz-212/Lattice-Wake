# LSC spectral transform V1 scalar reference

Status: `LSC-002` E1 payload-transform candidate. This is focused correctness
evidence for an exact scalar integer transform. It is not a compression-ratio,
rate-distortion, playback, GPU, device, 12K, or audio-listening result.

## Authority and consumer boundary

`lsc_spectral_transform_v1` operates only on caller-supplied derived-media
sample windows. It is not canonical universe, simulation, AI, save, replay,
physics, rendering, or audio-mix authority. Its intended consumers are future
LSC slice encoders and decoders after root-owned container integration. A
caller may discard this module and publish raw samples without changing a game
outcome.

The scalar CPU implementation is the correctness baseline. There is no SIMD,
SPIR-V, PAL, trained model, entropy coder, rate control, file I/O, thread, heap,
or device API in this gate. Any later accelerator must reproduce its decoded
sample window and receipt semantics or select the scalar fallback explicitly.

## Exact transform law

The input and restored output are interleaved signed integer samples. The plan
declares one through sixty-four channels and a signed precision from two through
twenty-nine bits. There are two component layouts:

- `ScalarChannels`: all channels are independent scalar fields.
- `ComplexInterleaved`: even/odd channel pairs are real/imaginary components.

The traversal is planar raster order or the existing Möbius paired-row order:

```text
H=5 canonical row order: 0, 4, 1, 3, 2
orientation:             N, R, N, R, N
```

For one complex pair `(a,b)`, the optional reflected-chart phase rule first
conjugates the imaginary component, then applies the reversible lifting step:

```text
a' = a
b' = s*b - a       where s = -1 only for ConjugateOnTwist + reflected
```

Each lifted channel uses a first-order integer predictor in traversal order:

```text
r[n] = x'[n] - x'[n-1]
x'[n] = r[n] + x'[n-1]
```

The previous vector is reset to zero at every declared pixel restart interval.
The inverse lifting step is `b = s*(b' + a')`. Every operation is integer and
division-free, so admitted lossless input is reconstructed bit-exactly.

Twenty-nine signed bits is a deliberate proof bound. If
`M = 2^(precision-1)-1`, a complex lifted component is bounded by `2M` and its
predictive residual by `4M`. At twenty-nine bits, `4M = 1,073,741,820`, which
fits in signed 32 bits. Decode accumulates in signed 64 bits and rejects a
hostile coefficient whenever the reconstructed lifted or final sample leaves
the admitted range. The public output is never published before all such checks
pass.

`DeclaredRotation` is not silently approximated. The V1 transform admits only
phase preservation and Möbius reflected-chart conjugation. A future exact
rotation requires a separately versioned reversible integer law.

## Quantization separation

The syntax distinguishes `LosslessExact` from `NearLosslessBounded`. V1 admits
only `LosslessExact` with step one and declared maximum absolute error zero.
Every near-lossless request returns `UnsupportedQuantization` without changing
output or receipt. This fail-closed placeholder prevents an ordinary rounding
step from being mislabeled as a non-accumulating end-to-end error guarantee.

A later near-lossless gate must bind each semantic channel to a norm, unit,
maximum error, restart law, transform-growth proof, decoded-corpus verifier, and
container signaling. Alpha, depth, motion, phase, accessibility-critical audio,
and other non-color fields cannot inherit a color-error policy implicitly.

## Resource, work, cancellation, and recovery contract

The core owns no heap memory. Input, output, and scratch are exact-size spans;
overlap is rejected. The initial per-operation caps are:

| Resource | Bound |
| --- | ---: |
| samples per window | 16,777,216 |
| channels | 64 |
| caller scratch | 64 MiB |
| declared work | 134,217,728 units |
| internal scalar/array state | 2 KiB |

One work receipt charges `7 * samples + pixels`, conservatively covering range
checks, optional lifting, prediction, hashing, addressing, and restart control.
The implementation makes one cancellation/deadline poll per pixel plus one
immediately before commit. Cancellable work writes scratch only. The final
copy to the caller output is the non-cancellable commit region; a stop observed
after its pre-commit poll applies to the next operation. This is call-level
atomicity, not a synchronization primitive: the caller must not read or write
the output concurrently with the call. An error preserves both output and
receipt; scratch may contain partial derived work and is disposable. The 2 KiB
figure bounds declared algorithmic scalar/array state; compiler/ABI stack
padding remains a build measurement rather than a portable language guarantee.

Restart intervals bound prediction dependency and corrupt-coefficient spread,
but are not yet container recovery points. A future container composition must
align, authenticate, index, and independently test restart boundaries before
claiming random access or corrupt-slice recovery.

## Focused evidence and negative controls

The standalone owning-target test covers:

- exact planar and Möbius round trips across odd-height paired rows;
- exhaustive small-shape parity with the public Möbius address/inverse law;
- a sixty-four-channel complex spectral window;
- distinct preserve/conjugate phase outputs with exact inverse restoration;
- twenty-nine-bit extrema and one-pixel restart locality;
- all 6,561 tuples in a complete two-bit, eight-sample complex Möbius domain;
- matching encode/decode coefficient hashes and bounded receipts;
- fail-closed near-lossless, declared-rotation, odd complex-channel, invalid
  input precision, hostile coefficient, scratch/work/sample limit, short-span,
  and overlapping-span cases;
- pre-cancellation, in-flight cancellation after scratch mutation, and
  expired-deadline atomicity; and
- unchanged output and receipt after every rejected operation.

The test uses an always-enabled `CHECK` failure path. Its codec calls and
validations remain active with `NDEBUG`; release-style test compilation cannot
turn a no-op executable into false-positive evidence.

Strict GCC and Clang C++20 builds use `-Wall -Wextra -Wpedantic -Wconversion
-Wsign-conversion -Werror`. Narrow GCC and Clang ASan/UBSan executions are the
sanitizer evidence for these exclusive files. Root owns build-manifest
integration and broad native validation.

## Integration seam and rollback

The exact current root-owned seam is one source addition to the existing
`latticewake_spectral_codec` list plus one test:

```cmake
# In the existing add_library(latticewake_spectral_codec STATIC ...) list:
src/codec/transform/lsc_spectral_transform_v1.cpp

latticewake_test(lsc_spectral_transform_v1_test
  tests/codec/transform/lsc_spectral_transform_v1_test.cpp)
target_link_libraries(lsc_spectral_transform_v1_test
  PRIVATE latticewake_spectral_codec)
```

The transform currently consumes only Möbius public types and has no symbol
dependency on the Möbius implementation object. Rollback is deletion of the
three exclusive files and removal of those two manifest entries; no schema,
bitstream, canonical state, save, ABI, lock, or generated artifact changes.

## Next dependency

The next LSC payload gate is an independently decoded slice syntax that binds
the V1 plan, restart interval, coefficient count, coefficient representation,
and hash to the existing V2 container. It needs corrupt coefficient/restart
recovery, differential encoder/decoder tests, fuzzing, and raw-sample fallback.
Only after that closure should research begin on entropy coding and separately
qualified bounded-error transforms. Compression ratios remain measurements,
never format promises.
