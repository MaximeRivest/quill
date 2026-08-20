#pragma once

#include "input_names.h"

struct quill_demo_runtime;

#ifdef __cplusplus
extern "C" {
#endif

void quill_demo_runtime_open_inputs(struct quill_demo_runtime *runtime,
                                    unsigned int roles);
int quill_demo_input_fd(const struct quill_demo_runtime *runtime,
                        enum quill_input_role role);
void quill_demo_evdev_drain_exit_inputs(struct quill_demo_runtime *runtime);
void quill_demo_evdev_close_inputs(struct quill_demo_runtime *runtime);

#ifdef __cplusplus
}
#endif
