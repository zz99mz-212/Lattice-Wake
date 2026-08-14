#!/usr/bin/env bash
if [[ ${1:-} == --version ]]; then
  echo 'SPIRV-Tools v2025.1 wrong-provenance'
  exit 0
fi
exec "$REAL_VALIDATOR" "$@"
