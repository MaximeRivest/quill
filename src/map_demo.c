// map_demo: Marauder's-Map-style e-ink animation demo for quill takeover.
// Draws a static map once, then animates tiny footprint sprites with partial
// updates. Exit: power button, 5-finger tap, or SIGTERM.

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"
#include "map_renderer.h"

static void copy_patch_from_surface(const struct quill_surface *surface,
                                    int x, int y, int width, int height,
                                    unsigned char *patch) {
    size_t row_size = (size_t)width * (size_t)surface->bytes_per_pixel;
    for (int row = 0; row < height; ++row) {
        const unsigned char *source =
            surface->pixels + (size_t)(y + row) * (size_t)surface->stride +
            (size_t)x * (size_t)surface->bytes_per_pixel;
        memcpy(patch + (size_t)row * row_size, source, row_size);
    }
}

static void restore_patch_to_surface(struct quill_surface *surface,
                                     int x, int y, int width, int height,
                                     const unsigned char *patch) {
    size_t row_size = (size_t)width * (size_t)surface->bytes_per_pixel;
    for (int row = 0; row < height; ++row) {
        unsigned char *destination =
            surface->pixels + (size_t)(y + row) * (size_t)surface->stride +
            (size_t)x * (size_t)surface->bytes_per_pixel;
        memcpy(destination, patch + (size_t)row * row_size, row_size);
    }
}

int main(int argc, char **argv) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "map_demo") != 0) return 1;

    int max_steps = argc > 1 ? atoi(argv[1]) : 0;

    struct quill_surface surface;
    if (quill_demo_surface(&runtime, &surface) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    const int width = surface.width;
    const int height = surface.height;

    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);

    map_render_static(&surface);
    unsigned long initial_token = quill_swap(0, 0, width, height, 3, 1);
    fprintf(stderr, "map_demo: initial refresh token=%lu\n", initial_token);
    if (!initial_token) {
        quill_demo_runtime_close(&runtime);
        return 2;
    }

    int path[][2] = {
        {width / 2 - 470, height / 2 - 30},
        {width / 2 - 380, height / 2 - 20},
        {width / 2 - 290, height / 2 - 5},
        {width / 2 - 200, height / 2 + 15},
        {width / 2 - 110, height / 2 + 35},
        {width / 2 - 20, height / 2 + 45},
        {width / 2 + 70, height / 2 + 35},
        {width / 2 + 160, height / 2 + 15},
        {width / 2 + 250, height / 2 - 5},
        {width / 2 + 340, height / 2 - 22},
        {width / 2 + 430, height / 2 - 35},
    };
    int npath = (int)(sizeof path / sizeof path[0]);
    size_t patch_capacity =
        (size_t)MAP_FOOT_BOUNDS_WIDTH * MAP_FOOT_BOUNDS_HEIGHT *
        (size_t)surface.bytes_per_pixel;
    unsigned char *background_patch = malloc(patch_capacity);
    if (!background_patch) {
        fprintf(stderr, "map_demo: cannot allocate footprint backing patch\n");
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    int status = 0;
    int step = 0;
    while (!quill_demo_quit_requested(&runtime) &&
           (max_steps <= 0 || step < max_steps)) {
        int x = path[step % npath][0];
        int y = path[step % npath][1] + ((step / npath) % 2) * 110;
        int side = (step % 2) ? 1 : -1;
        int rx, ry, rw, rh;
        map_foot_bounds(&surface, x, y, &rx, &ry, &rw, &rh);
        if (rw <= 0 || rh <= 0) {
            fprintf(stderr, "map_demo: footprint is outside the surface\n");
            status = 5;
            break;
        }
        copy_patch_from_surface(&surface, rx, ry, rw, rh, background_patch);

        map_render_foot(&surface, x, y, side, 0x00);
        unsigned long draw_token = quill_swap(rx, ry, rw, rh, 0, 0);
        if (!draw_token) {
            fprintf(stderr, "map_demo: footprint refresh failed at step %d\n", step);
            restore_patch_to_surface(&surface, rx, ry, rw, rh,
                                     background_patch);
            status = 3;
            break;
        }

        for (int i = 0; i < 10 && !quill_demo_quit_requested(&runtime); i++)
            quill_demo_wait(&runtime, 45);
        restore_patch_to_surface(&surface, rx, ry, rw, rh, background_patch);
        if (quill_demo_quit_requested(&runtime)) break;
        unsigned long erase_token = quill_swap(rx, ry, rw, rh, 0, 0);
        if (!erase_token) {
            fprintf(stderr, "map_demo: erase refresh failed at step %d\n", step);
            status = 4;
            break;
        }

        step++;
        if (step % 28 == 0)
            quill_swap(0, 0, width, height, 3, 1);
    }

    free(background_patch);
    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "map_demo: bye after %d steps\n", step);
    return status;
}
