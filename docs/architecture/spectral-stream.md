# Lattice Spectral Codec scalar stream proof

Status: architecture decision plus focused CPU correctness proof. This is not a
production codec, patent clearance, distribution approval, GPU qualification,
or a fitness claim.

## Requirements and authority

| ID | Requirement | Proof in this lane |
|---|---|---|
| `LSC-001` | Codec data is derived presentation/transport state, never canonical simulation, save, replay, topology, or command authority. | The API accepts a caller-owned `Frame` and publishes only decoded tiles through a sink. It has no simulation or persistence dependency. |
| `LSC-002` | More-than-RGB inputs have explicit color meaning. | XYZ, multi-primary, and spectral-basis models carry linear transfer, Q2.30 white point, ordered color-channel indices, a named basis, and a signed Q2.30 basis-to-XYZ matrix. |
| `LSC-003` | A versioned, deterministic, independently bounded stream exists. | `LSC 0x1a`, version 1.0, canonical raster tile order, fixed little-endian fields, deterministic scalar quantization/RLE choice, per-tile CRC32, and aggregate CRC32. |
| `LSC-004` | Lossless reference and controlled perceptual modes have testable semantics. | Lossless requires step 1/error 0. Perceptual channels declare integer quantization step and maximum error; alpha and motion remain exact. |
| `LSC-005` | Streaming decode is incremental, cancellable, deadline-aware, and backpressured. | The decoder consumes arbitrary byte fragments, emits independently owned tiles, retains a declined tile, and checks cancellation/deadline before work and publication. |
| `LSC-006` | Hostile input fails before unbounded allocation or work. | Width, height, pixels, channels, tiles, headers, chunks, decoded/encoded bytes, per-tile expansion ratio, pending bytes, and work units are capped with checked arithmetic. |
| `LSC-007` | CPU scalar is the correctness baseline and accelerators cannot become authority. | All work executes scalar CPU. SIMD/SPIR-V requests are receipt metadata and report a fallback reason; no shader or driver path exists in this proof. |
| `LSC-008` | Codec publication cannot make asynchronous completion order authoritative. | Sequence and raster coordinates are encoded and verified; a tile is counted only after the sink accepts it. Codec output is presentation-only. |

Current consumers are intended to be renderer-derived spectral field caches,
cinematic/capture tooling, and optional presentation transport. Root integration
must not connect this path to canonical save/replay compression. The producer
retains its input. Encoded bytes and decoded tile vectors own their storage.
The sink borrows a tile only for the callback duration and must copy or move data
into its own presentation storage if it needs a longer lifetime.

## Version 1.0 byte layout

All integers are little-endian. No native struct image is serialized.

The fixed header is 62 bytes: four-byte magic; major/minor; profile; color
model; critical feature flags; coded width/height; tile width/height; channel
and color-channel counts; transfer; reserved byte; signed Q2.30 white x/y;
declared decoded and encoded byte counts; tile count; metadata byte count; and
header CRC32. The CRC covers fixed bytes 0-57 followed by the metadata, excluding
its own field.

Metadata is canonical and length-bounded:

1. each channel has semantic, quantization step, and maximum error;
2. ordered indices identify color channels among alpha/depth/motion/aux data;
3. three rows of signed Q2.30 coefficients map those channels to XYZ;
4. one length-prefixed basis identifier closes the header.

Each 31-byte chunk header declares type, sequence, tile origin and extent,
coding, a zero reserved byte, decoded bytes, payload bytes, and chunk CRC32. The
chunk CRC covers the first 27 header bytes plus its payload, excluding the CRC
field itself, so header corruption is detected before tile publication.
Type 1 is a tile. Type `0x7f` is the required end marker and carries the CRC32
of every prior encoded byte. Unknown high-bit chunk types reject. Unknown
noncritical types can be skipped only with zero declared output, bounded length,
and a valid chunk checksum. CRC32 detects accidental corruption but is not an
authenticator; authenticated network framing is a separate transport concern.

Tile payload coding 0 is raw interleaved uint16 little-endian data. Coding 1 is
deterministic `(uint16 run, uint16 value)` RLE. The encoder chooses RLE only when
strictly smaller, so ties have one canonical representation. This deliberately
simple reference code is not a compression-efficiency claim.

## Profiles and channels

`LosslessReference` reconstructs every uint16 sample exactly. It is suitable
only for derived caches and comparison artifacts in this proof. It does not
replace byte-exact canonical save/replay serialization.

`PerceptualBounded` rounds an eligible sample to its declared integer step.
The decoder reproduces that stored integer, and the encoder rejects a declared
maximum error below `floor(step/2)`. Alpha, motion X, and motion Y require step
1. Depth and auxiliary channels may be bounded only when their presentation
consumer declares that error acceptable. No rate control, temporal prediction,
floating HDR input, audio, or LAN concealment is claimed yet.

## Work, cancellation, and publication

One work unit is one interleaved uint16 sample quantized or reconstructed.
One independently publishable unit is one tile. Tile dependencies are only the
validated stream header; V1 has no inter-frame references. Encoder and decoder
check cancellation/deadline between tiles. Cancellation publishes no encoder
bytes; decoder tiles accepted before cancellation remain explicitly derived and
may be discarded by the presentation consumer. A declined sink creates
backpressure without consuming that tile. Input must be supplied in chunks no
larger than the configured pending-byte window.

Default caps are 8192x8192 coded extent, 16 MiPixels, 16 channels, 64x64 tiles,
1,048,576 tiles, 16 KiB header, 1 MiB encoded tile, 256 KiB decoded tile, 512
MiB encoded stream, 256 MiB decoded stream, 32,768:1 per-tile expansion, 2 MiB
pending input, and 2^31 sample work units. Integrators should lower these per
use case. A deadline controls resource use only; it never changes normative
bytes or reconstructed samples.

## Accelerator admission and rollback

`CpuSimd` and `Spirv` are names in the receipt, not implementations. A future
accelerator needs exact decoded parity, deterministic encoder parity where it
claims normative encoding, capability/compiler/module/driver receipts, upload,
sync, readback, warm-up, memory peak, frame-time tails, energy/thermal evidence,
and device-loss/corruption negative controls on separate consumer and prosumer
profiles. It must restart the current unpublished tile on scalar CPU. Root can
roll this lane back by leaving it absent from shared CMake; no existing runtime
authority or build manifest was changed.

## Focused evidence and remaining gaps

The focused test covers a frozen stream hash, repeat encoding, one-byte input,
lossless roundtrip, bounded reconstruction error, protected alpha/motion,
four-band XYZ conversion, bad magic/version/critical flags/chunks, corruption,
truncation, trailing bytes, expansion and allocation limits, cancellation,
deadline, backpressure, and accelerator fallback receipt.

Production gaps include independent decoder/corpus review, fuzzing and
sanitizers, float16 HDR/YUV formats, seeking, temporal/reference profiles,
authenticated transport, rate-distortion comparison, standard-codec export,
renderer graph integration, device paths, and patent/license review.
