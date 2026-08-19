#include "demo_surface.h"

#include <stdio.h>

int quill_demo_surface(struct quill_demo_runtime *runtime,
                       struct quill_surface *surface) {
    int init_result = quill_init();
    if (init_result != 0) {
        fprintf(stderr, "%s: quill_init failed (%d)\n", runtime->tag,
                init_result);
        return -1;
    }
    if (quill_get_surface(surface) != 0) {
        fprintf(stderr, "%s: initialized surface is unavailable\n",
                runtime->tag);
        return -1;
    }
    fprintf(stderr,
            "%s: %dx%d stride %d bpp %d fmt %d model %d\n",
            runtime->tag, surface->width, surface->height, surface->stride,
            surface->bytes_per_pixel, surface->format, (int)surface->model);
    return 0;
}

int quill_demo_require_color(const struct quill_demo_runtime *runtime,
                             const struct quill_surface *surface) {
    if (quill_supports_color()) return 0;
    fprintf(stderr, "%s: color display required (model %d, %dx%d)\n",
            runtime->tag, (int)surface->model, surface->width, surface->height);
    return 2;
}
