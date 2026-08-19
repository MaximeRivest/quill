#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
enum mode { MODE_TAKEOVER, MODE_RECOVER };
enum phase { CLAIMED, ACQUIRING, READY, STARTING, RUNNING, RESTORING };
enum service { SERVICE_UNKNOWN, SERVICE_ACTIVE, SERVICE_INACTIVE, SERVICE_FAILED };
enum child_reap_result { CHILD_REAPED, CHILD_REAP_INTERRUPTED, CHILD_REAP_FAILED };
struct record {
    pid_t owner;
    enum phase phase;
    enum service original;
    bool wake;
    pid_t pgid;
};
struct supervisor {
    const char *systemctl;
    const char *state_path;
    const char *lock_dir;
    const char *wake_lock;
    const char *wake_unlock;
    const char *proc_root;
    unsigned int term_timeout_ms;
    unsigned int start_delay_ms;
    char guard_path[PATH_MAX];
    char state_temp_path[PATH_MAX];
    int guard_fd;
    pid_t child;
    bool child_reaped;
    int child_wait_status;
    struct record record;
};
static volatile sig_atomic_t caught_signal;
static const char *const phase_names[] = {"claimed",  "acquiring", "ready",
                                          "starting", "running",   "restoring"};
static const char *const service_names[] = {"unknown", "active", "inactive", "failed"};
static void log_message(const char *message) {
    fprintf(stderr, "panel-supervisor: %s\n", message);
}
static const char *env_or(const char *name, const char *fallback) {
    const char *value = getenv(name);
    return value != NULL && value[0] != '\0' ? value : fallback;
}
static unsigned int env_milliseconds(const char *name, unsigned int fallback) {
    const char *text = getenv(name);
    char *end = NULL;
    unsigned long value;
    if (text == NULL || text[0] == '\0') return fallback;
    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > INT_MAX) return fallback;
    return (unsigned int)value;
}
static bool configure(struct supervisor *s) {
    memset(s, 0, sizeof(*s));
    s->systemctl = env_or("QUILL_PANEL_SYSTEMCTL", "systemctl");
    s->state_path = env_or("QUILL_PANEL_STATE_FILE",
                           env_or("QUILL_PANEL_OWNER_DIR", "/tmp/quill-panel-session.lock"));
    s->lock_dir = env_or("QUILL_PANEL_LOCK_DIR", "/tmp");
    s->wake_lock = env_or("QUILL_PANEL_WAKE_LOCK", "/sys/power/wake_lock");
    s->wake_unlock = env_or("QUILL_PANEL_WAKE_UNLOCK", "/sys/power/wake_unlock");
    s->proc_root = env_or("QUILL_PANEL_PROC_ROOT", "/proc");
    s->term_timeout_ms = env_milliseconds("QUILL_PANEL_TERM_TIMEOUT_MS", 5000);
    s->start_delay_ms = env_milliseconds("QUILL_PANEL_START_DELAY_MS", 1000);
    s->guard_fd = -1;
    s->child = -1;
    if (snprintf(s->guard_path, sizeof(s->guard_path), "%s.guard", s->state_path) >=
            (int)sizeof(s->guard_path) ||
        snprintf(s->state_temp_path, sizeof(s->state_temp_path), "%s.tmp", s->state_path) >=
            (int)sizeof(s->state_temp_path)) {
        log_message("panel state path is too long");
        return false;
    }
    return true;
}
static void signal_handler(int signal_number) {
    if (caught_signal == 0) caught_signal = signal_number;
}
static bool install_signal_handlers(void) {
    struct sigaction action, ignored;
    memset(&action, 0, sizeof(action));
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    memset(&ignored, 0, sizeof(ignored));
    ignored.sa_handler = SIG_IGN;
    sigemptyset(&ignored.sa_mask);
    return sigaction(SIGPIPE, &ignored, NULL) == 0 && sigaction(SIGHUP, &action, NULL) == 0 &&
           sigaction(SIGINT, &action, NULL) == 0 && sigaction(SIGTERM, &action, NULL) == 0;
}
static void reset_signal_handlers(void) {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGHUP, &action, NULL);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGTERM, &action, NULL);
    (void)sigaction(SIGPIPE, &action, NULL);
}
static void nap(unsigned int milliseconds) {
    struct timespec delay = {
        .tv_sec = (time_t)(milliseconds / 1000),
        .tv_nsec = (long)(milliseconds % 1000) * 1000000L,
    };
    (void)nanosleep(&delay, NULL);
}
static bool write_all(int fd, const char *buffer, size_t size) {
    while (size > 0) {
        ssize_t written = write(fd, buffer, size);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        buffer += (size_t)written;
        size -= (size_t)written;
    }
    return true;
}
static bool record_coherent(const struct record *record) {
    if (record->owner <= 0 || record->pgid < 0 || record->phase < CLAIMED ||
        record->phase > RESTORING || record->original < SERVICE_UNKNOWN ||
        record->original > SERVICE_FAILED)
        return false;
    if (record->phase == CLAIMED)
        return record->original == SERVICE_UNKNOWN && !record->wake && record->pgid == 0;
    if (record->original == SERVICE_UNKNOWN) return false;
    if (record->phase == RUNNING) return record->pgid > 0;
    return record->pgid == 0;
}
static bool sync_parent(const char *path) {
    char parent[PATH_MAX];
    if (snprintf(parent, sizeof(parent), "%s", path) >= (int)sizeof(parent)) return false;
    char *slash = strrchr(parent, '/');
    if (slash == NULL)
        strcpy(parent, ".");
    else if (slash == parent)
        slash[1] = '\0';
    else
        *slash = '\0';
    int fd = open(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    bool okay = fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP;
    if (close(fd) != 0) okay = false;
    return okay;
}
static bool parse_record(char *text, struct record *record) {
    unsigned int version;
    long owner, pgid;
    unsigned int wake;
    char phase[16], service[16], tail;
    int consumed = 0;
    if (sscanf(text, "%u|%ld|%15[^|]|%15[^|]|%u|%ld%n%c", &version, &owner, phase, service, &wake,
               &pgid, &consumed, &tail) != 7 ||
        tail != '\n' || text[consumed + 1] != '\0' || version != 2 || owner <= 0 ||
        owner > INT_MAX || pgid < 0 || pgid > INT_MAX || wake > 1) {
        return false;
    }
    int phase_value, service_value;
    for (phase_value = CLAIMED; phase_value <= RESTORING; ++phase_value)
        if (strcmp(phase, phase_names[phase_value]) == 0) break;
    for (service_value = SERVICE_UNKNOWN; service_value <= SERVICE_FAILED; ++service_value)
        if (strcmp(service, service_names[service_value]) == 0) break;
    if (phase_value > RESTORING || service_value > SERVICE_FAILED) return false;
    record->owner = (pid_t)owner;
    record->phase = (enum phase)phase_value;
    record->original = (enum service)service_value;
    record->wake = wake != 0;
    record->pgid = (pid_t)pgid;
    return record_coherent(record);
}
static bool read_record(struct supervisor *s) {
    char buffer[256];
    int fd = open(s->state_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    ssize_t size = read(fd, buffer, sizeof(buffer) - 1);
    if (size < 0) {
        (void)close(fd);
        return false;
    }
    char extra;
    bool eof = read(fd, &extra, 1) == 0;
    (void)close(fd);
    if (!eof) return false;
    buffer[size] = '\0';
    return parse_record(buffer, &s->record);
}
static bool persist_record(struct supervisor *s) {
    char buffer[160];
    int size, fd;
    bool okay;
    if (!record_coherent(&s->record)) return false;
    size = snprintf(buffer, sizeof(buffer), "2|%ld|%s|%s|%u|%ld\n", (long)s->record.owner,
                    phase_names[s->record.phase], service_names[s->record.original],
                    s->record.wake ? 1U : 0U, (long)s->record.pgid);
    if (size < 0 || size >= (int)sizeof(buffer)) return false;
    if (unlink(s->state_temp_path) != 0 && errno != ENOENT) return false;
    fd = open(s->state_temp_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    okay = write_all(fd, buffer, (size_t)size) && fsync(fd) == 0;
    if (close(fd) != 0) okay = false;
    if (okay) okay = rename(s->state_temp_path, s->state_path) == 0;
    if (okay) okay = sync_parent(s->state_path);
    if (!okay) (void)unlink(s->state_temp_path);
    return okay;
}
static bool transition(struct supervisor *s, enum phase phase, pid_t pgid) {
    s->record.phase = phase;
    s->record.pgid = pgid;
    return persist_record(s);
}
static bool lock_guard(struct supervisor *s) {
    s->guard_fd = open(s->guard_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (s->guard_fd < 0 || flock(s->guard_fd, LOCK_EX | LOCK_NB) != 0) {
        if (s->guard_fd >= 0) (void)close(s->guard_fd);
        s->guard_fd = -1;
        return false;
    }
    return true;
}
static bool create_state(struct supervisor *s) {
    if (!lock_guard(s)) {
        log_message("another panel supervisor is active");
        return false;
    }
    struct stat existing;
    if (lstat(s->state_path, &existing) == 0) {
        log_message("panel ownership state already exists; use explicit recovery if stale");
        return false;
    }
    if (errno != ENOENT) return false;
    s->record = (struct record){
        .owner = getpid(),
        .phase = CLAIMED,
        .original = SERVICE_UNKNOWN,
    };
    return persist_record(s);
}
static bool remove_orphan_temp(struct supervisor *s) {
    if (unlink(s->state_temp_path) == 0) return sync_parent(s->state_temp_path);
    return errno == ENOENT;
}
static bool remove_state(struct supervisor *s) {
    if (unlink(s->state_temp_path) != 0 && errno != ENOENT) return false;
    if (unlink(s->state_path) != 0) return false;
#ifdef QUILL_PANEL_TESTING
    if (getenv("QUILL_PANEL_TEST_STOP_AFTER_STATE_UNLINK") != NULL) (void)raise(SIGSTOP);
#endif
    return sync_parent(s->state_path);
}
static int run_systemctl(struct supervisor *s, const char *verb, char *output, size_t capacity) {
    int pipe_fds[2];
    if (capacity > 0) output[0] = '\0';
    if (pipe(pipe_fds) != 0) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        (void)close(pipe_fds[0]);
        if (setpgid(0, 0) != 0) _exit(127);
        reset_signal_handlers();
        if (dup2(pipe_fds[1], STDOUT_FILENO) < 0) _exit(127);
        (void)close(pipe_fds[1]);
        execlp(s->systemctl, s->systemctl, verb, "xochitl", (char *)NULL);
        _exit(127);
    }
    (void)close(pipe_fds[1]);
    if (pid < 0) {
        (void)close(pipe_fds[0]);
        return -1;
    }
    (void)setpgid(pid, pid);
    size_t used = 0;
    for (;;) {
        char scratch[128];
        ssize_t count = read(pipe_fds[0], scratch, sizeof(scratch));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        if (capacity > 0 && used < capacity - 1) {
            size_t copy = (size_t)count;
            if (copy > capacity - 1 - used) copy = capacity - 1 - used;
            memcpy(output + used, scratch, copy);
            used += copy;
            output[used] = '\0';
        }
    }
    (void)close(pipe_fds[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
static enum service current_service(struct supervisor *s) {
    char output[64];
    if (run_systemctl(s, "is-active", output, sizeof(output)) < 0) return SERVICE_UNKNOWN;
    output[strcspn(output, "\r\n")] = '\0';
    if (strcmp(output, "active") == 0) return SERVICE_ACTIVE;
    if (strcmp(output, "inactive") == 0) return SERVICE_INACTIVE;
    if (strcmp(output, "failed") == 0) return SERVICE_FAILED;
    return SERVICE_UNKNOWN;
}
enum control_write { CONTROL_NONE, CONTROL_COMPLETE, CONTROL_AMBIGUOUS };
static enum control_write write_control(const char *path) {
    static const char tag[] = "quill-panel-supervisor\n";
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return CONTROL_NONE;
    size_t sent = 0;
    while (sent < sizeof(tag) - 1) {
        ssize_t count = write(fd, tag + sent, sizeof(tag) - 1 - sent);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        sent += (size_t)count;
    }
    bool closed = close(fd) == 0;
    if (sent == sizeof(tag) - 1 && closed) return CONTROL_COMPLETE;
    return sent == 0 ? CONTROL_NONE : CONTROL_AMBIGUOUS;
}
static bool clear_vendor_locks(const struct supervisor *s) {
    char path[PATH_MAX];
    const char *const names[] = {"epd.lock", "epframebuffer.lock"};
    for (size_t index = 0; index < 2; ++index) {
        if (snprintf(path, sizeof(path), "%s/%s", s->lock_dir, names[index]) >= (int)sizeof(path))
            return false;
        if (unlink(path) != 0 && errno != ENOENT) return false;
    }
    return true;
}
static bool acquire_display(struct supervisor *s) {
    s->record.original = current_service(s);
    if (s->record.original == SERVICE_UNKNOWN) {
        log_message("xochitl state is unknown; refusing takeover");
        return false;
    }
    if (!transition(s, ACQUIRING, 0)) return false;
    if (access(s->wake_lock, W_OK) == 0) {
        s->record.wake = true;
        if (!persist_record(s)) return false;
        enum control_write wake_result = write_control(s->wake_lock);
        if (wake_result == CONTROL_NONE) {
            s->record.wake = false;
            if (!persist_record(s)) return false;
        } else if (wake_result != CONTROL_COMPLETE)
            return false;
    }
    if (s->record.original == SERVICE_ACTIVE) {
        int stop_status = run_systemctl(s, "stop", NULL, 0);
        enum service observed = current_service(s);
        if (observed != SERVICE_INACTIVE && observed != SERVICE_FAILED) {
            log_message("xochitl did not stop; refusing takeover");
            return false;
        }
        if (stop_status != 0) {
            log_message("xochitl stop command failed after changing state");
            return false;
        }
    }
    if (!clear_vendor_locks(s)) return false;
    if (s->start_delay_ms > 0) nap(s->start_delay_ms);
    if (caught_signal != 0) return false;
    return transition(s, READY, 0);
}
#ifdef __linux__
static bool parse_group_stat(char *line, char *state, pid_t *group) {
    char *fields = strrchr(line, ')');
    long parent, parsed_group;
    if (fields == NULL || sscanf(fields + 1, " %c %ld %ld", state, &parent, &parsed_group) != 3 ||
        parsed_group <= 0 || parsed_group > INT_MAX)
        return false;
    *group = (pid_t)parsed_group;
    return true;
}
#endif
static bool group_live(const struct supervisor *s, pid_t group) {
    if (group <= 0 || (kill(-group, 0) != 0 && errno == ESRCH)) return false;
#ifndef __linux__
    (void)s;
    return true;
#else
    DIR *directory = opendir(s->proc_root);
    if (directory == NULL) return true;
    bool seen = false;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        char path[PATH_MAX], line[512], state;
        pid_t parsed_group;
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9' ||
            snprintf(path, sizeof(path), "%s/%s/stat", s->proc_root, entry->d_name) >=
                (int)sizeof(path))
            continue;
        FILE *file = fopen(path, "r");
        if (file == NULL) {
            if (errno == ENOENT) continue;
            (void)closedir(directory);
            return true;
        }
        size_t size = fread(line, 1, sizeof(line) - 1, file);
        bool complete = feof(file) != 0 && ferror(file) == 0;
        (void)fclose(file);
        line[size] = '\0';
        bool parsed = complete && size > 0 && line[size - 1] == '\n' &&
                      parse_group_stat(line, &state, &parsed_group);
        if (!parsed) {
            (void)closedir(directory);
            return true;
        }
        if (parsed_group != group) continue;
        seen = true;
        if (state != 'Z' && state != 'X' && state != 'x') {
            (void)closedir(directory);
            return true;
        }
    }
    (void)closedir(directory);
    return !seen;
#endif
}
static enum child_reap_result reap_child(struct supervisor *s) {
    if (s->child_reaped) return CHILD_REAPED;
    if (s->child <= 0) return CHILD_REAP_FAILED;
    pid_t result = waitpid(s->child, &s->child_wait_status, 0);
    if (result == s->child) {
        s->child_reaped = true;
        return CHILD_REAPED;
    }
    return result < 0 && errno == EINTR ? CHILD_REAP_INTERRUPTED : CHILD_REAP_FAILED;
}
static void reap_group_children(struct supervisor *s) {
    int status;
    while (s->record.pgid > 0) {
        pid_t child = waitpid(-s->record.pgid, &status, WNOHANG);
        if (child > 0) {
            if (child == s->child) {
                s->child_wait_status = status;
                s->child_reaped = true;
            }
            continue;
        }
        if (child < 0 && errno == EINTR) continue;
        break;
    }
}
static int terminate_group(struct supervisor *s) {
    pid_t group = s->record.pgid;
    if (!group_live(s, group)) return 0;
    if (kill(-group, SIGTERM) != 0 && errno != ESRCH) return 125;
    unsigned int elapsed = 0;
    while (elapsed < s->term_timeout_ms) {
        reap_group_children(s);
        if (!group_live(s, group)) return 0;
        nap(25);
        elapsed += 25;
    }
    log_message("app group ignored SIGTERM; sending SIGKILL");
    if (kill(-group, SIGKILL) != 0 && errno != ESRCH) return 124;
    elapsed = 0;
    while (elapsed < s->term_timeout_ms) {
        reap_group_children(s);
        if (!group_live(s, group)) return 124;
        nap(25);
        elapsed += 25;
    }
    log_message("app process group remains after SIGKILL");
    return 124;
}
static bool make_pipe(int descriptors[2]) {
    if (pipe(descriptors) != 0) return false;
    if (fcntl(descriptors[0], F_SETFD, FD_CLOEXEC) == 0 &&
        fcntl(descriptors[1], F_SETFD, FD_CLOEXEC) == 0)
        return true;
    (void)close(descriptors[0]);
    (void)close(descriptors[1]);
    return false;
}
static bool rollback_start(struct supervisor *s) {
    if (s->child > 0) {
        (void)kill(s->child, SIGKILL);
        unsigned int elapsed = 0;
        bool reaped = false;
        while (elapsed <= s->term_timeout_ms) {
            pid_t result = waitpid(s->child, NULL, WNOHANG);
            if (result == s->child || (result < 0 && errno == ECHILD)) {
                reaped = true;
                break;
            }
            if (result < 0 && errno != EINTR) return false;
            nap(25);
            elapsed += 25;
        }
        if (!reaped) return false;
    }
    s->child = -1;
    return transition(s, READY, 0);
}
static int supervise_app(struct supervisor *s);
static bool spawn_app(struct supervisor *s, char *const app_argv[]) {
    int ready_pipe[2], release_pipe[2];
    char byte;
    if (!transition(s, STARTING, 0)) return false;
    if (!make_pipe(ready_pipe)) {
        (void)transition(s, READY, 0);
        return false;
    }
    if (!make_pipe(release_pipe)) {
        (void)close(ready_pipe[0]);
        (void)close(ready_pipe[1]);
        (void)transition(s, READY, 0);
        return false;
    }
    s->child = fork();
    if (s->child == 0) {
        (void)close(ready_pipe[0]);
        (void)close(release_pipe[1]);
        if (setsid() < 0) _exit(125);
        reset_signal_handlers();
#ifdef QUILL_PANEL_TESTING
        if (getenv("QUILL_PANEL_TEST_STOP_BEFORE_READY") != NULL) (void)raise(SIGSTOP);
#endif
        if (write(ready_pipe[1], "R", 1) != 1) _exit(125);
#ifdef QUILL_PANEL_TESTING
        if (getenv("QUILL_PANEL_TEST_EXIT_AFTER_READY") != NULL) _exit(125);
#endif
        if (read(release_pipe[0], &byte, 1) != 1) _exit(125);
        (void)close(ready_pipe[1]);
        (void)close(release_pipe[0]);
        char owner[32];
        (void)snprintf(owner, sizeof(owner), "%ld", (long)s->record.owner);
        (void)setenv("QUILL_PANEL_ACTIVE", "1", 1);
        (void)setenv("QUILL_PANEL_SUPERVISOR_PID", owner, 1);
        (void)setenv("QUILL_PANEL_LOCK_DIR", s->lock_dir, 1);
        execvp(app_argv[0], app_argv);
        _exit(127);
    }
    (void)close(ready_pipe[1]);
    (void)close(release_pipe[0]);
    if (s->child < 0) {
        (void)close(ready_pipe[0]);
        (void)close(release_pipe[1]);
        (void)transition(s, READY, 0);
        return false;
    }
    struct pollfd ready_event = {.fd = ready_pipe[0], .events = POLLIN};
    int poll_status;
    do poll_status = poll(&ready_event, 1, (int)s->term_timeout_ms);
    while (poll_status < 0 && errno == EINTR && caught_signal == 0);
    ssize_t ready = poll_status > 0 ? read(ready_pipe[0], &byte, 1) : -1;
    (void)close(ready_pipe[0]);
    if (ready != 1 || byte != 'R' || caught_signal != 0) {
        (void)close(release_pipe[1]);
        (void)rollback_start(s);
        return false;
    }
    if (!transition(s, RUNNING, s->child)) {
        (void)close(release_pipe[1]);
        (void)rollback_start(s);
        return false;
    }
    if (caught_signal != 0) {
        (void)close(release_pipe[1]);
        (void)rollback_start(s);
        return false;
    }
    bool released = write(release_pipe[1], "G", 1) == 1;
    (void)close(release_pipe[1]);
    if (!released) (void)supervise_app(s);
    return released;
}
static int supervise_app(struct supervisor *s) {
    int cleanup_status = 0;
    while (!s->child_reaped && caught_signal == 0) {
        if (reap_child(s) == CHILD_REAP_FAILED) return 1;
    }
    reap_group_children(s);
    if (caught_signal != 0 || group_live(s, s->record.pgid)) cleanup_status = terminate_group(s);
    while (!s->child_reaped) {
        if (reap_child(s) == CHILD_REAP_FAILED) break;
    }
    reap_group_children(s);
    if (group_live(s, s->record.pgid)) return cleanup_status != 0 ? cleanup_status : 1;
    int app_status = 1;
    if (s->child_reaped && WIFEXITED(s->child_wait_status))
        app_status = WEXITSTATUS(s->child_wait_status);
    else if (s->child_reaped && WIFSIGNALED(s->child_wait_status))
        app_status = 128 + WTERMSIG(s->child_wait_status);
    if (!transition(s, READY, 0) && app_status == 0) app_status = 1;
    if (caught_signal != 0) return 128 + caught_signal;
    if (cleanup_status != 0 && app_status == 0) return cleanup_status;
    return app_status;
}
static bool restore_display(struct supervisor *s) {
    if (s->record.phase == CLAIMED && s->record.original == SERVICE_UNKNOWN) return remove_state(s);
    if (s->record.pgid != 0 && group_live(s, s->record.pgid)) {
        log_message("refusing to restore while the recorded app group is live");
        return false;
    }
    enum phase replay_phase = s->record.phase;
    s->record.owner = getpid();
    if (!transition(s, RESTORING, 0)) return false;
    enum service observed = current_service(s);
    if (s->record.original == SERVICE_ACTIVE) {
        if (replay_phase == ACQUIRING || replay_phase == RESTORING || observed != SERVICE_ACTIVE) {
            if (!clear_vendor_locks(s)) return false;
            (void)run_systemctl(s, "reset-failed", NULL, 0);
            (void)run_systemctl(s, "start", NULL, 0);
            observed = current_service(s);
        }
    } else if (observed == s->record.original) {
        if (!clear_vendor_locks(s)) return false;
    }
    if (observed != s->record.original) {
        log_message("xochitl did not return to its original state");
        return false;
    }
    if (s->record.wake) {
        if (write_control(s->wake_unlock) != CONTROL_COMPLETE) {
            log_message("failed to release the wakelock");
            return false;
        }
        s->record.wake = false;
        if (!persist_record(s)) return false;
    }
    return remove_state(s);
}
static int takeover(struct supervisor *s, char *const app_argv[]) {
    int result = 1;
#ifdef __linux__
    if (prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0) != 0) {
        log_message("cannot become the app process subreaper");
        return 1;
    }
#endif
    if (!create_state(s)) return 1;
    if (caught_signal == 0 && acquire_display(s) && caught_signal == 0) {
        if (!spawn_app(s, app_argv))
            result = caught_signal != 0 ? 128 + caught_signal : 125;
        else
            result = supervise_app(s);
    } else if (caught_signal != 0) {
        result = 128 + caught_signal;
    }
    bool restored = restore_display(s);
    if (caught_signal != 0) result = 128 + caught_signal;
    if (!restored && result == 0) result = 1;
    return result;
}
static int recover(struct supervisor *s) {
    if (!lock_guard(s)) {
        log_message("another panel supervisor or recovery is active");
        return 1;
    }
    if (!remove_orphan_temp(s)) {
        log_message("temporary panel ownership state could not be removed");
        return 1;
    }
    struct stat state_info;
    if (lstat(s->state_path, &state_info) != 0) {
        if (errno == ENOENT) return 0;
        log_message("panel ownership state could not be inspected");
        return 1;
    }
    if (S_ISDIR(state_info.st_mode)) {
        if (rmdir(s->state_path) == 0 && sync_parent(s->state_path)) return 0;
        log_message("legacy panel ownership directory is not empty or could not be removed");
        return 1;
    }
    if (!S_ISREG(state_info.st_mode) || !read_record(s)) {
        log_message("panel ownership state is missing or corrupt");
        return 1;
    }
    if (s->record.phase == STARTING) {
        log_message("panel ownership stopped during an ambiguous app launch");
        return 1;
    }
    if (s->record.phase == RUNNING) {
        if (group_live(s, s->record.pgid)) {
            log_message("recorded app group is still live");
            return 1;
        }
        s->record.phase = READY;
        s->record.pgid = 0;
    }
    if (s->record.phase == CLAIMED) return remove_state(s) ? 0 : 1;
    return restore_display(s) ? 0 : 1;
}
int main(int argc, char **argv) {
    struct supervisor supervisor;
    static char *default_app[] = {"/home/root/quill/scribble", NULL};
    enum mode mode;
    if (!configure(&supervisor) || !install_signal_handlers()) return 1;
    if (argc >= 2 && strcmp(argv[1], "takeover") == 0)
        mode = MODE_TAKEOVER;
    else if (argc == 2 && strcmp(argv[1], "recover") == 0)
        mode = MODE_RECOVER;
    else {
        fprintf(stderr, "usage: panel-supervisor takeover [app [args...]]\n"
                        "       panel-supervisor recover\n");
        return 64;
    }
    int result = mode == MODE_RECOVER ? recover(&supervisor)
                                      : takeover(&supervisor, argc == 2 ? default_app : &argv[2]);
    return caught_signal != 0 ? 128 + caught_signal : result;
}
