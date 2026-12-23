#!/usr/bin/env bash
# Host tests for Ufin Background Music's pure logic and the shared Ufin hand-off/config code.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
SRC="$ROOT/src"
BGM="$ROOT/ufin-bgm/src"
OUT="${OUT:-$HERE/build}"
mkdir -p "$OUT"
CXX="${CXX:-g++}"
CXXFLAGS="-std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -pthread -I$HERE -I$SRC -I$SRC/vendor -I$BGM"
status=0
run() {
    local name="$1"; shift
    echo "== $name"
    if ! $CXX $CXXFLAGS "$@" -o "$OUT/$name" 2>"$OUT/$name.build.log"; then
        echo "  BUILD FAILED (see $OUT/$name.build.log)"; head -30 "$OUT/$name.build.log"; status=1; return
    fi
    if ! "$OUT/$name"; then status=1; fi
}

run test_bgm_handoff "$HERE/test_bgm_handoff.cpp" "$SRC/bgm_handoff.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_plugin "$HERE/test_bgm_plugin.cpp" "$BGM/bgm_config.cpp" "$BGM/bgm_account.cpp" "$SRC/config_loader.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_core "$HERE/test_bgm_core.cpp" "$BGM/bgm_core.cpp" "$BGM/bgm_config.cpp" "$SRC/bgm_handoff.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_picker "$HERE/test_bgm_picker.cpp" "$SRC/bgm_handoff.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_shortcuts "$HERE/test_bgm_shortcuts.cpp" "$BGM/bgm_config.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_playerview "$HERE/test_bgm_playerview.cpp" "$SRC/bgm_handoff.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_playback_ext "$HERE/test_bgm_playback_ext.cpp" "$SRC/bgm_handoff.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_favorites "$HERE/test_bgm_favorites.cpp" "$BGM/bgm_favorites.cpp" "$SRC/vendor/cJSON.c"
run test_bgm_help "$HERE/test_bgm_help.cpp" "$BGM/bgm_config.cpp" "$SRC/vendor/cJSON.c"
exit "$status"
