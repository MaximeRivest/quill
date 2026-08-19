#include "map_renderer.h"

#include "quill_surface.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void put_gray(struct quill_surface *surface, int x, int y,
                     unsigned char value) {
    quill_surface_store_gray(surface, x, y, value);
}

static void stamp(struct quill_surface *surface, int center_x, int center_y,
                  int radius, unsigned char value) {
    for (int offset_y = -radius; offset_y <= radius; ++offset_y)
        for (int offset_x = -radius; offset_x <= radius; ++offset_x)
            if (offset_x * offset_x + offset_y * offset_y <= radius * radius)
                put_gray(surface, center_x + offset_x, center_y + offset_y,
                         value);
}

static void line(struct quill_surface *surface, int x0, int y0, int x1,
                 int y1, int radius, unsigned char value) {
    int delta_x = abs(x1 - x0);
    int delta_y = abs(y1 - y0);
    int steps = delta_x > delta_y ? delta_x : delta_y;
    if (steps < 1) steps = 1;
    for (int step = 0; step <= steps; ++step) {
        int x = x0 + (x1 - x0) * step / steps;
        int y = y0 + (y1 - y0) * step / steps;
        stamp(surface, x, y, radius, value);
    }
}

static void room(struct quill_surface *surface, int x, int y, int width,
                 int height) {
    line(surface, x, y, x + width, y, 3, 0x00);
    line(surface, x + width, y, x + width, y + height, 3, 0x00);
    line(surface, x + width, y + height, x, y + height, 3, 0x00);
    line(surface, x, y + height, x, y, 3, 0x00);
    for (int offset = 26; offset < width - 20; offset += 44)
        line(surface, x + offset, y + 8, x + offset - 18, y + 26, 1, 0xb8);
}

void map_render_static(struct quill_surface *surface) {
    if (!quill_surface_is_coherent(surface)) return;
    memset(surface->pixels, 0xff, surface->size);

    int margin_x = surface->width / 10;
    int margin_y = surface->height / 10;
    int map_width = surface->width - 2 * margin_x;
    int map_height = surface->height - 2 * margin_y;

    line(surface, margin_x, margin_y, margin_x + map_width, margin_y, 5, 0x00);
    line(surface, margin_x + map_width, margin_y, margin_x + map_width,
         margin_y + map_height, 5, 0x00);
    line(surface, margin_x + map_width, margin_y + map_height, margin_x,
         margin_y + map_height, 5, 0x00);
    line(surface, margin_x, margin_y + map_height, margin_x, margin_y, 5, 0x00);
    line(surface, margin_x + 24, margin_y + 24,
         margin_x + map_width - 24, margin_y + 24, 1, 0x55);
    line(surface, margin_x + map_width - 24, margin_y + 24,
         margin_x + map_width - 24, margin_y + map_height - 24, 1, 0x55);
    line(surface, margin_x + map_width - 24, margin_y + map_height - 24,
         margin_x + 24, margin_y + map_height - 24, 1, 0x55);
    line(surface, margin_x + 24, margin_y + map_height - 24,
         margin_x + 24, margin_y + 24, 1, 0x55);

    room(surface, margin_x + 100, margin_y + 130, 420, 300);
    room(surface, margin_x + map_width - 560, margin_y + 120, 430, 330);
    room(surface, margin_x + 180, margin_y + map_height - 480, 470, 300);
    room(surface, margin_x + map_width - 640, margin_y + map_height - 520,
         480, 350);
    room(surface, surface->width / 2 - 230,
         surface->height / 2 - 190, 460, 380);

    line(surface, margin_x + 520, margin_y + 280,
         surface->width / 2 - 230, surface->height / 2, 7, 0x00);
    line(surface, surface->width / 2 + 230, surface->height / 2,
         margin_x + map_width - 560, margin_y + 280, 7, 0x00);
    line(surface, surface->width / 2, surface->height / 2 + 190,
         margin_x + 415, margin_y + map_height - 480, 7, 0x00);
    line(surface, surface->width / 2 + 80,
         surface->height / 2 + 190, margin_x + map_width - 400,
         margin_y + map_height - 520, 7, 0x00);
    line(surface, surface->width / 2 - 40,
         surface->height / 2 - 190, surface->width / 2 - 40,
         margin_y + 120, 5, 0x00);

    line(surface, margin_x + 210, margin_y + 70,
         margin_x + map_width - 210, margin_y + 70, 2, 0x55);
    line(surface, margin_x + 270, margin_y + 95,
         margin_x + map_width - 270, margin_y + 95, 1, 0x88);
}

void map_render_foot(struct quill_surface *surface, int x, int y,
                     int side, unsigned char value) {
    if (!quill_surface_is_coherent(surface)) return;
    stamp(surface, x, y, 8, value);
    stamp(surface, x + side * 8, y - 13, 5, value);
    stamp(surface, x + side * 2, y - 20, 3, value);
    stamp(surface, x + side * 9, y - 22, 3, value);
}

void map_foot_bounds(const struct quill_surface *surface, int x, int y,
                     int *rect_x, int *rect_y, int *rect_width,
                     int *rect_height) {
    if (!rect_x || !rect_y || !rect_width || !rect_height) return;
    *rect_x = 0;
    *rect_y = 0;
    *rect_width = 0;
    *rect_height = 0;
    if (!quill_surface_is_coherent(surface)) return;

    int64_t left = (int64_t)x - MAP_FOOT_BOUNDS_LEFT;
    int64_t top = (int64_t)y - MAP_FOOT_BOUNDS_TOP;
    int64_t right = left + MAP_FOOT_BOUNDS_WIDTH;
    int64_t bottom = top + MAP_FOOT_BOUNDS_HEIGHT;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right < 0) right = 0;
    if (bottom < 0) bottom = 0;
    if (left > surface->width) left = surface->width;
    if (top > surface->height) top = surface->height;
    if (right > surface->width) right = surface->width;
    if (bottom > surface->height) bottom = surface->height;

    *rect_x = (int)left;
    *rect_y = (int)top;
    *rect_width = (int)(right - left);
    *rect_height = (int)(bottom - top);
}
