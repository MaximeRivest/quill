#pragma once

#include "quill.h"

enum {
    MAP_FOOT_BOUNDS_LEFT = 24,
    MAP_FOOT_BOUNDS_TOP = 34,
    MAP_FOOT_BOUNDS_WIDTH = 48,
    MAP_FOOT_BOUNDS_HEIGHT = 54,
};

// `surface` must come from quill_get_surface(), except in tests where its
// storage size is independently known. Descriptor coherence alone cannot
// establish the capacity of an arbitrary pointer.
void map_render_static(struct quill_surface *surface);
void map_render_foot(struct quill_surface *surface, int x, int y,
                     int side, unsigned char value);
void map_foot_bounds(const struct quill_surface *surface, int x, int y,
                     int *rect_x, int *rect_y, int *rect_width,
                     int *rect_height);
