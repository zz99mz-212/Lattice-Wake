# LSC Möbius topology V1 scalar reference

Status: `LSC-MOB-001` E1 topology and metadata proof. This is not a video or
audio encoder, a bitstream revision, a compression result, a native-12K device
result, or evidence for near-lossless, 200:1, or 500:1 claims.

## Authority and intended consumers

This module is a derived-presentation reference. It cannot read or write the
canonical universe, saves, replays, AI observations, or gameplay commands. Its
intended future consumers are LSC tile prediction/traversal, spectral-field
caches, cinematic and replay presentation, and spectral-spatial audio
packetization. The scalar CPU path is the correctness baseline. It contains no
GPU, SPIR-V, PAL, driver, trained model, entropy coder, quantizer, or media
device authority.

The core API owns no memory and performs no dynamic allocation. Callers own
input, output, and scratch spans. A transform writes only caller scratch while
it remains cancellable; after a final cancellation/deadline check it commits
the complete window to output. An error leaves output and its receipt
unchanged. Scratch is explicitly permitted to contain partial derived work
after an interrupted call and must not alias input or output.

## Discrete Möbius law

For integer coded width `W` and height `H`, with `W > 0` and `H >= 2`, the
fundamental-domain equivalence is

```text
(u + W, v, normal) = (u, H - 1 - v, reflected).
```

Two crossings restore both coordinate and orientation. A lifted coordinate is
reduced with floor division, including negative `u`; an odd wrap count reflects
`v` and toggles orientation. The scalar neighbor operator uses four local
directions:

- `ForwardU` and `BackwardU` cross the horizontal seam, reflect `v`, and toggle
  orientation;
- `PositiveV` and `NegativeV` follow local transverse orientation, so their
  canonical `v` delta reverses in a reflected chart;
- the top and bottom edges remain bounded; and
- planar fallback has bounded horizontal edges and rejects reflected chart
  state.

`verify_seam` checks both directed seam crossings for every discrete row and
then walks each crossing backward. This makes a decorative planar strip fail:
topology is expressed by adjacency and orientation, not by a logo or a header
flag.

## Reversible traversal

The first scalar coefficient/sample traversal is a deliberately simple
permutation, not a compression transform. Planar order is raster order. Möbius
order pairs transverse seam partners:

```text
H=5 canonical row order: 0, 4, 1, 3, 2
orientation:             N, R, N, R, N
```

Within each row, `u` and channel order are stable. `traversal_address` maps an
encoded sample index to `(u, v, channel, orientation)`;
`traversal_index` is its exact inverse and rejects a caller-supplied orientation
that does not match the row chart. `transform_samples` uses those two laws to
perform forward raster-to-Möbius and inverse Möbius-to-raster permutations for
one caller-bounded window. Up to sixty-four channels are retained independently;
the reference has no RGB conversion or hidden channel reduction.

The pairing is useful as a normative seek/prediction order because both sides
of each half-twist seam have explicit identities. It does not by itself imply a
better compression ratio. A future basis, predictor, and bitstream must retain
this address/orientation identity and demonstrate matched benefit separately.

## Native-12K streamed layout

`FrameLayoutV1` describes coded extents up to 12,288 by 6,480, up to sixty-four
spectral channels, and 1-, 2-, or 4-byte presentation samples. It never allocates
the declared frame. Tile counts use checked products and are capped at 4,096 per
frame slice. Each tile is independently addressable by sequence, origin, clipped
edge extent, sample count, and decoded byte count.

The example conformance layout is 12,288 by 6,480, sixty-four channels, 192 by
108 tiles, and 3,840 tiles. Its declared decoded frame is much larger than the
resident-window budget, which is intentional: only a caller-declared tile
window may reside at once. Maximum scratch is 64 MiB per worker and maximum
resident decoded presentation window is 512 MiB. These are initial safety caps,
not performance measurements or permanent product fidelity caps.

Every spectral channel declares a nonzero unique basis identity, support unit,
strict support interval, and Q30 normalization. The basis family is also
identified. Duplicate identities, zero/contradictory support, invalid units,
channel mismatch, bad extents, excessive tiles, unchecked resident windows,
and product overflow fail before publication. Semantic descriptor hashes use a
canonical integer-field order and are diagnostics, not security signatures.

## Spectral-spatial audio seam metadata

`AudioTimeFrequencyMetadataV1` describes, but does not yet encode, a bounded
time-frequency tile. It pins sample rate, time and frequency bin counts,
spectral basis, spatial basis, object layout, disclosed hidden-axis signatures,
object and rendered-voice counts, accessibility-critical cue count, phase
policy, seam orientation, and optional Q31 phase rotation.

