# LSC container v2 bounded gate

Status: LSC-002A focused CPU reference container, seek, and recovery contract.
This is not the transform, prediction, quantization, entropy, compression,
rate-control, quality, GPU, or playback implementation. The container carries
opaque slice payloads and never becomes simulation, save, replay, topology, or
presentation authority.

Interoperability status (2026-08-13): the production implementation and the
first access-separated decoder each passed their own focused suites but failed
the first bidirectional probe because their payload maps differed. The field
tables below froze the production v2 map as the public contract. After the
independent decoder was realigned to this specification, the negative-controlled
differential target passed production-writer to independent-reader and
independent-literal to production-reader with identical bounded commit-only
structural traces. This is E1 outer-container interoperability, not evidence of
payload transforms, compression, quality, playback, fuzz qualification,
authentication or device performance.

## Authority and binding

The v2 family identity is `LSC 0x1a`, major `2`, minor `0`. All integers are
pointer-free little-endian fields. `DESC` binds a caller-supplied 32-byte
semantic descriptor digest, the exact `mobius_topology_v1` contract magic,
version and derived-presentation authority, a nonzero topology descriptor hash,
the topology and seam orientation, and the spectral basis family. `BASI` and
`AUDD` must repeat that basis/topology meaning. The implementation calculates
no semantic digest and introduces no crypto dependency; the caller that owns
the specification supplies and verifies those bytes. CRC32C detects accidental
corruption only and is explicitly not authentication.

The scalar CPU parser/writer is the correctness path. It allocates nothing:
output, pending input, basis entries, seek index, index scratch, and chunk/frame identity
sets are caller-provided bounded spans. A slice sink receives verified derived
presentation bytes only after its header, length, CRC32C, frame binding, and
resource declarations pass. Rejecting the sink is resumable backpressure and
does not publish the slice or advance its index. Codec data cannot mutate
canonical gameplay.

## Frozen physical layout

The 64-byte preamble is:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 4 | family magic `4c 53 43 1a` |
| 4 | 2 | major `2` |
| 6 | 2 | minor `0` |
| 8 | 2 | preamble bytes `64` |
| 10 | 2 | chunk-header bytes `72` |
| 12 | 4 | flags; bit 0 is explicit live-incomplete mode |
| 16 | 32 | caller-supplied semantic digest |
| 48 | 8 | first chunk offset, exactly `64` |
| 56 | 8 | committed `FOOT` offset, or zero only in live mode |

Every chunk has a 72-byte header:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 4 | FourCC |
| 4 | 2 | header bytes `72` |
| 6 | 2 | header-layout version `0` |
| 8 | 4 | critical/recovery-root/reflected flags |
| 12 | 4 | reserved zero |
| 16 | 8 | nonzero chunk ID |
| 24 | 8 | payload bytes |
| 32 | 8 | maximum decoded bytes for this unit |
| 40 | 2 | track, below 16 |
| 42 | 2 | reference count, at most 16 |
| 44 | 4 | slice ID, below 4,096 |
| 48 | 8 | frame ID |
| 56 | 8 | signed presentation timestamp |
| 64 | 4 | payload CRC32C |
| 68 | 4 | CRC32C of header bytes 0–67 |

Payload offsets are derived as `chunk offset + 72`; `INDX` carries verified
absolute chunk offsets. All additions and products are checked before access or
publication.

Mandatory committed order is `DESC`, `BASI`, `AUDD`, one or more `FRAM`/`SLCE`
units, `INDX`, then `FOOT`. Known chunks are critical. Unknown critical chunks
reject. Unknown non-critical chunks may be skipped only after mandatory
metadata. Duplicated IDs, nonzero reserved fields, noncanonical order, basis or
orientation mismatches, and predictive references to the current/future frame
reject. Requiring references to lower frame IDs makes this first bounded gate a
DAG and rejects cycles without allocating an untrusted graph.

