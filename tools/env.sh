# source this from the root of the repository: the Blood toolchain for this project
export PATH="$HOME/.blood/bin:$PATH"
# The folder with Emscripten's clang and wasm-ld, for web/build.sh. Set it here, or in tools/local.sh, which git ignores.
if [ -f tools/local.sh ]; then . tools/local.sh; fi
if [ -z "${QB_EMSDK:-}" ] && [ -n "${EMSDK:-}" ]; then QB_EMSDK="$EMSDK/upstream/bin"; fi
# Native tests must use Apple clang; only wasm builds (web/build.sh) use Emscripten's.
# Builds the page's module, from the worktree's folder: qb_wasm [output]
qb_wasm() { web/build.sh "$@"; }
