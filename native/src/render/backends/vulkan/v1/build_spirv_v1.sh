#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: $0 OUTPUT.spv" >&2
  exit 64
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output=$1
compiler=${GLSLC:-glslc}
validator=${SPIRV_VAL:-spirv-val}
manifest="$script_dir/shader_identity_v1.manifest"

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
  echo "shader identity manifest is missing or noncanonical" >&2
  exit 65
fi

schema_version=$(manifest_value schema_version)
expected_source=$(manifest_value source_sha256)
expected_spirv=$(manifest_value spirv_sha256)
expected_compiler=$(manifest_value compiler_id)
expected_validator=$(manifest_value validator_id)
target_env=$(manifest_value target_env)
entry_point=$(manifest_value entry_point)
workgroup_x=$(manifest_value workgroup_x)
workgroup_y=$(manifest_value workgroup_y)
workgroup_z=$(manifest_value workgroup_z)

if [[ "$schema_version" != 1 || "$target_env" != vulkan1.3 ||
      "$entry_point" != main || "$workgroup_x" != 8 ||
      "$workgroup_y" != 8 || "$workgroup_z" != 1 ]]; then
  echo "unsupported shader identity contract" >&2
  exit 65
fi
if ! grep -Fqx 'layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;' \
    "$script_dir/procedural_scene_v1.comp" ||
   ! grep -Fqx 'void main() {' "$script_dir/procedural_scene_v1.comp"; then
  echo "shader entry point/workgroup does not match identity contract" >&2
  exit 65
fi

actual_source=$(sha256sum "$script_dir/procedural_scene_v1.comp" | awk '{print $1}')
compiler_id=$("$compiler" --version | sed -n '1p')
validator_id=$("$validator" --version | sed -n '1p')
if [[ "$actual_source" != "$expected_source" ]]; then
  echo "shader source SHA-256 mismatch" >&2
  exit 66
fi
if [[ "$compiler_id" != "$expected_compiler" ]]; then
  echo "shader compiler identity mismatch" >&2
  exit 67
fi
if [[ "$validator_id" != "$expected_validator" ]]; then
  echo "SPIR-V validator identity mismatch" >&2
  exit 67
fi

"$compiler" --target-env=vulkan1.3 -O -fshader-stage=compute \
  "$script_dir/procedural_scene_v1.comp" -o "$output"
"$validator" --target-env vulkan1.3 "$output"

actual_spirv=$(sha256sum "$output" | awk '{print $1}')
if [[ "$actual_spirv" != "$expected_spirv" ]]; then
  echo "validated SPIR-V SHA-256 mismatch" >&2
  exit 68
fi

printf 'schema_version=%s\n' "$schema_version"
printf 'source_sha256=%s\n' "$actual_source"
printf 'spirv_sha256=%s\n' "$actual_spirv"
printf 'compiler_id=%s\n' "$compiler_id"
printf 'validator_id=%s\n' "$validator_id"
printf 'target_env=%s entry_point=%s workgroup=%sx%sx%s\n' \
  "$target_env" "$entry_point" "$workgroup_x" "$workgroup_y" "$workgroup_z"
