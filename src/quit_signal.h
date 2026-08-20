#pragma once

#include <errno.h>
#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>

static inline int quill_termination_signal_set(sigset_t *mask) {
    if (sigemptyset(mask) != 0) return -1;
    if (sigaddset(mask, SIGTERM) != 0) return -1;
    return sigaddset(mask, SIGINT);
}

static inline int quill_block_termination_signals(void) {
    sigset_t mask;
    if (quill_termination_signal_set(&mask) != 0) return -1;
    return sigprocmask(SIG_BLOCK, &mask, NULL);
}

static inline int quill_open_termination_signal_fd(void) {
    sigset_t mask;
    if (quill_termination_signal_set(&mask) != 0) return -1;
    return signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
}

static inline int quill_drain_termination_signal_fd(int fd) {
    int requested = 0;
    for (;;) {
        struct signalfd_siginfo signal_info;
        ssize_t bytes_read = read(fd, &signal_info, sizeof signal_info);
        if (bytes_read == (ssize_t)sizeof signal_info) {
            if (signal_info.ssi_signo == SIGTERM || signal_info.ssi_signo == SIGINT)
                requested = 1;
            continue;
        }
        if (bytes_read < 0 && errno == EINTR) continue;
        if (bytes_read < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return requested;
        return requested ? requested : -1;
    }
}
