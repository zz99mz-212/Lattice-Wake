#!/usr/bin/env bash
if [[ ${1:-} == --version ]]; then
  echo 'shaderc v2023.7 wrong-provenance'
  exit 0
fi
exec "$REAL_GLSLC" "$@"
