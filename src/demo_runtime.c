#define _POSIX_C_SOURCE 200809L

#include "demo_runtime.h"

#include "demo_evdev.h"
#include "quill.h"
#include "quit_signal.h"

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int quill_demo_runtime_init(struct quill_demo_runtime *runtime,
                            const char *tag) {
    memset(runtime, 0, sizeof *runtime);
    runtime->tag = tag ? tag : "quill_demo";
    runtime->signal_fd = -1;
    for (int role = 0; role < QUILL_INPUT_ROLE_COUNT; ++role)
        runtime->input_fds[role] = -1;

    if (quill_block_termination_signals() != 0) {
        fprintf(stderr, "%s: cannot block termination signals: %s\n",
                runtime->tag, strerror(errno));
        return -1;
    }
    runtime->signal_fd = quill_open_termination_signal_fd();
    if (runtime->signal_fd >= 0) return 0;

    int saved_errno = errno;
    fprintf(stderr, "%s: cannot open termination signal fd: %s\n",
            runtime->tag, strerror(saved_errno));
    errno = saved_errno;
    return -1;
}

int quill_demo_quit_requested(const struct quill_demo_runtime *runtime) {
    return runtime->quit_requested;
}

void quill_demo_request_quit(struct quill_demo_runtime *runtime) {
    runtime->quit_requested = 1;
}

static int poll_once(struct quill_demo_runtime *runtime,
                     unsigned int timeout_ms, int wait_forever) {
    struct pollfd pollfds[QUILL_INPUT_ROLE_COUNT + 1];
    pollfds[0].fd = runtime->signal_fd;
    pollfds[0].events = POLLIN;
    pollfds[0].revents = 0;
    for (int role = 0; role < QUILL_INPUT_ROLE_COUNT; ++role) {
        pollfds[role + 1].fd = runtime->input_fds[role];
        pollfds[role + 1].events = POLLIN;
        pollfds[role + 1].revents = 0;
    }

    int poll_result;
    do {
        int poll_timeout = wait_forever
                               ? -1
                               : timeout_ms > (unsigned int)INT_MAX
                                     ? INT_MAX
                                     : (int)timeout_ms;
        poll_result = poll(pollfds, QUILL_INPUT_ROLE_COUNT + 1, poll_timeout);
    } while (poll_result < 0 && errno == EINTR);

    if (poll_result < 0) {
        fprintf(stderr, "%s: input poll failed: %s\n", runtime->tag,
                strerror(errno));
        runtime->quit_requested = 1;
    }

    short signal_revents = pollfds[0].revents;
    if (signal_revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) {
        int signal_result = quill_drain_termination_signal_fd(runtime->signal_fd);
        if (signal_result != 0 ||
            (signal_revents & (POLLERR | POLLHUP | POLLNVAL)))
            runtime->quit_requested = 1;
    }
    for (int role = 0; role < QUILL_INPUT_ROLE_COUNT; ++role) {
        short revents = pollfds[role + 1].revents;
        if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "%s: %s input disconnected\n", runtime->tag,
                    quill_input_role_name((enum quill_input_role)role));
            runtime->quit_requested = 1;
        }
    }
    quill_demo_evdev_drain_exit_inputs(runtime);
    quill_process_events();
    return runtime->quit_requested;
}

int quill_demo_wait(struct quill_demo_runtime *runtime, int timeout_ms) {
    if (runtime->quit_requested) return 1;
    if (timeout_ms < 0) {
        fprintf(stderr, "%s: negative wait timeout rejected: %d\n",
                runtime->tag, timeout_ms);
        runtime->quit_requested = 1;
        errno = EINVAL;
        return 1;
    }
    return poll_once(runtime, (unsigned int)timeout_ms, 0);
}

void quill_demo_wait_for_exit(struct quill_demo_runtime *runtime) {
    while (!runtime->quit_requested) poll_once(runtime, 0, 1);
}

void quill_demo_runtime_close(struct quill_demo_runtime *runtime) {
    quill_demo_evdev_close_inputs(runtime);
    if (runtime->signal_fd >= 0) {
        close(runtime->signal_fd);
        runtime->signal_fd = -1;
    }
}
