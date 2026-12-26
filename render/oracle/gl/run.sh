#!/bin/sh
# Builds the demo scenes with the render package and draws them with a real OpenGL ES 3 driver, checking
# every call the way a browser would. Leaves one PNG per scene. Not part of the ordinary tests, and not yet
# run: only demo.txt has been type-checked.
#
# Usage: run.sh OUT ANGLE
#   OUT    a folder for everything this makes
#   ANGLE  a folder with libEGL.dylib and libGLESv2.dylib, the library browsers draw WebGL with. Any
#          Electron application has one: Contents/Frameworks/Electron Framework.framework/Libraries
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
mkdir -p "$1/demo/demo" "$1/frames"
out=$(cd "$1" && pwd)
rm -rf "$out/demo/q" "$out/demo/render"
mkdir "$out/demo/q" "$out/demo/render"
cp "$root"/q/*.blood "$out/demo/q"
cp "$root"/render/*.blood "$out/demo/render"
echo 'Workspace { members: ["q", "render", "demo"] }' > "$out/demo/workspace.blood"
echo 'Package { name: "demo", caps: [.Fs, .Env, .Stdio, .Clock], deps: [Dep { name: "q" }, Dep { name: "render" }] }' > "$out/demo/demo/package.blood"
cp "$here/demo.txt" "$out/demo/demo/main.blood"
(cd "$out/demo" && blood build demo.main -o "$out/demo.exe")
"$out/demo.exe" "$out/frames"
clang -O1 -o "$out/angle" "$here/angle.c"
node "$here/play.mjs" "$out" "$2"
