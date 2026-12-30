#!/usr/bin/env bash
# Web build: todi18n-work -> WebAssembly (GLES2 -> WebGL2) + site shell.
# Usage: ./build-web.sh [--clean]
set -euo pipefail
cd "$(dirname "$0")"
source emsdk/emsdk_env.sh >/dev/null 2>&1

SRC=../todi18n-work
BUILD=build
OUT=site

if [[ "${1:-}" == "--clean" ]]; then
  rm -rf "$BUILD"
fi

# Only the zh-TW language pack is preloaded (37MB for all languages is
# too much for a first load; other languages can be fetched on demand
# later). Scenes are tiny. Game assets (game/) are NOT included: they
# arrive via the asset pipeline (see report), never from this script.
mkdir -p preload/lang preload/scenes
cp "$SRC"/lang/zh-TW.* preload/lang/
cp "$SRC"/scenes/*.scene preload/scenes/ 2>/dev/null || true
# Language menu scans lang/; keep the catalogue files it needs.
for f in "$SRC"/lang/*.toml; do cp "$f" preload/lang/ 2>/dev/null || true; done

emcmake cmake -S "$SRC" -B "$BUILD" -G "Unix Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DTOD_ALLOW_64BIT=ON \
  -DTOD_SDL_GPU=OFF \
  -DCMAKE_CXX_FLAGS="-fexceptions" \
  -DCMAKE_C_FLAGS="-fexceptions" \
  -DCMAKE_EXE_LINKER_FLAGS="-fexceptions -sASSERTIONS=${TOD_WEB_ASSERTIONS:-0} -sASYNCIFY -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sMAXIMUM_MEMORY=2147483648 -sFORCE_FILESYSTEM=1 -sEXPORTED_FUNCTIONS=_main,_malloc,_free,_tod_web_ime_editing,_tod_web_ime_commit,_tod_web_ime_commit_timed,_tod_web_ime_cancel,_tod_web_ime_backspace -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,lengthBytesUTF8,stringToUTF8 -sENVIRONMENT=web --preload-file $PWD/preload/lang@/lang --preload-file $PWD/preload/scenes@/scenes"

cmake --build "$BUILD" --target tod -j2

cp "$BUILD/src/port/tod.js" "$OUT/tod.js"
cp "$BUILD/src/port/tod.wasm" "$OUT/tod.wasm"
cp "$BUILD/src/port/tod.data" "$OUT/tod.data" 2>/dev/null || true
ls -lh "$OUT"
