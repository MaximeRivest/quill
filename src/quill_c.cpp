#include "quill.h"
#include "clip_rect.h"
#include "quill_surface.h"
#include "vendor_probe.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QRect>

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <mutex>

namespace {
std::mutex init_mutex;
QCoreApplication *app = nullptr;
quill_surface surface{};
bool initialized = false;
int last_error = 0;

int surface_from_trusted_vendor_framebuffer(
        const quill_vendor::FramebufferView &framebuffer,
        quill_surface *resolved) {
    if (!resolved || !framebuffer.pixels || framebuffer.stride <= 0 ||
        framebuffer.stride > INT_MAX || framebuffer.logical_size <= 0 ||
        static_cast<std::uintmax_t>(framebuffer.logical_size) >
            std::numeric_limits<std::size_t>::max())
        return 7;

    int bytes_per_pixel;
    std::size_t logical_size;
    if (quill_surface_measure_layout(
            framebuffer.width, framebuffer.height,
            static_cast<int>(framebuffer.stride),
            static_cast<int>(framebuffer.format),
            &bytes_per_pixel, &logical_size) != 0 ||
        logical_size != static_cast<std::size_t>(framebuffer.logical_size))
        return 7;

    const quill_display_profile profile =
        quill_display_profile_for_geometry(framebuffer.width,
                                           framebuffer.height);
    const quill_surface candidate = {
        framebuffer.pixels,
        framebuffer.width,
        framebuffer.height,
        static_cast<int>(framebuffer.stride),
        static_cast<int>(framebuffer.format),
        bytes_per_pixel,
        logical_size,
        profile.model,
        profile.capabilities,
        profile.pen_orientation,
    };
    if (!quill_surface_is_coherent(&candidate)) return 7;
    *resolved = candidate;
    return 0;
}
}

extern "C" {

int quill_init(void) {
    std::lock_guard<std::mutex> lock(init_mutex);
    if (initialized) return 0;
    if (last_error) return last_error;

    app = QCoreApplication::instance();
    if (!app) {
        static int argc = 1;
        static char name[] = "quill";
        static char *argv[] = {name, nullptr};
        // The vendor singleton has no public shutdown operation. Keep the Qt
        // application alive until process teardown rather than destroying it
        // while vendor threads and objects can still reference Qt state.
        app = new QCoreApplication(argc, argv);
    }
    if (!app) return last_error = 1;

    quill_vendor::FramebufferView framebuffer;
    int result = quill_vendor::initialize(&framebuffer);
    if (result) return last_error = result;
    if (surface_from_trusted_vendor_framebuffer(framebuffer, &surface) != 0)
        return last_error = 7;

    initialized = true;
    std::fprintf(stderr,
                 "quill: framebuffer %dx%d stride=%d format=%d model=%d\n",
                 surface.width, surface.height, surface.stride, surface.format,
                 static_cast<int>(surface.model));
    return 0;
}

int quill_width(void) { return initialized ? surface.width : 0; }
int quill_height(void) { return initialized ? surface.height : 0; }
int quill_stride(void) { return initialized ? surface.stride : 0; }
int quill_format(void) { return initialized ? surface.format : -1; }
unsigned char *quill_buffer(void) { return initialized ? surface.pixels : nullptr; }

int quill_get_surface(struct quill_surface *result) {
    if (!initialized || !result) return 1;
    *result = surface;
    return 0;
}

int quill_supports_color(void) {
    return initialized &&
           (surface.capabilities & QUILL_CAPABILITY_COLOR) != 0;
}

unsigned long quill_swap_ex(int x, int y, int width, int height, int mode,
                            int full_refresh, int content_type) {
    if (!initialized || width <= 0 || height <= 0) return 0;
    if (content_type != QUILL_CONTENT_MONO && content_type != QUILL_CONTENT_COLOR)
        return 0;

    quill_detail::ClippedRect clipped{};
    if (!quill_detail::clip_rect(x, y, width, height, surface.width,
                                 surface.height, &clipped))
        return 0;

    return quill_vendor::swap(
        QRect(clipped.x, clipped.y, clipped.width, clipped.height),
        content_type, mode, full_refresh != 0);
}

unsigned long quill_swap(int x, int y, int width, int height, int mode,
                         int full_refresh) {
    return quill_swap_ex(x, y, width, height, mode, full_refresh,
                         QUILL_CONTENT_MONO);
}
unsigned long quill_swap_mono_fast(int x, int y, int width, int height) {
    return quill_swap_ex(x, y, width, height, QUILL_MODE_FASTEST, 0,
                         QUILL_CONTENT_MONO);
}
unsigned long quill_swap_mono_quality(int x, int y, int width, int height) {
    return quill_swap_ex(x, y, width, height, QUILL_MODE_COLOR3, 0,
                         QUILL_CONTENT_MONO);
}
unsigned long quill_swap_color(int x, int y, int width, int height) {
    return quill_swap_ex(x, y, width, height, QUILL_MODE_COLOR4, 0,
                         QUILL_CONTENT_COLOR);
}
unsigned long quill_swap_color_full(int x, int y, int width, int height) {
    return quill_swap_ex(x, y, width, height, QUILL_MODE_COLOR4, 1,
                         QUILL_CONTENT_COLOR);
}

void quill_process_events(void) {
    if (initialized && app)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 0);
}

} // extern "C"
