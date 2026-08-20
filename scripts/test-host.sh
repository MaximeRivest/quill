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
    -Isrc tests/test_portable_helpers.c \
    -o build/tests/test_portable_helpers
ASAN_OPTIONS=detect_leaks=$detect_leaks build/tests/test_portable_helpers

echo "host tests passed"
