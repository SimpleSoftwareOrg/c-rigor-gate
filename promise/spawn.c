/* Spawns CBMC directly (no shell, no PATH search) with wall-clock, CPU, memory and output bounds. */
#define _GNU_SOURCE
#include "spawn.h"
#include "cost.h"
#include "limits.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char g_spawn_error[PROMISE_REASON_MAX];
static char g_spawn_discard[4096];
static char g_spawn_err_discard[1024];
static const char *spawn_fail_message(const char *format, unsigned long value) {
    (void)snprintf(g_spawn_error, sizeof g_spawn_error, format, value);
    return g_spawn_error;
}

static uint64_t now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0U;
    }
    return (uint64_t)ts.tv_sec * 1000U + (uint64_t)ts.tv_nsec / 1000000U;
}

static void close_fd(int *fd) {
    if (*fd >= 0) {
        (void)close(*fd);
        *fd = -1;
    }
}

static void set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

static _Noreturn void child_exec(const char *program, char *const argv[], char *const envp[], int out_write,
                                  int err_write, int sync_read) {
    int null_fd = open("/dev/null", O_RDONLY);
    bool ready = setpgid(0, 0) == 0 && prctl(PR_SET_PDEATHSIG, (unsigned long)SIGKILL, 0UL, 0UL, 0UL) == 0;
    struct rlimit cpu_limit = {PROMISE_TIME_LIMIT_S, PROMISE_TIME_LIMIT_S};
    struct rlimit mem_limit = {PROMISE_MEMORY_LIMIT_BYTES, PROMISE_MEMORY_LIMIT_BYTES};
    ready = ready && setrlimit(RLIMIT_CPU, &cpu_limit) == 0;
    ready = ready && setrlimit(RLIMIT_AS, &mem_limit) == 0;
    if (sync_read >= 0) {
        char signal;
        ssize_t got;
        do {
            got = read(sync_read, &signal, 1U);
        } while (got < 0 && errno == EINTR);
        (void)close(sync_read);
    }
    ready = ready && null_fd >= 0 && dup2(null_fd, STDIN_FILENO) >= 0;
    ready = ready && dup2(out_write, STDOUT_FILENO) >= 0;
    ready = ready && dup2(err_write, STDERR_FILENO) >= 0;
    for (int fd = STDERR_FILENO + 1; ready && fd < 1024; fd++) {
        (void)close(fd);
    }
    if (ready) {
        (void)execve(program, argv, envp);
    }
    _exit(127);
}

static bool grow_stdout(char **buf, size_t *cap, size_t limit, const char **error) {
    size_t next = *cap == 0U ? 65536U : *cap * 2U;
    if (next > limit) {
        next = limit;
    }
    if (next <= *cap) {
        return true;
    }
    if (next > SIZE_MAX - 1U) {
        *error = "cannot allocate prover output buffer";
        return false;
    }
    char *grown = realloc(*buf, next + 1U);
    if (grown == NULL) {
        *error = "cannot allocate prover output buffer";
        return false;
    }
    *buf = grown;
    *cap = next;
    return true;
}

static void drain_stdout(int *fd, char **buf, size_t *cap, size_t limit, size_t *len, bool *overflow,
                         bool *nomem, const char **error) {
    for (;;) {
        if (*len >= limit) {
            ssize_t got = read(*fd, g_spawn_discard, sizeof g_spawn_discard);
            if (got > 0) {
                *overflow = true;
                *error = spawn_fail_message("prover output exceeds the limit of %lu bytes", (unsigned long)limit);
                return;
            }
            if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                close_fd(fd);
            }
            return;
        }
        if (*len >= *cap) {
            if (!grow_stdout(buf, cap, limit, error)) {
                *nomem = true;
                return;
            }
        }
        size_t room = *cap - *len;
        if (room > limit - *len) {
            room = limit - *len;
        }
        ssize_t got = read(*fd, *buf + *len, room);
        if (got > 0) {
            *len += (size_t)got;
            continue;
        }
        if (got == 0) {
            close_fd(fd);
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            close_fd(fd);
        }
        return;
    }
}

