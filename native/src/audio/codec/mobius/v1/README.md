# Möbius spectral–spatial audio codec proposal (v1)

This is an isolated native proposal. It consumes the canonical topology and
audio metadata contract in
`native/src/codec/mobius/mobius_topology_v1.{hpp,cpp}`; it does not define a
second Möbius enum, seam rule, metadata authority, public C ABI, or build
target. The parent integration owner must add the source and test to the
authoritative build only after this proposal passes its focused and sanitizer
gates.

## Contract shape

`AudioMetadataV1::frequency_bin_count` is the number of emitted non-negative
frequency bins in one real analysis block. The implied real block length is
`2 * (frequency_bin_count - 1)`. `time_bin_count` is the number of independent
blocks and `PlanV1::spatial_channel_count` is the explicit spatial basis width.
The emitted coefficient count is exactly

```
time_bin_count * frequency_bin_count * spatial_channel_count
```

The negative-frequency half is not emitted. `expand_hermitian` derives it in
linear time, and `verify_hermitian` checks the DC/Nyquist real constraints plus
all conjugate pairs. The reversible fixed-point lifting basis stores each
interior pair as `(x0 + x1, x1)` and therefore has an exact lossless inverse;
this is a deterministic codec basis, not a claim that it is a perceptually
optimal Fourier transform.

## One-twist seam

The phase coordinate is cyclic over the implied full frequency block. At the
single identification seam

```
(phase = full_frequency_bin_count - 1, spatial = s)
  -> (phase = 0, spatial = S - 1 - s)
```

the orientation toggles. Möbius audio metadata must select
`PhasePolicyV1::ConjugateOnTwist`; the coefficient chart conjugates the
imaginary component and reverses spatial channel order when the selected
positive-frequency window crosses that seam. A second full cycle restores the
original orientation. `normalize_phase_coordinate`, `step_phase`, indexed
addressing, encode, and decode all use this same chart rule.

This is a non-orientable coordinate identification, not a color, pan, chorus,
or other presentation effect. Planar metadata is accepted only with the
canonical planar topology and `PreserveComplex` policy.

## Resource and execution rules

- All payloads and scratch memory are caller-owned spans. The implementation
  performs no heap allocation and publishes output only after the final
  cancellation/deadline poll.
- Tile size and scratch byte budgets are explicit. `encode_tile` and
  `decode_tile` stage only one tile (decoded samples carry their canonical PCM
  indices so a stream assembler need not build a dense frame). Work is linear
  in emitted coefficients plus sidebands; there is no hidden product over
  undisclosed dimensions. `coefficient_address` and `coefficient_index` are
  O(1) and do not scan a frame.
- Whole-frame `encode` and `decode` are copy-commit transactions and therefore
  require caller scratch sized for that transaction. A bounded stream should
  use the tile APIs and commit each tile through its own transport boundary;
  cancellation leaves the current tile unchanged.
- Caption, haptic, and visual cue IDs are copied as sorted semantic sidebands.
  They are references only and have no path to mutate simulation state.
- The GPU enum is an admission seam only. v1 always executes the scalar CPU
  path (`kGpuCodecPathImplementedV1 == false`) until a platform-owned module
  supplies exact CPU parity and matched end-to-end benefit evidence. Requested
  GPU work therefore returns an explicit fallback receipt.
- Lossless mode uses unit quantization. Bounded mode carries a declared Q31
  absolute-error budget and uses fixed-point nearest-step quantization; decode
  rejects invalid coefficients and endpoint Hermitian violations before
  publication.

## Integration plan and evidence boundary

1. Add the source and focused test to a dedicated codec target that links the
   existing `latticewake_spectral_codec` topology object once. Do not copy the
   topology source into this target or add a second ABI surface.
2. Keep the existing video/spectral codec's descriptor hash as the shared
   topology identity. A future audio/video bridge should pass that receipt and
   the canonical metadata hash through an owned adapter, not reinterpret audio
   coefficient buffers as simulation state.
3. Add an optional streaming adapter that calls the tile-sized operations from
   a device-owned ring. It must preserve the copy-commit boundary and record
   transfer, synchronization, compilation, and I/O costs before any GPU
   selection is enabled.
4. Add real-device audio loopback, listener-layout, caption, and haptic journey
   evidence before making a perceptual or hyper-realism claim. The focused
   tests prove topology, exact integer roundtrip, bounded arithmetic, semantic
   sideband identity, cancellation atomicity, and Hermitian constraints only;
   they do not prove sound quality, latency, or device compatibility.

Focused commands from the repository root:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror \
  -I native/src \
  native/src/codec/mobius/mobius_topology_v1.cpp \
  native/src/audio/codec/mobius/v1/mobius_audio_codec_v1.cpp \
  native/tests/audio/codec/mobius/v1/mobius_audio_codec_v1_test.cpp \
  -o /tmp/mobius_audio_codec_v1_test
/tmp/mobius_audio_codec_v1_test
```

The same command with `-fsanitize=address,undefined -fno-omit-frame-pointer`
is the focused sanitizer gate. No device, listening, or perceptual evidence is
claimed by this source-only proposal.
