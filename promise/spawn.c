/* Spawns CBMC directly (no shell, no PATH search) with wall-clock, CPU, memory and output bounds. */
#define _GNU_SOURCE
#include "spawn.h"
#include "cost.h"
#include "limits.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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

static void drain_stdout(int *fd, char *buf, size_t cap, size_t *len, bool *overflow) {
    char discard[4096];
    for (;;) {
        if (*len >= cap) {
            ssize_t got = read(*fd, discard, sizeof discard);
            if (got > 0) {
                *overflow = true;
                return;
            }
            if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                close_fd(fd);
            }
            return;
        }
        ssize_t got = read(*fd, buf + *len, cap - *len);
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
    char discard[1024];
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
        ssize_t got = read(*fd, discard, sizeof discard);
        if (got > 0) {
            continue;
        }
        if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close_fd(fd);
        }
        return;
    }
}

static void reap_child(pid_t pid, spawn_outcome_t *outcome) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            outcome->error = "waitpid failed";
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

static void pump_pipes(pid_t pid, int *out_fd, int *err_fd, char *out_buf, size_t out_cap, char *err_buf, size_t err_cap,
                       spawn_outcome_t *outcome) {
    uint64_t deadline = now_ms() + (uint64_t)PROMISE_TIME_LIMIT_S * 1000U;
    while (*out_fd >= 0 || *err_fd >= 0) {
        uint64_t current = now_ms();
        if (current >= deadline) {
            outcome->timed_out = true;
            outcome->error = "time limit reached";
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
            outcome->error = "time limit reached";
            (void)kill(-pid, SIGKILL);
            break;
        }
        if (*out_fd >= 0 && (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            drain_stdout(out_fd, out_buf, out_cap, &outcome->out_len, &outcome->output_overflow);
            if (outcome->output_overflow) {
                outcome->error = "output limit reached";
                (void)kill(-pid, SIGKILL);
                break;
            }
        }
        if (*err_fd >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            drain_stderr(err_fd, err_buf, err_cap, &outcome->err_len);
        }
    }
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

bool spawn_run(const char *program, char *const argv[], char *const envp[], char *out_buf, size_t out_cap, char *err_buf,
               size_t err_cap, bool account_cost, spawn_outcome_t *outcome) {
    memset(outcome, 0, sizeof *outcome);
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
    pump_pipes(pid, &out_pipe[0], &err_pipe[0], out_buf, out_cap, err_buf, err_cap, outcome);
    close_fd(&out_pipe[0]);
    close_fd(&err_pipe[0]);
    reap_child(pid, outcome);
    if (counting) {
        promise_cost_read(cost_fd);
        close_fd(&cost_fd);
    }
    return outcome->finished && !outcome->timed_out && !outcome->output_overflow && outcome->error == NULL;
}
