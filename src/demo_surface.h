#pragma once

#include "demo_runtime.h"
#include "quill_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

int quill_demo_surface(struct quill_demo_runtime *runtime,
                       struct quill_surface *surface);
int quill_demo_require_color(const struct quill_demo_runtime *runtime,
                             const struct quill_surface *surface);

#ifdef __cplusplus
}
#endif
