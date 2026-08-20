#pragma once

#include "pen_transform.h"
#include "quill_surface.h"

#include <linux/input.h>
#include <stdio.h>
#include <sys/ioctl.h>

static inline int quill_configure_pen(int fd,
                                      const struct quill_surface *surface,
                                      const char *tag,
                                      struct quill_pen_transform *transform) {
    if (!surface || surface->pen_orientation == QUILL_PEN_ORIENTATION_UNKNOWN) {
        fprintf(stderr, "%s: no pen orientation for this display profile\n",
                tag);
        return -1;
    }
    struct input_absinfo x = {0};
    struct input_absinfo y = {0};
    if (ioctl(fd, EVIOCGABS(ABS_X), &x) < 0 || x.maximum <= x.minimum ||
        ioctl(fd, EVIOCGABS(ABS_Y), &y) < 0 || y.maximum <= y.minimum) {
        fprintf(stderr, "%s: cannot read pen axis ranges\n", tag);
        return -1;
    }

    if (quill_pen_transform_init(transform, x.minimum, x.maximum,
                                 y.minimum, y.maximum, surface->width,
                                 surface->height,
                                 surface->pen_orientation) != 0)
        return -1;
    fprintf(stderr, "%s: pen axes x=%d..%d y=%d..%d transform=%s\n",
            tag, x.minimum, x.maximum, y.minimum, y.maximum,
            surface->pen_orientation == QUILL_PEN_ROTATE_270
                ? "rotate-270" : "direct");
    return 0;
}