A Möbius audio tile must declare the half twist, reflected frequency orientation
at the seam, and one of three phase policies: preserve complex coefficients,
conjugate on the twist, or apply a declared rotation. Planar metadata must
declare no twist, normal orientation, and zero seam rotation. The initial
metadata envelope admits eight objects and thirty-two rendered voices, matching
the charter budget; it does not claim localization, phase, timbre, transient,
speech, or accessibility conformance. Those require decoded-signal and listener
evidence in later gates.

## Identity, work, fallback, and recovery

The contract uses fixed magic `LMB1`, version 1.0, a derived-presentation
authority tag, and an explicit profile. Layout, traversal, and seam receipts
report topology, work units, declared samples/bytes, caller scratch, bounded
internal storage, tile/window counts, cancellation polls, and canonical hashes.

Topology selection is explicit. If a future consumer cannot execute Möbius
topology and the profile permits fallback, the receipt records requested
Möbius, executed planar, and `MobiusCapabilityUnavailable`. Without permission,
selection fails and leaves the prior selection unchanged. Planar scalar LSC,
uncompressed spectral fields, and qualified standard audio/video remain the
rollback paths.

## Focused evidence and negative controls

The focused test covers:

- a full native-12K/64-channel layout descriptor with no core allocation;
- first/last tile bounds and a 3,840-tile streamed layout;
- positive, negative, and double-wrap coordinate normalization;
- both directed seam crossings, inverse walks, and local transverse direction;
- forward/inverse address identity over odd-height row pairs;
- exact forward/inverse sample round trip and planar identity fallback;
- sixty-four unique spectral basis channels and duplicate rejection;
- valid Möbius audio metadata plus orientation and missing-basis rejection;
- invalid version, degenerate Möbius extent, over-limit extent, bad sequence,
  missing capability, cancellation, expired deadline, and scratch aliasing;
- unchanged outputs and receipts on failure; and
- zero core allocations during layout and traversal calls.

Strict GCC and Clang C++20 builds use `-Wall -Wextra -Wpedantic -Wconversion
-Wsign-conversion -Werror`. GCC and Clang ASan/UBSan are narrow owning-target
checks. Root owns build-manifest integration and the broad native suite.

## Owner-authorized research review

The design reviewed owner-authorized Quasar revision
`ed76d833bd51756ab042eafdfd8405ff458551e9`. The relevant bounded inputs were:

| Path | SHA-256 | Finding |
|---|---|---|
| `src/codec/qsc_spectral.cc` | `91cf73f57cf0325b2ff79ff2e08bf08fb24bcf1ba0f780dcbba99ba68ea57bed` | Concrete sixty-four-band spectral pipeline candidate; heap-backed whole-frame assumptions and no Möbius law. |
| `include/quasar/codec/qsc_spectral.h` | `d8977e827dd07bcadff11d1904c5aa286ab3f711dbfd9246dada82407458adf0` | Candidate spectral identities and configuration surface. |
| `src/codec/helmholtz_basis.cc` | `e3ca4d018b1dfe2db0004c12f6c8d017eb0ebc788fa47233c167dacc83376434` | Candidate spectral basis research; not used by this permutation proof. |
| `include/quasar/codec/helmholtz_basis.h` | `60ffcf6326b5b6180b5a1b7f0452fcfc74d3f81f94e635b43302a913e242a89e` | Candidate basis contract; no Möbius seam. |
| `src/audio/codec.cc` | `6b77357233fb8d26e12314b1e4e231b4065f0d076a8d8c13608623d315db34f8` | Spectral coefficient/phase research; not copied into this metadata-only lane. |
| `src/audio/qsv_format.cc` | `91d96dd4b30be6c1d9e4f1dffd1f88531696ef8132802116c908773bdfa9e8b9` | Time/frequency container research; not an LSC bitstream authority. |

No Quasar source was copied in this lane. The Möbius equivalence, orientation
state, paired traversal, bounded layout, receipts, and tests are new Latticewake
implementation. Any later admitted port must still record its exact dependency
closure and transformation under `SRC-001`.

## Remaining promotion work

This E1 proof does not close `LSC-MOB-001`. Required next work includes a stable
bitstream syntax and seek index, an independently implemented decoder,
lossless and bounded-error spectral transforms, HDR/alpha/depth/motion policy,
actual audio analysis and synthesis, impulse/gradient/chirp/wavelength/phase/
transient/localization corpora, fuzz and corrupt-slice recovery, asynchronous
backpressure integration, PAL/SPIR-V parity with CPU, and named consumer and
prosumer rate-distortion/latency/memory/energy measurements. Compression and
quality claims remain prohibited until those gates produce their own evidence.
