# source this: the Blood toolchain for this project
export PATH="$HOME/.blood/bin:$PATH"
QB_EMSDK=../eliminate-pro/.tools/emsdk/upstream/bin
# Native tests must use Apple clang; only wasm builds (web/build.sh) use Emscripten's.
# Builds the page's module, from the worktree's folder: qb_wasm [output]
qb_wasm() { web/build.sh "$@"; }
