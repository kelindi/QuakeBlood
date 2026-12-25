# source this: the Blood toolchain for this project
export PATH="$HOME/.blood/bin:$PATH"
QB_EMSDK=../eliminate-pro/.tools/emsdk/upstream/bin
# Native tests must use Apple clang; only wasm builds use Emscripten's clang.
qb_wasm() { BLOOD_CC=$QB_EMSDK/clang BLOOD_WASM_LD=$QB_EMSDK/wasm-ld blood build web --target wasm32-unknown-unknown --emit cdylib -o "${1:-out/quake.wasm}"; }
