#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: $0 BUILD_SCRIPT" >&2
  exit 64
fi

build_script=$1
script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
test_dir=$(mktemp -d /tmp/latticewake-shader-identity-v1.XXXXXX)
trap 'rm -rf -- "$test_dir"' EXIT
real_glslc=$(command -v glslc)
real_validator=$(command -v spirv-val)

"$build_script" "$test_dir/accepted.spv" >/dev/null

if REAL_GLSLC="$real_glslc" \
    GLSLC="$script_dir/wrong_version_glslc_v1_fixture.sh" \
    "$build_script" "$test_dir/wrong-version.spv" >/dev/null 2>&1; then
  echo "wrong compiler provenance was accepted" >&2
  exit 1
fi

if REAL_GLSLC="$real_glslc" \
    GLSLC="$script_dir/wrong_output_glslc_v1_fixture.sh" \
    "$build_script" "$test_dir/wrong-output.spv" >/dev/null 2>&1; then
  echo "wrong validated SPIR-V digest was accepted" >&2
  exit 1
fi

if REAL_VALIDATOR="$real_validator" \
    SPIRV_VAL="$script_dir/wrong_validator_v1_fixture.sh" \
    "$build_script" "$test_dir/wrong-validator.spv" >/dev/null 2>&1; then
  echo "wrong validator provenance was accepted" >&2
  exit 1
fi

echo "Vulkan v1 shader identity build contracts passed"
