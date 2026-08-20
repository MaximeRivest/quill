#define _POSIX_C_SOURCE 200809L

#include "demo_runtime.h"
#include "quill.h"

#include <limits.h>

int main(void) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "device_term_probe") != 0) return 2;
    if (quill_init() != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    while (!quill_demo_quit_requested(&runtime))
        quill_demo_wait(&runtime, INT_MAX);
    quill_demo_runtime_close(&runtime);
    return 0;
}
