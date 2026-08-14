#!/usr/bin/env bash
if [[ ${1:-} == --version ]]; then
  exec "$REAL_GLSLC" --version
fi
exec "$REAL_GLSLC" -g "$@"
