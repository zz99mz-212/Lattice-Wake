#!/usr/bin/env bash
set -euo pipefail

readonly repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
readonly work_dir="$(mktemp -d /tmp/lattice-rx6600-receipt.XXXXXX)"
trap 'rm -rf -- "$work_dir"' EXIT
readonly cxx="${CXX:-g++}"

cd "$repo_root"
echo '=== host ==='
date --iso-8601=seconds
uname -a
lscpu | sed -n '1,24p'
free -h
"$cxx" --version | sed -n '1,4p'
echo '=== vulkan ==='
vulkaninfo --summary | sed -n '1,140p'
echo '=== shader ==='
bash shaders/render/build_spirv.sh "$work_dir/rect_raster.spv"
echo '=== compile ==='
"$cxx" -std=c++20 -O2 -Wall -Wextra -Wpedantic \
  -Wconversion -Wsign-conversion -Werror -Inative/src \
  native/src/render/core/render_core.cpp \
  native/src/render/backends/vulkan/vulkan_offscreen_backend.cpp \
  native/tests/render/vulkan/vulkan_backend_device_test.cpp \
  -lvulkan -o "$work_dir/device-test"
"$cxx" -std=c++20 -O2 -Wall -Wextra -Wpedantic \
  -Wconversion -Wsign-conversion -Werror -Inative/src \
  native/src/render/core/render_core.cpp \
  native/src/render/backends/vulkan/vulkan_offscreen_backend.cpp \
  benchmarks/render/vulkan_offscreen_benchmark.cpp \
  -lvulkan -o "$work_dir/benchmark"
echo '=== parity-and-negative-controls ==='
"$work_dir/device-test" "$work_dir/rect_raster.spv"
echo '=== matched-benchmark ==='
"$work_dir/benchmark" "$work_dir/rect_raster.spv"
echo '=== optional-thermal ==='
if command -v sensors >/dev/null 2>&1; then
  sensors
else
  echo 'sensors unavailable; energy/thermal telemetry not collected'
fi
