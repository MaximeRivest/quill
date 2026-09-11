#!/bin/bash
# Cross-build quill against the ferrari SDK (OS 3.26 toolchain).
# Prereq: ~/rm-sdk-3.26 installed; libqsgepaper.so pulled from the device into ./vendor/.
set -euo pipefail
cd "$(dirname "$0")"

SDK=~/rm-sdk-3.26
QTFLAGS=""
LDEXTRA=""

if [ -d "$SDK" ]; then
    ENV=$(ls $SDK/environment-setup-* | head -n1)
    # The SDK env script sets CC/CXX with target flags and $SDKTARGETSYSROOT.
    # It refuses to load when LD_LIBRARY_PATH is set.
    unset LD_LIBRARY_PATH
    source "$ENV"
    QTINC="$SDKTARGETSYSROOT/usr/include"
else
    # No SDK. Fall back to the distribution aarch64 cross toolchain, taking Qt
    # headers from the distribution and Qt *libraries* from the device, so the
    # link resolves against the exact runtime the result will run on. Copy
    # libQt6Core.so.6 and libQt6Gui.so.6 off the tablet into vendor/ alongside
    # libqsgepaper.so; see vendor/README.md.
    command -v aarch64-linux-gnu-g++ >/dev/null || {
        echo "no $SDK and no aarch64-linux-gnu-g++; install one of them" >&2
        exit 1
    }
    CC=aarch64-linux-gnu-gcc
    CXX=aarch64-linux-gnu-g++
    QTINC=$(ls -d /usr/include/*/qt6 /usr/include/qt6 2>/dev/null | head -n1 || true)
    [ -n "$QTINC" ] || { echo "Qt 6 headers not found; install qt6-base-dev" >&2; exit 1; }
    for lib in libQt6Core libQt6Gui; do
        [ -e "vendor/$lib.so" ] || ln -sf "$lib.so.6" "vendor/$lib.so"
        [ -e "vendor/$lib.so.6" ] || {
            echo "vendor/$lib.so.6 missing: copy it from the device" >&2
            exit 1
        }
    done
    # The device's Qt is newer than these headers. qt_version_tag would bind to
    # the library's *default* version node, stamping the build with that Qt
    # version and refusing to load on any older one. Nothing but a diagnostic
    # depends on the tag, so drop it and stay loadable across Qt 6.x.
    QTFLAGS="-DQT_NO_VERSION_TAGGING"
    # Only libquill.so's own dependencies are available here, not the rest of
    # the device sysroot, so linking the demos would fail chasing transitive
    # dependencies of the Qt and vendor libraries (libdrm, ICU, DBus,
    # fontconfig, ...) that exist on the tablet and are only needed there.
    LDEXTRA="-Wl,--allow-shlib-undefined"
    echo "no SDK at $SDK; cross-building with $CXX and device Qt in vendor/"
fi

mkdir -p build vendor
if [ ! -f vendor/libqsgepaper.so ]; then
    echo "pulling libqsgepaper.so from device..."
    scp -O rm:/usr/lib/plugins/scenegraph/libqsgepaper.so vendor/
fi

# libquill.so: clean-room vendor probe plus the stable C ABI.
# Keep it first on consumers' link lines so Qt constructor observation is preemptible.
# --no-as-needed on libqsgepaper is load-bearing: nothing references a vendor
# symbol directly (they are reached through dlsym), so a linker defaulting to
# --as-needed drops it from DT_NEEDED, and it then never joins the global
# symbol scope that dlsym(RTLD_DEFAULT, ...) searches.
$CXX -fPIC -shared -O2 -std=c++17 $QTFLAGS \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/vendor_probe.cpp src/quill_c.cpp \
    -L vendor -Wl,--no-as-needed -lqsgepaper -Wl,--as-needed \
    -lQt6Gui -lQt6Core -ldl \
    -o build/libquill.so

# Non-destructive on-device initialization/ABI probe.
$CC -O2 -I src tests/device_init_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/device_init_probe

# Small self-restoring on-device swap/ABI probe.
$CC -O2 -I src tests/device_swap_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/device_swap_probe

# Automated on-device clipping, mode, stress, and refresh acceptance probe.
$CC -O2 -I src tests/device_acceptance_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/device_acceptance_probe

# Human-verified visual acceptance probe (orientation, channel order, modes).
$CC -O2 -I src tests/device_visual_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/device_visual_probe

# Signal-termination lifecycle probe without input or display modifications.
$CC -O2 -I src tests/device_term_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/device_term_probe

# scribble: the C1 latency demo.
$CC -O2 src/scribble.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/scribble

# map_demo: static full-screen map + tiny partial-update footsteps.
$CC -O2 src/map_demo.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/map_demo

# image_demo: render a PNG/JPEG/etc. through Qt's QImage loader.
$CXX -O2 $QTFLAGS \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/image_demo.cpp \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/image_demo

# color_probe: experimental EPContentType::Color / ACEP path probe.
$CC -O2 src/color_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/color_probe

# color_mode_compare: same pattern, side-by-side, refreshed with different modes.
$CC -O2 src/color_mode_compare.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/color_mode_compare

# color_partial_probe: small dirty-rect color additions/erasures/churn.
$CC -O2 src/color_partial_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/color_partial_probe

# color_blend_probe: software alpha blending, color mixing, and stacking.
$CC -O2 src/color_blend_probe.c \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/color_blend_probe

# color_image_demo: render PNG/JPEG/etc. through the verified color path.
$CXX -O2 $QTFLAGS \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/color_image_demo.cpp \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/color_image_demo

# image_anim_demo: regional black/white fade animation experiment.
$CXX -O2 $QTFLAGS \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/image_anim_demo.cpp \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/image_anim_demo

# gif_demo: dither animated GIF frames and partial-update changed regions.
$CXX -O2 $QTFLAGS \
    -I "$QTINC" -I "$QTINC/QtCore" -I "$QTINC/QtGui" \
    src/gif_demo.cpp \
    -L build -lquill \
    -L vendor -lqsgepaper \
    -lQt6Gui -lQt6Core -lstdc++ \
    -Wl,-rpath,/home/root/quill $LDEXTRA \
    -o build/gif_demo

echo "built: build/libquill.so build/device_init_probe build/device_swap_probe build/device_acceptance_probe build/device_term_probe build/scribble build/map_demo build/image_demo build/color_probe build/color_mode_compare build/color_partial_probe build/color_blend_probe build/color_image_demo build/image_anim_demo build/gif_demo"