static void drain_stderr(int *fd, char *buf, size_t cap, size_t *len) {
    for (;;) {
        if (*len < cap) {
            ssize_t got = read(*fd, buf + *len, cap - *len);
            if (got > 0) {
                *len += (size_t)got;
                continue;
            }
            if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                close_fd(fd);
            }
            return;
        }
        ssize_t got = read(*fd, g_spawn_err_discard, sizeof g_spawn_err_discard);
        if (got > 0) {
            continue;
        }
        if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close_fd(fd);
        }
        return;
    }
}

/* The kernel ends a process at its processor time limit with SIGXCPU or SIGKILL. SIGKILL alone may come from anybody. */
static bool used_all_time(const spawn_outcome_t *outcome, const struct rusage *usage) {
    if (!outcome->signaled) {
        return false;
    }
    long seconds = (long)usage->ru_utime.tv_sec + (long)usage->ru_stime.tv_sec;
    return outcome->term_signal == SIGXCPU ||
           (outcome->term_signal == SIGKILL && seconds + 1L >= (long)PROMISE_TIME_LIMIT_S);
}

static spawn_cause_t cause_of(const spawn_outcome_t *outcome, const struct rusage *usage) {
    if (outcome->output_overflow) {
        return SPAWN_LIMIT_OUTPUT;
    }
    if (used_all_time(outcome, usage)) {
        return SPAWN_LIMIT_TIME;
    }
    return outcome->finished && !outcome->signaled && outcome->error == NULL ? SPAWN_ENDED : SPAWN_BROKEN;
}

static void reap_child(pid_t pid, struct rusage *usage, spawn_outcome_t *outcome) {
    int status = 0;
    while (wait4(pid, &status, 0, usage) < 0) {
        if (errno != EINTR) {
            outcome->error = "wait4 failed";
            return;
        }
    }
    outcome->finished = true;
    if (WIFSIGNALED(status)) {
        outcome->signaled = true;
        outcome->term_signal = WTERMSIG(status);
        return;
    }
    if (WIFEXITED(status)) {
        outcome->exit_code = WEXITSTATUS(status);
    } else {
        outcome->error = "unexpected child status";
    }
}

static bool pump_pipes(pid_t pid, int *out_fd, int *err_fd, char **out_buf, size_t *out_cap, size_t out_limit,
                       char *err_buf, size_t err_cap, spawn_outcome_t *outcome) {
    uint64_t deadline = now_ms() + (uint64_t)PROMISE_HANG_LIMIT_S * 1000U;
    while (*out_fd >= 0 || *err_fd >= 0) {
        uint64_t current = now_ms();
        if (current >= deadline) {
            outcome->timed_out = true;
            outcome->error = spawn_fail_message("prover did not end within %lu s",
                                                (unsigned long)PROMISE_HANG_LIMIT_S);
            (void)kill(-pid, SIGKILL);
            break;
        }
        int wait_ms = (int)(deadline - current);
        struct pollfd fds[2];
        fds[0].fd = *out_fd;
        fds[0].events = POLLIN;
        fds[0].revents = 0;
        fds[1].fd = *err_fd;
        fds[1].events = POLLIN;
        fds[1].revents = 0;
        int ready = poll(fds, 2, wait_ms);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            outcome->error = "poll failed";
            (void)kill(-pid, SIGKILL);
            break;
        }
        if (ready == 0) {
            outcome->timed_out = true;
            outcome->error = spawn_fail_message("prover did not end within %lu s",
                                                (unsigned long)PROMISE_HANG_LIMIT_S);
            (void)kill(-pid, SIGKILL);
            break;
        }
        if (*out_fd >= 0 && (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            bool nomem = false;
            const char *read_error = NULL;
            drain_stdout(out_fd, out_buf, out_cap, out_limit, &outcome->out_len, &outcome->output_overflow,
                         &nomem, &read_error);
            if (nomem || outcome->output_overflow) {
                outcome->error = nomem ? (read_error != NULL ? read_error : "cannot allocate prover output buffer")
                                       : (read_error != NULL ? read_error : "prover output limit reached");
                (void)kill(-pid, SIGKILL);
                break;
            }
        }
        if (*err_fd >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            drain_stderr(err_fd, err_buf, err_cap, &outcome->err_len);
        }
    }
    return !outcome->timed_out && !outcome->output_overflow && outcome->error == NULL;
}

