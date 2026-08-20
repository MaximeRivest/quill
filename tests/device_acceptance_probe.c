#include "quill.h"
#include "quill_surface.h"

#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void check(int condition, const char *name) {
    fprintf(stderr, "%s: %s\n", name, condition ? "PASS" : "FAIL");
    if (!condition) ++failures;
}

int main(void) {
    struct quill_surface surface;
    check(quill_get_surface(NULL) != 0, "null surface rejected");
    check(quill_get_surface(&surface) != 0,
          "surface unavailable before initialize");
    check(!quill_supports_color(),
          "capabilities unavailable before initialize");
    check(quill_init() == 0, "initialize");
    check(quill_init() == 0, "idempotent initialize");
    if (failures) return failures;

    check(quill_get_surface(&surface) == 0, "get coherent surface");
    if (failures) return failures;
    const int width = surface.width, height = surface.height;
    const int stride = surface.stride;
    const int bytes_per_pixel = surface.bytes_per_pixel;
    unsigned char *buffer = surface.pixels;
    const int supports_color = quill_supports_color();
    check(quill_surface_is_coherent(&surface), "surface descriptor coherence");
    check(supports_color ==
              !!(surface.capabilities & QUILL_CAPABILITY_COLOR),
          "color capability query");

    check(quill_swap_ex(0, 0, 0, 10, 0, 0, QUILL_CONTENT_MONO) == 0,
          "empty rectangle rejected");
    check(quill_swap_ex(width, 0, 10, 10, 0, 0, QUILL_CONTENT_MONO) == 0,
          "offscreen rectangle rejected");
    check(quill_swap_ex(INT_MAX, INT_MIN, INT_MAX, INT_MAX, 0, 0,
                        QUILL_CONTENT_MONO) == 0,
          "extreme rectangle rejected safely");
    check(quill_swap_ex(0, 0, 1, 1, 0, 0, 99) == 0,
          "invalid content type rejected");

    int size = width < height ? width : height;
    if (size > 8) size = 8;
    const int x = (width - size) / 2;
    const int y = (height - size) / 2;
    unsigned char saved[8 * 8 * 4];
    const size_t row_bytes = (size_t)size * bytes_per_pixel;
    for (int row = 0; row < size; ++row)
        memcpy(saved + row * row_bytes,
               buffer + (y + row) * stride + x * bytes_per_pixel, row_bytes);

    unsigned long last = 0;
    for (int iteration = 0; iteration < 200; ++iteration) {
        unsigned char value = (iteration & 1) ? 0xff : 0;
        for (int row = 0; row < size; ++row) {
            for (int column = 0; column < size; ++column)
                quill_surface_store_gray(&surface, x + column, y + row,
                                         value);
        }
        last = quill_swap_mono_fast(x, y, size, size);
        quill_process_events();
        if (!last) break;
    }
    check(last != 0, "200 partial-update stress swaps");

    /* Exercise clipping at all edges with an in-bounds one-pixel intersection. */
    check(quill_swap_mono_fast(-7, -7, 8, 8) != 0, "top-left clipping");
    check(quill_swap_mono_fast(width - 1, height - 1, 8, 8) != 0,
          "bottom-right clipping");

    if (supports_color) {
        /* Exercise every documented color mode on the color-capable panel. */
        check(quill_swap_ex(x, y, size, size, 1, 0, QUILL_CONTENT_COLOR) != 0,
              "color content mode 1 call");
        check(quill_swap_ex(x, y, size, size, 3, 0, QUILL_CONTENT_COLOR) != 0,
              "color mode 3 call");
        check(quill_swap_ex(x, y, size, size, 4, 0, QUILL_CONTENT_COLOR) != 0,
              "color mode 4 call");
        check(quill_swap_ex(x, y, size, size, 5, 0, QUILL_CONTENT_COLOR) != 0,
              "color mode 5 call");
    }

    for (int row = 0; row < size; ++row)
        memcpy(buffer + (y + row) * stride + x * bytes_per_pixel,
               saved + row * row_bytes, row_bytes);
    if (supports_color)
        check(quill_swap_color_full(x, y, size, size) != 0,
              "complete color refresh call");
    else
        check(quill_swap_mono_quality(x, y, size, size) != 0,
              "quality mono restore call");
    quill_process_events();

    fprintf(stderr, "acceptance failures=%d\n", failures);
    return failures ? 1 : 0;
}
