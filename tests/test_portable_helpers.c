#include "input_names.h"
#include "pen_transform.h"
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

static void verify_input_names(void) {
    assert(quill_input_name_matches("Wacom I2C Digitizer",
                                    QUILL_INPUT_ROLE_PEN));
    assert(quill_input_name_matches("reMarkable Marker",
                                    QUILL_INPUT_ROLE_PEN));
    assert(quill_input_name_matches("SNVS power key",
                                    QUILL_INPUT_ROLE_POWER));
    assert(quill_input_name_matches("30370000.snvs:snvs-powerkey",
                                    QUILL_INPUT_ROLE_POWER));
    assert(quill_input_name_matches("pt_mt", QUILL_INPUT_ROLE_TOUCH));
    assert(quill_input_name_matches("Capacitive TouchScreen",
                                    QUILL_INPUT_ROLE_TOUCH));
    assert(!quill_input_name_matches("pt_mt", QUILL_INPUT_ROLE_POWER));
    assert(!quill_input_name_matches("SNVS power key", QUILL_INPUT_ROLE_PEN));
}

static void verify_rm2_pen_transform(void) {
    struct quill_pen_transform transform;
    assert(quill_pen_transform_init(&transform, 0, 20966, 0, 15725,
                                    QUILL_RM2_WIDTH, QUILL_RM2_HEIGHT,
                                    QUILL_PEN_ROTATE_270) == 0);
    assert(transform.orientation == QUILL_PEN_ROTATE_270);

    int x, y;
    quill_map_pen(&transform, 0, 0, &x, &y);
    assert(x == 0 && y == QUILL_RM2_HEIGHT - 1);
    quill_map_pen(&transform, 20966, 15725, &x, &y);
    assert(x == QUILL_RM2_WIDTH - 1 && y == 0);
    quill_map_pen(&transform, 0, 15725, &x, &y);
    assert(x == QUILL_RM2_WIDTH - 1 && y == QUILL_RM2_HEIGHT - 1);
    quill_map_pen(&transform, 20966, 0, &x, &y);
    assert(x == 0 && y == 0);
}

static void verify_paper_pro_pen_transform(void) {
    struct quill_pen_transform transform;
    assert(quill_pen_transform_init(&transform, 0, 11180, 0, 15340,
                                    QUILL_PAPER_PRO_WIDTH,
                                    QUILL_PAPER_PRO_HEIGHT,
                                    QUILL_PEN_DIRECT) == 0);
    assert(transform.orientation == QUILL_PEN_DIRECT);

    int x, y;
    quill_map_pen(&transform, 0, 0, &x, &y);
    assert(x == 0 && y == 0);
    quill_map_pen(&transform, 11180, 15340, &x, &y);
    assert(x == QUILL_PAPER_PRO_WIDTH - 1 &&
           y == QUILL_PAPER_PRO_HEIGHT - 1);
    quill_map_pen(&transform, -1, 20000, &x, &y);
    assert(x == 0 && y == QUILL_PAPER_PRO_HEIGHT - 1);
}

static void verify_pen_transform_edges(void) {
    struct quill_pen_transform transform;
    assert(quill_pen_transform_init(&transform, -100, 100, 20, 220,
                                    11, 21, QUILL_PEN_DIRECT) == 0);
    int x, y;
    quill_map_pen(&transform, 0, 120, &x, &y);
    assert(x == 5 && y == 10);

    assert(quill_pen_transform_init(&transform, INT_MIN, INT_MAX,
                                    INT_MIN, INT_MAX, 2, 2,
                                    QUILL_PEN_DIRECT) == 0);
    quill_map_pen(&transform, INT_MAX, INT_MIN, &x, &y);
    assert(x == 1 && y == 0);

    assert(quill_pen_transform_init(&transform, 1, 1, 0, 1, 10, 10,
                                    QUILL_PEN_DIRECT) == -1);
    assert(quill_pen_transform_init(&transform, 1, 0, 0, 1, 10, 10,
                                    QUILL_PEN_DIRECT) == -1);
    assert(quill_pen_transform_init(&transform, 0, 1, 0, 1, 0, 10,
                                    QUILL_PEN_DIRECT) == -1);
    assert(quill_pen_transform_init(&transform, 0, 1, 0, 1, 10, 10,
                                    QUILL_PEN_ORIENTATION_UNKNOWN) == -1);
}

