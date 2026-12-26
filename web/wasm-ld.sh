#!/bin/sh
# wasm-ld, with the page's functions (js_*) left for the browser to supply. The flag cannot go in package.blood:
# there it would also reach the native linker that builds this package's tests.
exec "$QB_EMSDK/wasm-ld" "$@" --allow-undefined
