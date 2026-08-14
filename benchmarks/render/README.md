# Vulkan offscreen matched benchmark

`vulkan_offscreen_benchmark.cpp` measures the exact same immutable 64-record,
320x180 frame through the scalar CPU reference and Vulkan candidate. It uses 20
warm-up frames and 200 measured frames, verifies every RGBA byte, and reports
total-path p95 plus initialization, upload, queue/fence synchronization,
readback and peak device allocation. Resource creation/destruction is included
in GPU total-path time. CPU wins a tie.

Run `bash benchmarks/render/run_rx6600_receipt.sh` serially on the named RX6600
and capture stdout as the raw receipt; do not hand-edit it. The runner also
records timestamp, OS/kernel, CPU topology, RAM, compiler, Vulkan devices,
driver, shader identities, parity/device-loss negatives and available thermal
telemetry. This benchmark makes no acceleration claim until that command
completes and the printed `vulkan_admitted` value is true.
