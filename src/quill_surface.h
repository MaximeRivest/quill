#pragma once

#include "pixel_format.h"
#include "quill.h"

#include <stdint.h>

#define QUILL_RM2_WIDTH 1404
#define QUILL_RM2_HEIGHT 1872
#define QUILL_PAPER_PRO_WIDTH 1620
#define QUILL_PAPER_PRO_HEIGHT 2160

struct quill_display_profile {
    enum quill_model model;
    unsigned int capabilities;
    enum quill_pen_orientation pen_orientation;
};

static inline struct quill_display_profile quill_display_profile_for_geometry(
        int width, int height) {
    struct quill_display_profile profile = {
        QUILL_MODEL_UNKNOWN,
        0,
        QUILL_PEN_ORIENTATION_UNKNOWN,
    };
    if (width == QUILL_RM2_WIDTH && height == QUILL_RM2_HEIGHT) {
        profile.model = QUILL_MODEL_REMARKABLE_2;
        profile.pen_orientation = QUILL_PEN_ROTATE_270;
    } else if (width == QUILL_PAPER_PRO_WIDTH &&
               height == QUILL_PAPER_PRO_HEIGHT) {
        profile.model = QUILL_MODEL_PAPER_PRO;
        profile.capabilities = QUILL_CAPABILITY_COLOR;
        profile.pen_orientation = QUILL_PEN_DIRECT;
    }
    return profile;
}

static inline int quill_surface_measure_layout(int width, int height,
                                               int stride, int format,
                                               int *resolved_bytes_per_pixel,
                                               size_t *resolved_size) {
    if (!resolved_bytes_per_pixel || !resolved_size) return -1;
    *resolved_bytes_per_pixel = 0;
    *resolved_size = 0;
    const int bytes_per_pixel = quill_bytes_per_pixel(format);
    if (width <= 0 || height <= 0 || stride <= 0 || !bytes_per_pixel)
        return -1;

    const uint64_t minimum_stride =
        (uint64_t)(unsigned int)width * (unsigned int)bytes_per_pixel;
    if (minimum_stride > (uint64_t)(unsigned int)stride ||
        (size_t)(unsigned int)height >
            SIZE_MAX / (size_t)(unsigned int)stride)
        return -1;
    *resolved_bytes_per_pixel = bytes_per_pixel;
    *resolved_size =
        (size_t)(unsigned int)stride * (size_t)(unsigned int)height;
    return 0;
}

// Checks that the descriptor fields agree with one another. This cannot prove
// how much storage backs `pixels`; renderers accept only trusted library
// surfaces or test fixtures with independently sized allocations.
static inline int quill_surface_is_coherent(
        const struct quill_surface *surface) {
    if (!surface || !surface->pixels) return 0;
    int bytes_per_pixel;
    size_t size;
    if (quill_surface_measure_layout(surface->width, surface->height,
                                     surface->stride, surface->format,
                                     &bytes_per_pixel, &size) != 0)
        return 0;
    const struct quill_display_profile profile =
        quill_display_profile_for_geometry(surface->width, surface->height);
    return surface->bytes_per_pixel == bytes_per_pixel &&
           surface->size == size && surface->model == profile.model &&
           surface->capabilities == profile.capabilities &&
           surface->pen_orientation == profile.pen_orientation;
}

static inline unsigned char *quill_surface_pixel(
        const struct quill_surface *surface, int x, int y) {
    if (!surface || !surface->pixels || x < 0 || y < 0 ||
        x >= surface->width || y >= surface->height)
        return NULL;
    return surface->pixels + (size_t)y * (size_t)surface->stride +
           (size_t)x * (size_t)surface->bytes_per_pixel;
}

static inline int quill_surface_store_gray(struct quill_surface *surface,
                                           int x, int y,
                                           unsigned char value) {
    unsigned char *pixel = quill_surface_pixel(surface, x, y);
    return pixel ? quill_store_gray(pixel, surface->format, value) : -1;
}

static inline int quill_surface_store_rgb(struct quill_surface *surface,
                                          int x, int y,
                                          unsigned char red,
                                          unsigned char green,
                                          unsigned char blue) {
    unsigned char *pixel = quill_surface_pixel(surface, x, y);
    return pixel ? quill_store_rgb(pixel, surface->format, red, green, blue)
                 : -1;
}

static inline int quill_surface_load_rgb(const struct quill_surface *surface,
                                         int x, int y,
                                         unsigned char *red,
                                         unsigned char *green,
                                         unsigned char *blue) {
    unsigned char *pixel = quill_surface_pixel(surface, x, y);
    return pixel ? quill_load_rgb(pixel, surface->format, red, green, blue)
                 : -1;
}