static void release_child(int sync_write) {
    if (sync_write < 0) {
        return;
    }
    struct sigaction ignore;
    struct sigaction saved;
    memset(&ignore, 0, sizeof ignore);
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    bool changed = sigaction(SIGPIPE, &ignore, &saved) == 0;
    char signal = 1;
    ssize_t sent;
    do {
        sent = write(sync_write, &signal, 1U);
    } while (sent < 0 && errno == EINTR);
    if (changed) {
        (void)sigaction(SIGPIPE, &saved, NULL);
    }
    if (sent != 1) {
        promise_cost_fail();
    }
    (void)close(sync_write);
}

bool spawn_run(const char *program, char *const argv[], char *const envp[], char **out_buf, size_t *out_cap,
               size_t out_limit, char *err_buf, size_t err_cap, bool account_cost, spawn_outcome_t *outcome) {
    memset(outcome, 0, sizeof *outcome);
    outcome->cause = SPAWN_BROKEN;
    if (out_buf == NULL || out_cap == NULL || out_limit == 0U) {
        outcome->error = "invalid prover output buffer";
        return false;
    }
    if (*out_buf == NULL || *out_cap == 0U) {
        if (!grow_stdout(out_buf, out_cap, out_limit, &outcome->error)) {
            return false;
        }
    }
    if (*out_cap > out_limit) {
        *out_cap = out_limit;
    }
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    int sync_pipe[2] = {-1, -1};
    bool counting = account_cost && promise_cost_enabled();
    if (pipe2(out_pipe, O_CLOEXEC) != 0) {
        outcome->error = "cannot create stdout pipe";
        return false;
    }
    if (pipe2(err_pipe, O_CLOEXEC) != 0) {
        close_fd(&out_pipe[0]);
        close_fd(&out_pipe[1]);
        outcome->error = "cannot create stderr pipe";
        return false;
    }
    if (counting && pipe2(sync_pipe, O_CLOEXEC) != 0) {
        counting = false;
        promise_cost_fail();
    }
    pid_t pid = fork();
    if (pid < 0) {
        close_fd(&out_pipe[0]);
        close_fd(&out_pipe[1]);
        close_fd(&err_pipe[0]);
        close_fd(&err_pipe[1]);
        close_fd(&sync_pipe[0]);
        close_fd(&sync_pipe[1]);
        outcome->error = "fork failed";
        return false;
    }
    if (pid == 0) {
        close_fd(&sync_pipe[1]);
        child_exec(program, argv, envp, out_pipe[1], err_pipe[1], sync_pipe[0]);
    }
    close_fd(&out_pipe[1]);
    close_fd(&err_pipe[1]);
    close_fd(&sync_pipe[0]);
    int cost_fd = counting ? promise_cost_open(pid) : -1;
    release_child(sync_pipe[1]);
    set_nonblock(out_pipe[0]);
    set_nonblock(err_pipe[0]);
    (void)pump_pipes(pid, &out_pipe[0], &err_pipe[0], out_buf, out_cap, out_limit, err_buf, err_cap, outcome);
    close_fd(&out_pipe[0]);
    close_fd(&err_pipe[0]);
    struct rusage usage;
    memset(&usage, 0, sizeof usage);
    reap_child(pid, &usage, outcome);
    outcome->cause = cause_of(outcome, &usage);
    if (counting) {
        promise_cost_read(cost_fd);
        close_fd(&cost_fd);
    }
    if (*out_buf != NULL && outcome->out_len <= *out_cap) {
        (*out_buf)[outcome->out_len] = '\0';
    }
    return outcome->finished && !outcome->timed_out && !outcome->output_overflow && outcome->error == NULL;
}
