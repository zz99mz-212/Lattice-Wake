#!/usr/bin/env bash
set -euo pipefail

readonly repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
readonly work_dir="$(mktemp -d /tmp/lattice-scene3d-rx6600.XXXXXX)"
trap 'rm -rf -- "$work_dir"' EXIT
readonly cxx="${CXX:-g++}"

cd "$repo_root"
date --iso-8601=seconds
uname -a
lscpu | sed -n '1,24p'
free -h
"$cxx" --version | sed -n '1,4p'
vulkaninfo --summary | sed -n '1,140p'
bash shaders/render/build_scene3d_spirv.sh "$work_dir/scene3d.spv"

readonly common_sources=(
  native/src/universe/coordinate.cpp
  native/src/projection/projection_frame.cpp
  native/src/render/scene3d/scene3d_visual_grammar_v1.cpp
  native/src/render/scene3d/scene3d_renderer.cpp
  native/src/render/backends/vulkan/scene3d_vulkan.cpp
)
readonly common_flags=(
  -std=c++20 -O2 -Wall -Wextra -Wpedantic
  -Wconversion -Wsign-conversion -Werror -UNDEBUG -Inative/src
)
"$cxx" "${common_flags[@]}" "${common_sources[@]}" \
  native/tests/render/vulkan/scene3d_vulkan_test.cpp \
  -ldl -o "$work_dir/device-test"
"$cxx" "${common_flags[@]}" "${common_sources[@]}" \
  benchmarks/render/scene3d/scene3d_vulkan_benchmark.cpp \
  -ldl -o "$work_dir/benchmark"

"$work_dir/device-test" "$work_dir/scene3d.spv"
"$work_dir/benchmark" "$work_dir/scene3d.spv"
if command -v sensors >/dev/null 2>&1; then
  sensors
else
  echo 'sensors unavailable; energy/thermal telemetry not collected'
fi
