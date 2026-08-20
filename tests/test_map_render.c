#include "map_renderer.h"
#include "quill_surface.h"

#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static struct quill_surface make_test_surface(unsigned char *pixels,
                                              size_t allocation_size,
                                              int width, int height,
                                              int stride, int format) {
    int bytes_per_pixel;
    size_t logical_size;
    assert(pixels);
    assert(quill_surface_measure_layout(width, height, stride, format,
                                        &bytes_per_pixel,
                                        &logical_size) == 0);
    assert(logical_size <= allocation_size);
    const struct quill_display_profile profile =
        quill_display_profile_for_geometry(width, height);
    const struct quill_surface surface = {
        pixels, width, height, stride, format, bytes_per_pixel, logical_size,
        profile.model, profile.capabilities, profile.pen_orientation,
    };
    assert(quill_surface_is_coherent(&surface));
    return surface;
}

static void verify_render(int width, int height, int format, int row_padding) {
    const size_t guard_size = 64;
    const int bytes_per_pixel = quill_bytes_per_pixel(format);
    const size_t stride = (size_t)width * bytes_per_pixel + row_padding;
    const size_t framebuffer_size = stride * height;
    unsigned char *allocation = malloc(framebuffer_size + guard_size * 2);
    assert(allocation);
    memset(allocation, 0xa5, framebuffer_size + guard_size * 2);

    struct quill_surface surface = make_test_surface(
        allocation + guard_size, framebuffer_size,
        width, height, (int)stride, format);
    assert(surface.size == framebuffer_size);
    map_render_static(&surface);
    map_render_foot(&surface, 0, 0, -1, 0x00);
    map_render_foot(&surface, width - 1, height - 1, 1, 0x80);

    int x, y, bounds_width, bounds_height;
    map_foot_bounds(&surface, 0, 0, &x, &y,
                    &bounds_width, &bounds_height);
    assert(x == 0 && y == 0 &&
           bounds_width == MAP_FOOT_BOUNDS_WIDTH - MAP_FOOT_BOUNDS_LEFT &&
           bounds_height == MAP_FOOT_BOUNDS_HEIGHT - MAP_FOOT_BOUNDS_TOP);

    map_foot_bounds(&surface, width - 1, height - 1, &x, &y,
                    &bounds_width, &bounds_height);
    assert(x == width - MAP_FOOT_BOUNDS_LEFT - 1);
    assert(y == height - MAP_FOOT_BOUNDS_TOP - 1);
    assert(bounds_width == MAP_FOOT_BOUNDS_LEFT + 1);
    assert(bounds_height == MAP_FOOT_BOUNDS_TOP + 1);

    map_foot_bounds(&surface, width + 100, height / 2, &x, &y,
                    &bounds_width, &bounds_height);
    assert(x == width && bounds_width == 0);

    for (size_t i = 0; i < guard_size; ++i) {
        assert(allocation[i] == 0xa5);
        assert(allocation[guard_size + framebuffer_size + i] == 0xa5);
    }
    free(allocation);
}

int main(void) {
    assert(quill_rgb16_gray(0x80) == 0x8410);
    struct quill_surface invalid = {0};
    assert(!quill_surface_is_coherent(&invalid));
    int x = -1, y = -1, width = -1, height = -1;
    map_foot_bounds(&invalid, 0, 0, &x, &y, &width, &height);
    assert(x == 0 && y == 0 && width == 0 && height == 0);

    int bytes_per_pixel;
    size_t logical_size;
    assert(quill_surface_measure_layout(0, 1, 4, QUILL_FORMAT_RGB32,
                                        &bytes_per_pixel,
                                        &logical_size) != 0);
    assert(quill_surface_measure_layout(1, INT_MAX, 0, QUILL_FORMAT_RGB32,
                                        &bytes_per_pixel,
                                        &logical_size) != 0);
    assert(quill_surface_measure_layout(1, 1, 4, -1,
                                        &bytes_per_pixel,
                                        &logical_size) != 0);
    assert(quill_surface_measure_layout(2, 1, 4, QUILL_FORMAT_RGB32,
                                        &bytes_per_pixel,
                                        &logical_size) != 0);
    assert(quill_surface_measure_layout(INT_MAX, 1, INT_MAX,
                                        QUILL_FORMAT_RGB32,
                                        &bytes_per_pixel,
                                        &logical_size) != 0);

    const uint64_t extreme_span = (uint64_t)INT_MAX * (uint64_t)INT_MAX;
    const int extreme_result = quill_surface_measure_layout(
        1, INT_MAX, INT_MAX, QUILL_FORMAT_RGB32,
        &bytes_per_pixel, &logical_size);
    if (extreme_span > SIZE_MAX) {
        assert(extreme_result != 0);
    } else {
        assert(extreme_result == 0);
        assert(logical_size == (size_t)extreme_span);
    }

    assert(quill_surface_measure_layout(1, 1, 4, QUILL_FORMAT_RGB32,
                                        NULL, &logical_size) != 0);
    assert(quill_surface_measure_layout(1, 1, 4, QUILL_FORMAT_RGB32,
                                        &bytes_per_pixel, NULL) != 0);

    unsigned char pixel[4] = {0xa5, 0xa5, 0xa5, 0xa5};
    struct quill_surface candidate = make_test_surface(
        pixel, sizeof pixel, 1, 1, 4, QUILL_FORMAT_RGB32);
    --candidate.size;
    assert(!quill_surface_is_coherent(&candidate));
    verify_render(QUILL_RM2_WIDTH, QUILL_RM2_HEIGHT,
                  QUILL_FORMAT_RGB32, 0);
    verify_render(QUILL_RM2_WIDTH, QUILL_RM2_HEIGHT,
                  QUILL_FORMAT_RGB16, 16);
    verify_render(QUILL_PAPER_PRO_WIDTH, QUILL_PAPER_PRO_HEIGHT,
                  QUILL_FORMAT_RGB32, 48);
    verify_render(QUILL_PAPER_PRO_WIDTH, QUILL_PAPER_PRO_HEIGHT,
                  QUILL_FORMAT_RGB16, 0);
    return 0;
}
