#define _POSIX_C_SOURCE 200809L

#include "demo_evdev.h"
#include "demo_runtime.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void quill_process_events(void) {}

static void send_signal_after_delay(int signal_number) {
    struct timespec delay;
    delay.tv_sec = 0;
    delay.tv_nsec = 10000000;
    nanosleep(&delay, NULL);
    kill(getppid(), signal_number);
    _exit(0);
}

static void wait_for_child(pid_t child) {
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

static void test_signal_wakes_long_wait(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    int signal_fd = runtime.signal_fd;

    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) send_signal_after_delay(SIGTERM);

    alarm(2);
    assert(quill_demo_wait(&runtime, INT_MAX) == 1);
    alarm(0);
    assert(quill_demo_quit_requested(&runtime));
    wait_for_child(child);
    quill_demo_runtime_close(&runtime);
    errno = 0;
    assert(fcntl(signal_fd, F_GETFD) == -1);
    assert(errno == EBADF);
}

static void test_negative_wait_is_rejected(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    errno = 0;
    assert(quill_demo_wait(&runtime, -1) == 1);
    assert(errno == EINVAL);
    assert(quill_demo_quit_requested(&runtime));
    quill_demo_runtime_close(&runtime);
}

static void test_wait_for_exit(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);

    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) send_signal_after_delay(SIGINT);

    alarm(2);
    quill_demo_wait_for_exit(&runtime);
    alarm(0);
    assert(quill_demo_quit_requested(&runtime));
    wait_for_child(child);
    quill_demo_runtime_close(&runtime);
}

static void attach_nonblocking_pipe(struct quill_demo_runtime *runtime,
                                    enum quill_input_role role,
                                    int pipe_fds[2]) {
    assert(pipe(pipe_fds) == 0);
    int flags = fcntl(pipe_fds[0], F_GETFL);
    assert(flags >= 0);
    assert(fcntl(pipe_fds[0], F_SETFL, flags | O_NONBLOCK) == 0);
    runtime->input_fds[role] = pipe_fds[0];
}

static void test_power_input_requests_quit(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    int pipe_fds[2];
    attach_nonblocking_pipe(&runtime, QUILL_INPUT_ROLE_POWER, pipe_fds);

    struct input_event event = {0};
    event.type = EV_KEY;
    event.code = KEY_POWER;
    event.value = 1;
    assert(write(pipe_fds[1], &event, sizeof event) == (ssize_t)sizeof event);
    assert(quill_demo_wait(&runtime, 0) == 1);
    assert(quill_demo_quit_requested(&runtime));

    quill_demo_runtime_close(&runtime);
    close(pipe_fds[1]);
}

static void test_input_disconnect_requests_quit(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    int pipe_fds[2];
    attach_nonblocking_pipe(&runtime, QUILL_INPUT_ROLE_POWER, pipe_fds);
    close(pipe_fds[1]);

    assert(quill_demo_wait(&runtime, 100) == 1);
    assert(quill_demo_quit_requested(&runtime));
    quill_demo_runtime_close(&runtime);
}

static void test_five_finger_input_requests_quit(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    int pipe_fds[2];
    attach_nonblocking_pipe(&runtime, QUILL_INPUT_ROLE_TOUCH, pipe_fds);

    struct input_event events[10] = {0};
    for (int slot = 0; slot < 5; ++slot) {
        events[slot * 2].type = EV_ABS;
        events[slot * 2].code = ABS_MT_SLOT;
        events[slot * 2].value = slot;
        events[slot * 2 + 1].type = EV_ABS;
        events[slot * 2 + 1].code = ABS_MT_TRACKING_ID;
        events[slot * 2 + 1].value = slot + 1;
    }
    assert(write(pipe_fds[1], events, sizeof events) ==
           (ssize_t)sizeof events);
    assert(quill_demo_wait(&runtime, 0) == 1);
    assert(quill_demo_quit_requested(&runtime));

    quill_demo_runtime_close(&runtime);
    close(pipe_fds[1]);
}

static void test_close_releases_descriptors(void) {
    struct quill_demo_runtime runtime;
    assert(quill_demo_runtime_init(&runtime, "runtime_test") == 0);
    int signal_fd = runtime.signal_fd;
    int pipe_fds[2];
    assert(pipe(pipe_fds) == 0);
    assert(quill_demo_input_fd(&runtime, QUILL_INPUT_ROLE_PEN) == -1);
    assert(quill_demo_input_fd(&runtime, (enum quill_input_role)-1) == -1);
    assert(quill_demo_input_fd(&runtime, QUILL_INPUT_ROLE_COUNT) == -1);
    runtime.input_fds[QUILL_INPUT_ROLE_PEN] = pipe_fds[0];
    runtime.input_grabbed[QUILL_INPUT_ROLE_PEN] = 1;
    assert(quill_demo_input_fd(&runtime, QUILL_INPUT_ROLE_PEN) == pipe_fds[0]);

    quill_demo_runtime_close(&runtime);
    errno = 0;
    assert(fcntl(signal_fd, F_GETFD) == -1);
    assert(errno == EBADF);
    errno = 0;
    assert(fcntl(pipe_fds[0], F_GETFD) == -1);
    assert(errno == EBADF);
    close(pipe_fds[1]);

    sigset_t current_mask;
    assert(sigprocmask(SIG_SETMASK, NULL, &current_mask) == 0);
    assert(sigismember(&current_mask, SIGINT) == 1);
    assert(sigismember(&current_mask, SIGTERM) == 1);
}

int main(void) {
    test_signal_wakes_long_wait();
    test_negative_wait_is_rejected();
    test_wait_for_exit();
    test_power_input_requests_quit();
    test_input_disconnect_requests_quit();
    test_five_finger_input_requests_quit();
    test_close_releases_descriptors();
    return 0;
}