The following payload layouts are the authoritative v2 wire contract. They
are intentionally specified field by field so an independent implementation
does not have to inspect the production encoder or decoder. Unless a table
says otherwise, a reserved byte or word is zero. All metadata chunks and
`FRAM` set `decoded bytes == payload bytes` in the common header. Their track,
reference, slice, frame and timestamp header fields are zero except that
`FRAM` carries its track, reference count, frame and timestamp there. `SLCE`
is the only chunk whose recovery-root/reflected flags are meaningful.

`DESC` is exactly 112 bytes:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 2 | descriptor layout version, exactly `1` |
| 2 | 2 | nonzero profile |
| 4 | 1 | topology: planar `1`, Mobius `2` |
| 5 | 1 | seam orientation: normal `1`, reflected `2` |
| 6 | 1 | channel count, 1--64 |
| 7 | 1 | nonzero bytes per sample |
| 8 | 4 | coded width |
| 12 | 4 | coded height |
| 16 | 4 | display width |
| 20 | 4 | display height |
| 24 | 2 | tile width |
| 26 | 2 | tile height |
| 28 | 4 | timebase numerator |
| 32 | 4 | timebase denominator |
| 36 | 8 | nonzero stream ID |
| 44 | 8 | nonzero basis-family ID |
| 52 | 4 | Mobius topology-contract magic |
| 56 | 2 | topology-contract major |
| 58 | 2 | topology-contract minor |
| 60 | 8 | derived-presentation topology authority |
| 68 | 8 | nonzero topology-descriptor hash |
| 76 | 32 | semantic digest, identical to the preamble |
| 108 | 4 | reserved zero |

`BASI` has a 16-byte header followed by 32 bytes per channel (at most 64):

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 8 | basis-family ID, identical to `DESC` |
| 8 | 2 | entry count, identical to `DESC.channel count` |
| 10 | 2 | entry bytes, exactly `32` |
| 12 | 4 | reserved zero |

Each entry is relative to byte 16 plus `entry index * 32`:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 8 | unique nonzero basis ID |
| 8 | 1 | nonzero support-unit code |
| 9 | 3 | reserved zero |
| 12 | 8 | signed little-endian support minimum |
| 20 | 8 | signed little-endian support maximum, greater than minimum |
| 28 | 4 | nonzero Q30 normalization |

`AUDD` is exactly 64 bytes:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 2 | audio-descriptor layout version, exactly `1` |
| 2 | 1 | topology, identical to `DESC` |
| 3 | 1 | seam orientation, identical to `DESC` |
| 4 | 1 | nonzero phase-policy code |
| 5 | 1 | object count, at most 8 |
| 6 | 1 | rendered voice count, at most 32 |
| 7 | 1 | critical cue count, not greater than object count |
| 8 | 4 | sample rate in Hz, 8,000--384,000 |
| 12 | 2 | time bins, 1--4,096 |
| 14 | 2 | nonzero frequency bins |
| 16 | 8 | spectral basis ID, identical to `DESC` basis family |
| 24 | 8 | nonzero spatial basis ID |
| 32 | 8 | nonzero object-layout ID |
| 40 | 4 | signed Q31 seam phase turn |
| 44 | 2 | hidden-axis signature mask; upper four bits zero |
| 46 | 18 | reserved zero |

`FRAM` is exactly 144 bytes. Its common header carries track, reference count,
frame ID and timestamp. The payload is:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 8 | nonzero duration |
| 8 | 1 | frame type: intra `1`, predictive `2` |
| 9 | 7 | reserved zero |
| 16 | 128 | sixteen little-endian 64-bit reference slots |

Only the first common-header reference-count slots are active. Active IDs are
unique, nonzero, less than the current frame ID, and already present in the
stream. Unused slots are zero. An intra frame has no references.

`SLCE` has an opaque payload and therefore no payload-field table in v2. Its
common header is the complete declaration: track/frame/timestamp bind it to
the immediately preceding `FRAM`; slice ID is below 4,096; decoded bytes are
the bounded derived-presentation size; flags declare recovery root and normal
or reflected orientation. Planar descriptors accept only normal slices. A
Mobius descriptor may carry normal and reflected slices; the per-slice flag is
not required to equal the descriptor seam orientation.

