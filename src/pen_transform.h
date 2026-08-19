#pragma once

#include "quill.h"

#include <stdint.h>

struct quill_pen_transform {
    int raw_min_x;
    int raw_max_x;
    int raw_min_y;
    int raw_max_y;
    int screen_width;
    int screen_height;
    enum quill_pen_orientation orientation;
};

static inline int quill_pen_transform_init(
        struct quill_pen_transform *transform,
        int raw_min_x, int raw_max_x, int raw_min_y, int raw_max_y,
        int screen_width, int screen_height,
        enum quill_pen_orientation orientation) {
    if (!transform || raw_max_x <= raw_min_x || raw_max_y <= raw_min_y ||
        screen_width <= 0 || screen_height <= 0 ||
        (orientation != QUILL_PEN_DIRECT &&
         orientation != QUILL_PEN_ROTATE_270))
        return -1;
    transform->raw_min_x = raw_min_x;
    transform->raw_max_x = raw_max_x;
    transform->raw_min_y = raw_min_y;
    transform->raw_max_y = raw_max_y;
    transform->screen_width = screen_width;
    transform->screen_height = screen_height;
    transform->orientation = orientation;
    return 0;
}

static inline int quill_map_pen_axis(int value, int minimum, int maximum,
                                     int extent, int invert) {
    if (value < minimum) value = minimum;
    if (value > maximum) value = maximum;
    int64_t offset = (int64_t)value - (int64_t)minimum;
    int64_t range = (int64_t)maximum - (int64_t)minimum;
    if (invert) offset = range - offset;
    return range > 0 && extent > 1 ? (int)(offset * (extent - 1) / range) : 0;
}

static inline void quill_map_pen(const struct quill_pen_transform *transform,
                                 int raw_x, int raw_y, int *screen_x, int *screen_y) {
    if (transform->orientation == QUILL_PEN_ROTATE_270) {
        *screen_x = quill_map_pen_axis(raw_y, transform->raw_min_y,
                                       transform->raw_max_y,
                                       transform->screen_width, 0);
        *screen_y = quill_map_pen_axis(raw_x, transform->raw_min_x,
                                       transform->raw_max_x,
                                       transform->screen_height, 1);
        return;
    }

    *screen_x = quill_map_pen_axis(raw_x, transform->raw_min_x,
                                   transform->raw_max_x,
                                   transform->screen_width, 0);
    *screen_y = quill_map_pen_axis(raw_y, transform->raw_min_y,
                                   transform->raw_max_y,
                                   transform->screen_height, 0);
}
