#!/usr/bin/env sh
# Builds the browser version: compiles the engine to WebAssembly into web/.
# Requires Emscripten (https://emscripten.org): emcc must be on the PATH.
# Serve the web/ folder with any static file server to play locally, e.g.
#   python -m http.server -d web 8000
set -e
cd "$(dirname "$0")"

emcc -O3 -flto -std=gnu11 -DNDEBUG -Wall -Isrc/engine \
    src/engine/*.c src/web/api.c \
    -o web/refined.js \
    -sMODULARIZE=1 -sEXPORT_NAME=createRefined \
    -sENVIRONMENT=web,worker \
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 -sSTACK_SIZE=8388608 \
    -sEXPORTED_RUNTIME_METHODS=cwrap,UTF8ToString

echo "Build OK: web/refined.js + web/refined.wasm"
