#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-c++}
mkdir -p build/tests
"$CXX" -std=c++17 -Wall -Wextra -Werror -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Isrc tests/test_clipping.cpp -o build/tests/test_clipping
detect_leaks=1
if [ "$(uname -s)" = Darwin ]; then
    detect_leaks=0
fi
ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_clipping

CC=${CC:-cc}
"$CC" -std=c11 -Wall -Wextra -Werror -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Isrc tests/test_map_render.c src/map_renderer.c \
    -o build/tests/test_map_render
ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_map_render

"$CC" -std=c11 -Wall -Wextra -Werror -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Isrc tests/test_portable_helpers.c \
    -o build/tests/test_portable_helpers
ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_portable_helpers

"$CC" -std=c11 -Wall -Wextra -Werror -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Isrc tests/test_demo_cli.c src/demo_cli.c \
    -o build/tests/test_demo_cli
ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_demo_cli

if [ "$(uname -s)" = Linux ]; then
    "$CC" -std=c11 -Wall -Wextra -Werror -pedantic \
        -fsanitize=address,undefined -fno-omit-frame-pointer \
        -Isrc tests/test_demo_runtime_linux.c \
        src/demo_runtime.c src/demo_evdev.c \
        -o build/tests/test_demo_runtime_linux
    ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_demo_runtime_linux
fi

"$CC" -std=c11 -Wall -Wextra -Werror -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -DQUILL_PANEL_TESTING \
    src/panel_supervisor.c -o build/tests/panel-supervisor
ASAN_OPTIONS=detect_leaks=$detect_leaks \
    PANEL_SUPERVISOR_BIN=build/tests/panel-supervisor \
    sh tests/test_panel_supervisor.sh
ASAN_OPTIONS=detect_leaks=$detect_leaks \
    PANEL_SUPERVISOR_BIN=build/tests/panel-supervisor \
    sh tests/test_device_suite.sh

echo "host tests passed"