static void verify_pixel_formats(void) {
    unsigned char pixel[4];
    memset(pixel, 0xa5, sizeof pixel);
    assert(quill_store_gray(pixel, -1, 0x33) != 0);
    for (size_t i = 0; i < sizeof pixel; ++i) assert(pixel[i] == 0xa5);

    unsigned char red, green, blue;
    assert(quill_store_rgb(pixel, QUILL_FORMAT_RGB32, 0x12, 0x34, 0x56) == 0);
    assert(quill_load_rgb(pixel, QUILL_FORMAT_RGB32,
                          &red, &green, &blue) == 0);
    assert(red == 0x12 && green == 0x34 && blue == 0x56);

    assert(quill_store_rgb(pixel, QUILL_FORMAT_RGB16, 0xff, 0x80, 0x00) == 0);
    assert(quill_load_rgb(pixel, QUILL_FORMAT_RGB16,
                          &red, &green, &blue) == 0);
    assert(red == 0xff && green == 0x82 && blue == 0x00);

    red = green = blue = 0xa5;
    assert(quill_load_rgb(pixel, -1, &red, &green, &blue) != 0);
    assert(red == 0xa5 && green == 0xa5 && blue == 0xa5);
    assert(quill_store_rgb(NULL, QUILL_FORMAT_RGB32, 0, 0, 0) != 0);
}

static void verify_surface_profiles(void) {
    struct quill_surface surface;

    const int rm2_stride = QUILL_RM2_WIDTH * 2;
    const size_t rm2_capacity = (size_t)rm2_stride * QUILL_RM2_HEIGHT;
    unsigned char *rm2_pixels = calloc(1, rm2_capacity);
    assert(rm2_pixels);
    surface = make_test_surface(rm2_pixels, rm2_capacity,
                                QUILL_RM2_WIDTH, QUILL_RM2_HEIGHT,
                                rm2_stride, QUILL_FORMAT_RGB16);
    assert(surface.model == QUILL_MODEL_REMARKABLE_2);
    assert(surface.capabilities == 0);
    assert(surface.pen_orientation == QUILL_PEN_ROTATE_270);
    assert(surface.bytes_per_pixel == 2);
    assert(surface.size ==
           (size_t)(QUILL_RM2_WIDTH * 2) * QUILL_RM2_HEIGHT);
    assert(quill_surface_is_coherent(&surface));

    struct quill_surface inconsistent = surface;
    inconsistent.bytes_per_pixel = 4;
    assert(!quill_surface_is_coherent(&inconsistent));
    inconsistent = surface;
    inconsistent.model = QUILL_MODEL_PAPER_PRO;
    assert(!quill_surface_is_coherent(&inconsistent));
    inconsistent = surface;
    inconsistent.capabilities = QUILL_CAPABILITY_COLOR;
    assert(!quill_surface_is_coherent(&inconsistent));
    inconsistent = surface;
    inconsistent.pen_orientation = QUILL_PEN_DIRECT;
    assert(!quill_surface_is_coherent(&inconsistent));
    free(rm2_pixels);

    const int paper_pro_stride = QUILL_PAPER_PRO_WIDTH * 4;
    const size_t paper_pro_capacity =
        (size_t)paper_pro_stride * QUILL_PAPER_PRO_HEIGHT;
    unsigned char *paper_pro_pixels = calloc(1, paper_pro_capacity);
    assert(paper_pro_pixels);
    surface = make_test_surface(paper_pro_pixels, paper_pro_capacity,
                                QUILL_PAPER_PRO_WIDTH,
                                QUILL_PAPER_PRO_HEIGHT,
                                paper_pro_stride, QUILL_FORMAT_RGB32);
    assert(surface.model == QUILL_MODEL_PAPER_PRO);
    assert(surface.capabilities & QUILL_CAPABILITY_COLOR);
    assert(surface.pen_orientation == QUILL_PEN_DIRECT);
    assert(quill_surface_is_coherent(&surface));
    free(paper_pro_pixels);

    unsigned char pixels[16] = {0};
    surface = make_test_surface(pixels, sizeof pixels, 2, 2, 8,
                                QUILL_FORMAT_RGB32);
    assert(surface.model == QUILL_MODEL_UNKNOWN);
    assert(surface.capabilities == 0);
    assert(surface.pen_orientation == QUILL_PEN_ORIENTATION_UNKNOWN);
    assert(quill_surface_store_rgb(&surface, 1, 1, 1, 2, 3) == 0);
    unsigned char red, green, blue;
    assert(quill_surface_load_rgb(&surface, 1, 1,
                                  &red, &green, &blue) == 0);
    assert(red == 1 && green == 2 && blue == 3);
    assert(quill_surface_store_gray(&surface, -1, 0, 0) != 0);
    assert(quill_surface_load_rgb(&surface, 2, 0,
                                  &red, &green, &blue) != 0);

    unsigned char mono_pixels[8] = {0xff};
    surface = make_test_surface(mono_pixels, sizeof mono_pixels, 2, 2, 4,
                                QUILL_FORMAT_RGB16);
    assert(surface.model == QUILL_MODEL_UNKNOWN);
    assert(surface.capabilities == 0);
    assert(surface.pen_orientation == QUILL_PEN_ORIENTATION_UNKNOWN);
    assert(quill_surface_store_gray(&surface, 1, 1, 0) == 0);
}

int main(void) {
    verify_input_names();
    verify_rm2_pen_transform();
    verify_paper_pro_pen_transform();
    verify_pen_transform_edges();
    verify_pixel_formats();
    verify_surface_profiles();
    return 0;
}
