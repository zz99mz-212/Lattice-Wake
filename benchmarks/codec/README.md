# Spectral stream scalar baseline

This is a focused in-memory CPU scalar receipt for `LSC-007`; it is not a codec
speed, compression, energy, thermal, real-time, SIMD, GPU, or release claim.
The patterned lossless input is deliberately incompressible enough that the
reference RLE normally selects raw tiles.

Measured 2026-08-13 on Linux 7.0.0-28-generic, AMD Ryzen 7 2700X (8 cores/16
threads, 2.2-3.7 GHz), 64,200 MiB RAM, GCC 13.3.0. The benchmark is serial. One
encode/decode warm-up is excluded, followed by three measured iterations.
Decode is fed in 64 KiB chunks. No disk I/O, upload, synchronization, readback,
shader compilation, or accelerator dispatch occurs.

Compile command and cost:

```sh
/usr/bin/time -f 'compile_elapsed_s=%e compile_max_rss_kib=%M' \
  g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Wconversion -I native/src \
  native/src/codec/spectral/spectral_stream.cpp \
  benchmarks/codec/spectral_stream_benchmark.cpp \
  -o /tmp/latticewake_spectral_stream_benchmark_receipt
```

Receipt: 4.49 s compile elapsed, 239,152 KiB compiler peak RSS.

Run command:

```sh
/usr/bin/time -v /tmp/latticewake_spectral_stream_benchmark
```

| Profile | Payload | Encode mean | Decode mean | Raw bytes | Stream bytes | Codec scratch | Process peak RSS |
|---|---:|---:|---:|---:|---:|---:|---:|
| consumer-1080p | 1920x1080, XYZ+alpha uint16 | 409.058 ms | 309.904 ms | 16,588,800 | 16,652,204 | 32,768 B | 68,436 KiB at this point |
| prosumer-1440p-spectral | 2560x1440, 6-band+alpha uint16 | 1303.44 ms | 998.975 ms | 51,609,600 | 51,721,425 | 57,344 B | 190,928 KiB aggregate peak |

The overall run used 11.69 s user, 0.40 s system, 12.11 s wall, 99% CPU, zero
reported filesystem input/output, and 190,928 KiB maximum RSS. The benchmark
verified decoder completion, per-tile checksums, aggregate checksum, and decoded
byte totals. It did not retain the decoded frame, so the RSS is a codec streaming
path observation rather than a full render-consumer memory peak.

Energy and temperature counters were not available through this focused
portable harness; no energy/thermal conclusion is made. Tail latency needs many
more samples under controlled clocks and contention. The scalar baseline misses
60 fps for both profiles and therefore establishes correctness/resource evidence
only. Future SIMD/SPIR-V work must beat the full encode/decode path, including
warm-up, transfer, synchronization and readback, on separately named devices.
