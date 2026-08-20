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

# libquill.so: clean-room vendor probe plus the stable C ABI.
# Keep it first on consumers' link lines so Qt constructor observation is preemptible.
$CXX -fPIC -shared -O2 -std=c++17 \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/vendor_probe.cpp src/quill_c.cpp \
    -L "$VENDOR_DIR" -lqsgepaper -lQt6Gui -lQt6Core -ldl \
    -o build/libquill.so

# Non-destructive on-device initialization/ABI probe.
$CC -O2 -I src tests/device_init_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/device_init_probe

# Small self-restoring on-device swap/ABI probe.
$CC -O2 -I src tests/device_swap_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/device_swap_probe

# Automated on-device clipping, mode, stress, and refresh acceptance probe.
$CC -O2 -I src tests/device_acceptance_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/device_acceptance_probe

# Human-verified visual acceptance probe (orientation, channel order, modes).
$CC -O2 -I src tests/device_visual_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/device_visual_probe

# Signal-termination lifecycle probe without input or display modifications.
$CC -O2 -I src tests/device_term_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/device_term_probe

# The demos below still use Paper Pro-specific input and pixel assumptions.
# Keep the RM2 target limited to the portable adapter and device probes.
if [ "$TARGET" = rm2 ]; then
    echo "built: build/libquill.so build/device_init_probe build/device_swap_probe build/device_acceptance_probe build/device_visual_probe build/device_term_probe"
    exit 0
fi

# scribble: the C1 latency demo.
$CC -O2 src/scribble.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/scribble

# map_demo: static full-screen map + tiny partial-update footsteps.
$CC -O2 src/map_demo.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/map_demo

# image_demo: render a PNG/JPEG/etc. through Qt's QImage loader.
$CXX -O2 \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/image_demo.cpp \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/image_demo

# color_probe: experimental EPContentType::Color / ACEP path probe.
$CC -O2 src/color_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/color_probe

# color_mode_compare: same pattern, side-by-side, refreshed with different modes.
$CC -O2 src/color_mode_compare.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/color_mode_compare

# color_partial_probe: small dirty-rect color additions/erasures/churn.
$CC -O2 src/color_partial_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/color_partial_probe

# color_blend_probe: software alpha blending, color mixing, and stacking.
$CC -O2 src/color_blend_probe.c \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/color_blend_probe

# color_image_demo: render PNG/JPEG/etc. through the verified color path.
$CXX -O2 \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/color_image_demo.cpp \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/color_image_demo

# image_anim_demo: regional black/white fade animation experiment.
$CXX -O2 \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/image_anim_demo.cpp \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/image_anim_demo

# gif_demo: dither animated GIF frames and partial-update changed regions.
$CXX -O2 \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/gif_demo.cpp \
    -L build -lquill \
    -L "$VENDOR_DIR" -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill \
    -o build/gif_demo

echo "built: build/libquill.so build/device_init_probe build/device_swap_probe build/device_acceptance_probe build/device_term_probe build/scribble build/map_demo build/image_demo build/color_probe build/color_mode_compare build/color_partial_probe build/color_blend_probe build/color_image_demo build/image_anim_demo build/gif_demo"
