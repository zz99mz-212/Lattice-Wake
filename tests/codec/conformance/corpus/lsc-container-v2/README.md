# LSC container v2 independent conformance corpus

This is the access-separated LSC-002A corpus for the public
`docs/architecture/lsc-container-v2.md` contract.  The decoder and fixture
builder are independent of `native/src/codec/bitstream`, encoder, decoder, and
their tests.  The decoder verifies only the bounded outer container and emits
caller-owned semantic trace records; `SLCE` payload bytes remain opaque and are
never treated as simulation, save, replay, topology, or presentation authority.

## Frozen valid stream

`lsc_container_v2_reference_decoder_test.cpp` constructs the fixed valid stream
with explicit little-endian writes and an independent CRC32C implementation.
It is not produced by a production writer or by a generated tool.  The stream
has 1 descriptor, 2 basis entries, 1 audio descriptor, 1 intra frame, 2 slices,
1 index segment, and 1 footer.  Its exact length is 1,223 bytes and its
committed chunk offsets are:

| Record | Offset | Payload bytes | Chunk ID |
| --- | ---: | ---: | ---: |
| preamble | 0 | 64 | — |
| `DESC` | 64 | 112 | 1 |
| `BASI` | 248 | 80 | 2 |
| `AUDD` | 400 | 64 | 3 |
| `FRAM` | 536 | 144 | 10 |
| `SLCE` | 752 | 4 | 11 |
| `SLCE` | 828 | 3 | 12 |
| `INDX` | 903 | 112 | 20 |
| `FOOT` | 1087 | 64 | 21 |

The fixture binds the preamble and `DESC` semantic digest to bytes
`a0 a1 … bf`, topology contract magic `MOB1`, topology version `1`, normal
orientation, and basis family `DCT1`.  The descriptor topology hash is the
nonzero byte sequence `30 31 … 4f`.  The expected trace has ten events:

```text
DESC, BASI, AUDD, FRAM, SLCE, SLCE, INDX, INDEX, INDEX, FOOT
```

`CRC32C("123456789") == e3069283` is also asserted independently.

## Corpus field layout

The public architecture freezes record sizes and the common physical header.
For the independent frozen corpus, fixed record payload fields are assigned as
follows so that every semantic binding is represented without an allocation:

- `DESC` (112 bytes): coded/display width and height at 0/4/8/12, tile width
  and height at 16/18, profile/channels at 20/22, timebase at 24/28, topology
  magic/version at 32/36, orientation/seam at 38/39, basis family at 40,
  topology descriptor hash at 44–75, and semantic digest at 76–107. 108–111
  are reserved zero.
- `BASI`: a 16-byte header (channel count, basis version/family, topology
  magic, orientation/seam, reserved zero) followed by 32-byte entries.  Each
  entry has an ordinal, bounded support, nonzero unit/normalization identity,
  and a nonzero 16-byte identity tail.
- `AUDD` (64 bytes): topology/version/orientation/seam at 0–7, spectral and
  spatial basis at 8/12, object/voice/cue counts at 16/18/20, reserved flags at
  22, time-frequency declaration at 24/36, sample rate at 28, phase at 32,
  and zero reserved tails.
- `FRAM` (144 bytes): duration, frame type, reference count, zero flags,
  decoded bound, and sixteen fixed 64-bit reference slots.  Predictive
  references must resolve to lower previously traced frame IDs.
- `INDX`: a 16-byte header (entry count/version/orientation and zero reserved
  fields) followed by 48-byte entries containing target offset/ID, frame, PTS,
  slice, track, reflected/recovery attributes, and payload bytes.
- `FOOT` (64 bytes): final index offset, final chunk count, exact stream
  length, descriptor chunk ID, and the 32-byte semantic digest.

Every chunk uses the specification's 72-byte header.  Header CRC32C covers
bytes 0–67; payload CRC32C covers the opaque payload.  All lengths, products,
offsets, count caps, mandatory order, chunk IDs, reserved fields, and CRCs are
checked before a trace event is published.

## Hostile cases

The focused test mutates copies of the frozen stream and expects these
fail-closed outcomes:

- footer truncation → `Truncated`;
- payload byte corruption → `InvalidPayloadCrc`;
- `UINT64_MAX` slice length → `ResourceLimit` before access;
- nonzero common-header reserved field → `ReservedNonZero`;
- unknown critical FourCC → `UnknownCriticalChunk`;
- duplicate chunk ID → `DuplicateChunkId`;
- BASI topology-family mutation → `BasisBindingMismatch`;
- reflected slice under normal descriptor → `OrientationMismatch`;
- swapped index entries → `InvalidIndexOrder`;
- recovery-root disagreement between slice and index → `InvalidIndex`;
- footer index identity mutation → `InvalidFooter`;
- current-frame predictive reference → `InvalidReference`;
- `UINT32_MAX` index count → `InvalidIndex` without untrusted storage;
- a one-entry noncritical extension after mandatory metadata remains valid;
- a live prefix ending after `SLCE` returns `LiveIncomplete` and is never
  marked committed;
- a one-event caller trace span returns `TraceCapacity` without publication.

## Narrow build seam

No shared CMake file is changed in this lane.  Root may register the two source
files as a standalone test target with the existing `latticewake_test` helper:

```cmake
latticewake_test(lsc_container_v2_reference_decoder_conformance
  tests/codec/conformance/reference/lsc_container_v2_reference_decoder.cpp
  tests/codec/conformance/lsc_container_v2_reference_decoder_test.cpp)
target_include_directories(lsc_container_v2_reference_decoder_conformance
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tests/codec/conformance)
```

The owning narrow evidence is:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
  -Itests/codec/conformance -Itests/codec/conformance/reference \
  tests/codec/conformance/reference/lsc_container_v2_reference_decoder.cpp \
  tests/codec/conformance/lsc_container_v2_reference_decoder_test.cpp \
  -o /tmp/lsc_container_v2_reference_decoder_test
/tmp/lsc_container_v2_reference_decoder_test

g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -Itests/codec/conformance -Itests/codec/conformance/reference \
  tests/codec/conformance/reference/lsc_container_v2_reference_decoder.cpp \
  tests/codec/conformance/lsc_container_v2_reference_decoder_test.cpp \
  -o /tmp/lsc_container_v2_reference_decoder_test_san
/tmp/lsc_container_v2_reference_decoder_test_san
```

The production codec differential comparison is intentionally a later root
integration step.  It must compare semantic traces and must not make this
reference decoder depend on production headers or helpers.
