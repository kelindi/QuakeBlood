#!/bin/sh
# Builds the browser module: web/build.sh [output], out/quake.wasm by default.
set -e
cd "$(dirname "$0")/.."
. tools/env.sh
export QB_EMSDK
mkdir -p "$(dirname "${1:-out/quake.wasm}")"
BLOOD_CC="$QB_EMSDK/clang" BLOOD_WASM_LD="$PWD/web/wasm-ld.sh" \
  blood build web --target wasm32-unknown-unknown --emit cdylib -o "${1:-out/quake.wasm}"
