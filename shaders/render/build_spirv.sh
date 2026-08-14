#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: bash shaders/render/build_spirv.sh OUTPUT.spv" >&2
  exit 64
fi

readonly source_file="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/rect_raster.comp"
readonly output_file="$1"
readonly temporary_file="${output_file}.tmp.$$"
trap 'rm -f -- "$temporary_file"' EXIT

LC_ALL=C glslc --target-env=vulkan1.3 -O -fshader-stage=compute \
  "$source_file" -o "$temporary_file"
LC_ALL=C spirv-val --target-env vulkan1.3 "$temporary_file"
mv -- "$temporary_file" "$output_file"
sha256sum "$source_file" "$output_file"
glslc --version | sed -n '1,4p'
spirv-val --version | sed -n '1,4p'