`INDX` has a 16-byte segment header:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 4 | entry count, 1--16,384 |
| 4 | 2 | entry bytes, exactly `48` |
| 6 | 2 | reserved zero |
| 8 | 8 | previous-index absolute offset, zero in this first bounded gate |

Each entry is relative to byte 16 plus `entry index * 48`:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 2 | track ID |
| 2 | 1 | orientation: normal `1`, reflected `2` |
| 3 | 1 | flags; bit 0 recovery root, all other bits zero |
| 4 | 4 | slice ID |
| 8 | 8 | signed presentation timestamp |
| 16 | 8 | frame ID |
| 24 | 8 | chunk ID |
| 32 | 8 | absolute chunk offset |
| 40 | 8 | decoded bytes |

Entries are strictly ordered by `(track, pts, frame, slice)` and reproduce the
verified `SLCE` stream exactly.

`FOOT` is exactly 64 bytes:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 8 | final `INDX` absolute chunk offset |
| 8 | 8 | final chunk count including `FOOT` |
| 16 | 8 | exact committed stream bytes |
| 24 | 8 | `DESC` chunk ID |
| 32 | 32 | semantic digest, identical to preamble and `DESC` |

These layouts freeze the current v2 contract. A future incompatible payload
map requires a new container major version; it cannot be smuggled into v2 by
changing an implementation or conformance fixture.

`FOOT` is written and checked before the preamble is changed from live to
committed. Callers publish only the writer's returned published span after
`commit()` succeeds. Explicit live mode retains a zero footer offset and
finishes with `LiveIncomplete`; it is never reported as a committed artifact.

## Limits and streaming behavior

The gate enforces 12,288×6,480 metadata, 64 channels, 4,096 slices per frame,
16 references, 16 tracks, headers no larger than 4 KiB, metadata no larger than
2 MiB, payload and decoded slice no larger than 16 MiB, an index segment no
larger than 1 MiB/16,384 entries, resident index no larger than 64 MiB, pending
input no larger than 32 MiB, scratch no larger than 64 MiB, and a decoded
presentation window no larger than 512 MiB. Native 12K is therefore a metadata
level: neither reader nor writer allocates `width × height × channels` or a
whole frame.

Incremental input, including one byte at a time, is accepted. Cancellation and
deadline checks occur before consuming each feed and during bounded recovery
scans. Cancellation consumes zero bytes and is resumable when the caller clears
the token. A complete verified slice retained under sink backpressure is
retried without reparsing or duplicate publication. A corrupt slice is never
silently concealed as verified output.

Seek uses the resident verified index and requires the caller to repeat the
semantic digest, basis family, topology descriptor hash, topology, and desired
orientation. Recovery scans at most the caller-declared window (capped at 32
MiB) and returns only a `SLCE` carrying the recovery-root flag whose complete
header and payload CRC32C pass. The result reports skipped bytes explicitly;
recovery is not concealment and does not publish data.

## Focused integration seam

Root can extend the existing codec target and focused-test registration with
this exact seam:

```cmake
add_library(latticewake_spectral_codec STATIC
  src/codec/spectral/spectral_stream.cpp
  src/codec/mobius/mobius_topology_v1.cpp
  src/codec/bitstream/lsc_container_v2.cpp
  src/codec/encoder/lsc_container_writer_v2.cpp
  src/codec/decoder/lsc_container_reader_v2.cpp)

latticewake_test(lsc_container_v2_test
  tests/codec/bitstream/lsc_container_v2_test.cpp)
target_link_libraries(lsc_container_v2_test
  PRIVATE latticewake_spectral_codec)
```

The target's existing public `src` include directory, warning policy, and the
`latticewake_test` helper remain authoritative. This lane intentionally does
not edit `native/CMakeLists.txt`; root owns that shared integration.

Rollback is to omit the v2 target and continue using the existing v1 scalar
spectral stream, uncompressed derived field caches, or established media
fallbacks. The next dependency is an independent decoder/conformance corpus,
then the separately bounded LSC transform/entropy work; production consumers
remain LSC-004 work.
