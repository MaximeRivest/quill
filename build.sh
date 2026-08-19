#!/bin/bash
# Cross-build quill against a matching reMarkable SDK.
# Usage: ./build.sh [ferrari|rm2]
set -euo pipefail
cd "$(dirname "$0")"

TARGET=${1:-${QUILL_TARGET:-ferrari}}
case "$TARGET" in
    ferrari) DEFAULT_SDK="$HOME/rm-sdk-3.26"; EXPECTED_ARCH=aarch64 ;;
    rm2) DEFAULT_SDK="$HOME/rm-sdk-3.27-rm2"; EXPECTED_ARCH=arm ;;
    *) echo "unsupported target: $TARGET (expected ferrari or rm2)" >&2; exit 2 ;;
esac

SDK=${QUILL_SDK:-$DEFAULT_SDK}
ENV=
for candidate in "$SDK"/environment-setup-*; do
    if [ -f "$candidate" ]; then
        ENV=$candidate
        break
    fi
done
if [ -z "$ENV" ]; then
    echo "no SDK environment found under $SDK" >&2
    exit 2
fi
# The SDK env script sets CC/CXX with target flags and $SDKTARGETSYSROOT.
# It refuses to load when LD_LIBRARY_PATH is set.
unset LD_LIBRARY_PATH
source "$ENV"
if [ "${OECORE_TARGET_ARCH:-}" != "$EXPECTED_ARCH" ]; then
    echo "SDK target architecture '${OECORE_TARGET_ARCH:-unknown}' does not match $TARGET ($EXPECTED_ARCH)" >&2
    exit 2
fi

mkdir -p build vendor
SDK_VENDOR_DIR="$SDKTARGETSYSROOT/usr/lib/plugins/scenegraph"
if [ -f "$SDK_VENDOR_DIR/libqsgepaper.so" ]; then
    VENDOR_DIR=$SDK_VENDOR_DIR
elif [ -f vendor/libqsgepaper.so ]; then
    VENDOR_DIR=vendor
else
    echo "libqsgepaper.so was not found in the target SDK or vendor/" >&2
    exit 2
fi

QTINC="$SDKTARGETSYSROOT/usr/include"
QT_INCLUDES=(-I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui")
COMMON_LINK=(
    -L build -lquill
    -L "$VENDOR_DIR" -lqsgepaper
    -lQt6Gui -lQt6Core -lstdc++
    -Wl,-rpath,/home/root/quill
)
DEMO_LINK=(build/libquill_demo.a)
BUILT=()

# Standalone lifecycle owner: deliberately independent of Qt and libquill so it
# can always restore xochitl after an application or display-library failure.
$CC -O2 -std=c11 -Wall -Wextra -Werror -pedantic \
    src/panel_supervisor.c -o build/panel-supervisor
BUILT+=(build/panel-supervisor)

build_c() {
    local name=$1
    shift
    $CC -O2 -I src "$@" "${DEMO_LINK[@]}" "${COMMON_LINK[@]}" \
        -o "build/$name"
    BUILT+=("build/$name")
}

build_cxx() {
    local name=$1
    shift
    $CXX -O2 -I src "${QT_INCLUDES[@]}" "$@" "${DEMO_LINK[@]}" \
        "${COMMON_LINK[@]}" -o "build/$name"
    BUILT+=("build/$name")
}

# libquill.so: clean-room vendor probe plus the stable C ABI.
# Keep it first on consumers' link lines so Qt constructor observation is preemptible.
$CXX -fPIC -shared -O2 -std=c++17 \
    "${QT_INCLUDES[@]}" \
    src/vendor_probe.cpp src/quill_c.cpp \
    -L "$VENDOR_DIR" -lqsgepaper -lQt6Gui -lQt6Core -ldl \
    -o build/libquill.so
BUILT+=(build/libquill.so)

DEMO_SUPPORT_OBJECTS=()
for source in \
    src/demo_runtime.c \
    src/demo_evdev.c \
    src/demo_surface.c \
    src/demo_cli.c
do
    object="build/$(basename "${source%.c}").o"
    $CC -O2 -std=c11 -Wall -Wextra -Werror -pedantic \
        -I src -c "$source" -o "$object"
    DEMO_SUPPORT_OBJECTS+=("$object")
done
$AR rcs build/libquill_demo.a "${DEMO_SUPPORT_OBJECTS[@]}"
BUILT+=(build/libquill_demo.a)

C_TARGETS=(
    "device_init_probe tests/device_init_probe.c"
    "device_swap_probe tests/device_swap_probe.c"
    "device_acceptance_probe tests/device_acceptance_probe.c"
    "device_visual_probe tests/device_visual_probe.c"
    "device_term_probe tests/device_term_probe.c"
    "scribble src/scribble.c"
    "vanishing_trail examples/vanishing_trail.c"
    "map_demo src/map_demo.c src/map_renderer.c"
    "color_probe src/color_probe.c"
    "color_mode_compare src/color_mode_compare.c"
    "color_partial_probe src/color_partial_probe.c"
    "color_blend_probe src/color_blend_probe.c"
)

CXX_TARGETS=(
    "image_demo src/image_demo.cpp"
    "color_image_demo src/color_image_demo.cpp"
    "image_anim_demo src/image_anim_demo.cpp"
    "gif_demo src/gif_demo.cpp"
)

for target_spec in "${C_TARGETS[@]}"; do
    read -r -a target_parts <<< "$target_spec"
    build_c "${target_parts[@]}"
done
for target_spec in "${CXX_TARGETS[@]}"; do
    read -r -a target_parts <<< "$target_spec"
    build_cxx "${target_parts[@]}"
done

printf 'built:'
printf ' %s' "${BUILT[@]}"
printf '\n'
