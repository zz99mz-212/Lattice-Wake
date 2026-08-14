#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: bash shaders/render/build_scene3d_spirv.sh OUTPUT.spv" >&2
  exit 64
fi

readonly script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly source_file="$script_dir/scene3d.comp"
readonly manifest="$script_dir/scene3d_identity_v1.manifest"
readonly output_file="$1"
readonly temporary_file="${output_file}.tmp.$$"
trap 'rm -f -- "$temporary_file"' EXIT

manifest_value() {
  local key=$1
  local count
  count=$(grep -c "^${key}=" "$manifest" || true)
  if [[ "$count" != 1 ]]; then
    echo "shader identity manifest must contain exactly one ${key}" >&2
    exit 65
  fi
  sed -n "s/^${key}=//p" "$manifest"
}

export LC_ALL=C
if [[ ! -f "$manifest" || $(wc -l <"$manifest") -ne 10 ]]; then
  echo "Scene3D shader identity manifest is missing or noncanonical" >&2
  exit 65
fi

readonly schema_version=$(manifest_value schema_version)
readonly expected_source=$(manifest_value source_sha256)
readonly expected_spirv=$(manifest_value spirv_sha256)
readonly expected_compiler=$(manifest_value compiler_id)
readonly expected_validator=$(manifest_value validator_id)
readonly target_env=$(manifest_value target_env)
readonly entry_point=$(manifest_value entry_point)
readonly workgroup_x=$(manifest_value workgroup_x)
readonly workgroup_y=$(manifest_value workgroup_y)
readonly workgroup_z=$(manifest_value workgroup_z)

if [[ "$schema_version" != 1 || "$target_env" != vulkan1.3 ||
      "$entry_point" != main || "$workgroup_x" != 64 ||
      "$workgroup_y" != 1 || "$workgroup_z" != 1 ]]; then
  echo "unsupported Scene3D shader identity contract" >&2
  exit 65
fi
if ! grep -Fqx \
    'layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;' \
    "$source_file" || ! grep -Fqx 'void main() {' "$source_file"; then
  echo "Scene3D shader entry point/workgroup does not match identity contract" >&2
  exit 65
fi

readonly actual_source=$(sha256sum "$source_file" | awk '{print $1}')
readonly compiler_id=$(glslc --version | sed -n '1p')
readonly validator_id=$(spirv-val --version | sed -n '1p')
if [[ "$actual_source" != "$expected_source" ]]; then
  echo "Scene3D shader source SHA-256 mismatch" >&2
  exit 66
fi
if [[ "$compiler_id" != "$expected_compiler" ]]; then
  echo "Scene3D shader compiler identity mismatch" >&2
  exit 67
fi
if [[ "$validator_id" != "$expected_validator" ]]; then
  echo "Scene3D SPIR-V validator identity mismatch" >&2
  exit 67
fi

glslc --target-env=vulkan1.3 -O -fshader-stage=compute \
  "$source_file" -o "$temporary_file"
spirv-val --target-env vulkan1.3 "$temporary_file"
readonly actual_spirv=$(sha256sum "$temporary_file" | awk '{print $1}')
if [[ "$actual_spirv" != "$expected_spirv" ]]; then
  echo "validated Scene3D SPIR-V SHA-256 mismatch" >&2
  exit 68
fi
mv -- "$temporary_file" "$output_file"

printf 'schema_version=%s\n' "$schema_version"
printf 'source_sha256=%s\n' "$actual_source"
printf 'spirv_sha256=%s\n' "$actual_spirv"
printf 'compiler_id=%s\n' "$compiler_id"
printf 'validator_id=%s\n' "$validator_id"
printf 'target_env=%s entry_point=%s workgroup=%sx%sx%s\n' \
  "$target_env" "$entry_point" "$workgroup_x" "$workgroup_y" "$workgroup_z"
