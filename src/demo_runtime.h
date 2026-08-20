#pragma once

#include "input_names.h"

#define QUILL_INPUT_MAX_SLOTS 32
#define QUILL_INPUT_PEN (1u << QUILL_INPUT_ROLE_PEN)
#define QUILL_INPUT_POWER (1u << QUILL_INPUT_ROLE_POWER)
#define QUILL_INPUT_TOUCH (1u << QUILL_INPUT_ROLE_TOUCH)
#define QUILL_INPUT_EXIT_DEVICES (QUILL_INPUT_POWER | QUILL_INPUT_TOUCH)

struct quill_demo_runtime {
    const char *tag;
    int input_fds[QUILL_INPUT_ROLE_COUNT];
    unsigned char input_grabbed[QUILL_INPUT_ROLE_COUNT];
    int signal_fd;
    int current_touch_slot;
    unsigned char touch_slot_active[QUILL_INPUT_MAX_SLOTS];
    int quit_requested;
};

#ifdef __cplusplus
extern "C" {
#endif

int quill_demo_runtime_init(struct quill_demo_runtime *runtime,
                            const char *tag);
int quill_demo_quit_requested(const struct quill_demo_runtime *runtime);
void quill_demo_request_quit(struct quill_demo_runtime *runtime);
int quill_demo_wait(struct quill_demo_runtime *runtime, int timeout_ms);
void quill_demo_wait_for_exit(struct quill_demo_runtime *runtime);
void quill_demo_runtime_close(struct quill_demo_runtime *runtime);

#ifdef __cplusplus
}
#endif
