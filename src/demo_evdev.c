#define _POSIX_C_SOURCE 200809L

#include "demo_evdev.h"

#include "demo_runtime.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int open_input(struct quill_demo_runtime *runtime,
                      enum quill_input_role role) {
    char path[64];
    char name[128];
    for (int index = 0; index < 64; ++index) {
        snprintf(path, sizeof path, "/sys/class/input/event%d/device/name", index);
        FILE *name_file = fopen(path, "r");
        if (!name_file) continue;
        int have_name = fgets(name, sizeof name, name_file) != NULL;
        fclose(name_file);
        if (!have_name || !quill_input_name_matches(name, role)) continue;

        snprintf(path, sizeof path, "/dev/input/event%d", index);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        runtime->input_grabbed[role] = ioctl(fd, EVIOCGRAB, 1) == 0;
        name[strcspn(name, "\r\n")] = 0;
        fprintf(stderr, "%s: %s input %s -> %s\n", runtime->tag,
                quill_input_role_name(role), name, path);
        return fd;
    }
    return -1;
}

void quill_demo_runtime_open_inputs(struct quill_demo_runtime *runtime,
                                    unsigned int roles) {
    for (int role = 0; role < QUILL_INPUT_ROLE_COUNT; ++role) {
        if ((roles & (1u << role)) && runtime->input_fds[role] < 0)
            runtime->input_fds[role] =
                open_input(runtime, (enum quill_input_role)role);
    }
}

int quill_demo_input_fd(const struct quill_demo_runtime *runtime,
                        enum quill_input_role role) {
    if (role < 0 || role >= QUILL_INPUT_ROLE_COUNT) return -1;
    return runtime->input_fds[role];
}

static void drain_power_input(struct quill_demo_runtime *runtime) {
    struct input_event events[64];
    int power_fd = runtime->input_fds[QUILL_INPUT_ROLE_POWER];
    if (power_fd < 0) return;

    ssize_t bytes_read;
    while ((bytes_read = read(power_fd, events, sizeof events)) > 0) {
        int count = (int)(bytes_read / (ssize_t)sizeof events[0]);
        for (int index = 0; index < count; ++index) {
            if (events[index].type == EV_KEY && events[index].code == KEY_POWER &&
                events[index].value == 1)
                runtime->quit_requested = 1;
        }
    }
}

static void drain_touch_input(struct quill_demo_runtime *runtime) {
    struct input_event events[64];
    int touch_fd = runtime->input_fds[QUILL_INPUT_ROLE_TOUCH];
    if (touch_fd < 0) return;

    ssize_t bytes_read;
    while ((bytes_read = read(touch_fd, events, sizeof events)) > 0) {
        int count = (int)(bytes_read / (ssize_t)sizeof events[0]);
        for (int index = 0; index < count; ++index) {
            struct input_event *event = &events[index];
            if (event->type == EV_ABS && event->code == ABS_MT_SLOT) {
                runtime->current_touch_slot = event->value;
                if (runtime->current_touch_slot < 0) runtime->current_touch_slot = 0;
                if (runtime->current_touch_slot >= QUILL_INPUT_MAX_SLOTS)
                    runtime->current_touch_slot = QUILL_INPUT_MAX_SLOTS - 1;
            } else if (event->type == EV_ABS &&
                       event->code == ABS_MT_TRACKING_ID) {
                runtime->touch_slot_active[runtime->current_touch_slot] =
                    event->value != -1;
                int fingers = 0;
                for (int slot = 0; slot < QUILL_INPUT_MAX_SLOTS; ++slot)
                    fingers += runtime->touch_slot_active[slot];
                if (fingers >= 5) runtime->quit_requested = 1;
            }
        }
    }
}

void quill_demo_evdev_drain_exit_inputs(struct quill_demo_runtime *runtime) {
    drain_power_input(runtime);
    drain_touch_input(runtime);
}

void quill_demo_evdev_close_inputs(struct quill_demo_runtime *runtime) {
    for (int role = 0; role < QUILL_INPUT_ROLE_COUNT; ++role) {
        if (runtime->input_fds[role] < 0) continue;
        if (runtime->input_grabbed[role])
            ioctl(runtime->input_fds[role], EVIOCGRAB, 0);
        close(runtime->input_fds[role]);
        runtime->input_fds[role] = -1;
        runtime->input_grabbed[role] = 0;
    }
}
