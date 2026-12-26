#!/bin/sh
# Makes web/js/gl_shaders.js from the engine's own GLSL files.
# Usage: bundle_glsl.sh ENGINE_CODE > web/js/gl_shaders.js
set -e
echo "// The 30 GLSL files of ioquake3's renderergl2, unchanged. GPLv2; see COPYING.txt."
echo "// Made by render/oracle/bundle_glsl.sh; do not edit."
echo
echo "export const SHADERS = {"
for f in "$1"/renderergl2/glsl/*.glsl; do
  name=$(basename "$f" .glsl)
  # no file may hold what a template string gives a meaning
  if grep -q '[`\$]' "$f"; then echo "$f needs escaping" >&2; exit 1; fi
  printf '  %s: `' "$name"
  tr -d '\r' < "$f"
  printf '`,\n'
done
echo "};"
