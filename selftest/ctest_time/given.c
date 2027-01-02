#define _GNU_SOURCE
#include "given.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { TEXT_CAP = 1024, PATH_CAP = 64 };
enum { BUSY_CAP = 64, ENDED_CAP = 256, STAT_KEPT = 13, TICK_MS = 10 };
enum { LAST_MS = 200000 }; /* of one test; the limits of ctest end every test before it, unless a limit is gone */

/* Shared by the runner and every process of its tests. */
struct machine {
    atomic_llong clock;   /* ms */
    atomic_llong begun;   /* the clock when the test set its scene */
    atomic_llong ran;     /* ms that the busy processes have shared */
    atomic_llong work;    /* ms of the processor after which the test ends; 0 = it does not */
    atomic_llong nap;     /* ms of the clock after which it ends; 0 = it does not */
    atomic_int test;      /* the process of the test */
    atomic_int running;   /* the scene is set */
    atomic_int outside;
    atomic_int busy_claimed; /* places taken in busy; busy_count of them are written */
    atomic_int busy_count;
    atomic_int ended_count;
    atomic_int reaped;
    atomic_int reaped_wanted;
    atomic_int busy[BUSY_CAP];
    atomic_int ended[ENDED_CAP];
    atomic_llong ended_ms[ENDED_CAP];
};

static struct machine *g_machine;
static pid_t g_runner;
static int g_seen; /* the test whose scene the runner has seen */

static void say_clock(void) {
    if (getpid() == g_runner) {
        (void)fprintf(stderr, "given: the clock ended at %lld ms\n", atomic_load(&g_machine->clock));
    }
}

/* The three functions of libc that ctest gets from here. Their C names differ, so no header of libc says anything about them. */
int given_clock_gettime(clockid_t clock, struct timespec *now) __asm__("clock_gettime");
pid_t given_wait4(pid_t pid, int *status, int options, struct rusage *usage) __asm__("wait4");
ssize_t given_read(int fd, void *to, size_t cap) __asm__("read");

static int64_t elapsed(void) {
    return atomic_load(&g_machine->clock) - atomic_load(&g_machine->begun);
}

static int64_t share(void) {
    int sharers = atomic_load(&g_machine->busy_count) + atomic_load(&g_machine->outside);
    return sharers == 0 ? 0 : atomic_load(&g_machine->ran) / sharers;
}

static int work_done(void) {
    int64_t work = atomic_load(&g_machine->work), nap = atomic_load(&g_machine->nap);
    return (work != 0 && share() >= work) || (nap != 0 && elapsed() >= nap);
}

/* Ends the scenario, so that a limit that is gone is red and not a run without end. */
static _Noreturn void no_limit(void) {
    (void)fprintf(stderr, "given: no limit of ctest ended the test\n");
    for (int i = 0; i < BUSY_CAP; i++) {
        int pid = atomic_load(&g_machine->busy[i]);
        if (pid > 0) {
            (void)kill(pid, SIGKILL);
        }
    }
    (void)kill(atomic_load(&g_machine->test), SIGKILL);
    _exit(9);
}

/* The first read that sees a new scene does not move the clock: it can be the one that ctest takes as the start of the test. */
static int clock_runs(void) {
    int test = atomic_load(&g_machine->test);
    if (!atomic_load(&g_machine->running)) {
        return 0;
    }
    if (test != g_seen) {
        g_seen = test;
        return 0;
    }
    return atomic_load(&g_machine->reaped) >= atomic_load(&g_machine->reaped_wanted) &&
           kill(test, 0) == 0 && !work_done();
}

int given_clock_gettime(clockid_t clock, struct timespec *now) {
    int64_t ms;
    if (clock != CLOCK_MONOTONIC) {
        return (int)syscall(SYS_clock_gettime, clock, now);
    }
    if (g_machine == NULL) {
        void *page = mmap(NULL, sizeof *g_machine, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (page == MAP_FAILED || atexit(say_clock) != 0) {
            return -1;
        }
        g_machine = page;
        g_runner = getpid();
    }
    if (clock_runs()) {
        atomic_fetch_add(&g_machine->ran, given_step_ms);
        atomic_fetch_add(&g_machine->clock, given_step_ms);
    }
    ms = atomic_load(&g_machine->clock);
    if (elapsed() > LAST_MS) {
        no_limit();
    }
    now->tv_sec = (time_t)(ms / 1000);
    now->tv_nsec = (long)(ms % 1000) * 1000000;
    return 0;
}

static int is_busy(long pid) {
    int count = g_machine == NULL ? 0 : atomic_load(&g_machine->busy_claimed);
    for (int i = 0; i < count; i++) {
        if (atomic_load(&g_machine->busy[i]) == (int)pid) {
            return 1;
        }
    }
    return 0;
}

/* The fields 14 to 17 of a stat text (user and system time, and those of the reaped children, in ticks) become given ones. */
static ssize_t given_stat(char *text, size_t cap, int64_t cpu_ms) {
    char *at = strrchr(text, ')');
    size_t used;
    for (int field = 2; at != NULL && field <= STAT_KEPT; field++) {
        at = strchr(at + 1, ' ');
    }
    if (at == NULL) {
        return -1;
    }
    used = (size_t)(at - text);
    (void)snprintf(at, cap - used, " %lld %lld 0 0", (long long)(cpu_ms / TICK_MS / 2), (long long)(cpu_ms / TICK_MS - cpu_ms / TICK_MS / 2));
    return (ssize_t)strlen(text);
}

static ssize_t given_text(const char *path, char *text, size_t cap) {
    long pid = strtol(path + strlen("/proc/"), NULL, 10);
    int busy = is_busy(pid);
    int64_t cpu = busy ? share() : 0;
    if (strstr(path, "/schedstat") == NULL) {
        return given_stat(text, cap, cpu);
    }
    (void)snprintf(text, cap, "%lld %lld 1\n", (long long)cpu * 1000000, busy ? (long long)(elapsed() - cpu) * 1000000 : 0LL);
    return (ssize_t)strlen(text);
}

/* 1 when fd is a stat or schedstat file of /proc; its path is then in path. */
static int of_proc(int fd, char *path, size_t cap) {
    char link[PATH_CAP];
    ssize_t n;
    (void)snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    n = readlink(link, path, cap - 1);
    if (n < 0) {
        return 0;
    }
    path[n] = '\0';
    return strncmp(path, "/proc/", strlen("/proc/")) == 0 && strstr(path, "stat") != NULL;
}

ssize_t given_read(int fd, void *to, size_t cap) {
    static char text[TEXT_CAP];
    static char path[PATH_CAP];
    ssize_t n = (ssize_t)syscall(SYS_read, fd, to, cap);
    int error = errno;
    if (n > 0 && (size_t)n < sizeof text && of_proc(fd, path, sizeof path)) {
        memcpy(text, to, (size_t)n);
        text[n] = '\0';
        n = given_text(path, text, sizeof text);
        if (n < 0 || (size_t)n > cap) {
            abort();
        }
        memcpy(to, text, (size_t)n);
    }
    errno = error;
    return n;
}

static struct timeval given_time(int64_t ms) {
    return (struct timeval){.tv_sec = (time_t)(ms / 1000), .tv_usec = (suseconds_t)(ms % 1000) * 1000};
}

pid_t given_wait4(pid_t pid, int *status, int options, struct rusage *usage) {
    pid_t ended = (pid_t)syscall(SYS_wait4, pid, status, options, usage);
    memset(usage, 0, sizeof *usage);
    for (int i = 0; ended > 0 && i < ENDED_CAP; i++) {
        if (atomic_load(&g_machine->ended[i]) == (int)ended) {
            int64_t ms = atomic_load(&g_machine->ended_ms[i]);
            usage->ru_utime = given_time(ms - ms / 4);
            usage->ru_stime = given_time(ms / 4);
            atomic_store(&g_machine->ended[i], 0);
            atomic_fetch_add(&g_machine->clock, ms);
            atomic_fetch_add(&g_machine->reaped, 1);
        }
    }
    return ended;
}

void given_scene(int outside) {
    atomic_store(&g_machine->running, 0);
    for (int i = 0; i < BUSY_CAP; i++) {
        atomic_store(&g_machine->busy[i], 0);
    }
    for (int i = 0; i < ENDED_CAP; i++) {
        atomic_store(&g_machine->ended[i], 0);
    }
    atomic_store(&g_machine->begun, atomic_load(&g_machine->clock));
    atomic_store(&g_machine->ran, 0);
    atomic_store(&g_machine->work, 0);
    atomic_store(&g_machine->nap, 0);
    atomic_store(&g_machine->test, (int)getpid());
    atomic_store(&g_machine->outside, outside);
    atomic_store(&g_machine->busy_claimed, 0);
    atomic_store(&g_machine->busy_count, 0);
    atomic_store(&g_machine->ended_count, 0);
    atomic_store(&g_machine->reaped, 0);
    atomic_store(&g_machine->reaped_wanted, 0);
}

static int place(atomic_int *taken, int cap) {
    int at = atomic_fetch_add(taken, 1);
    if (at >= cap) {
        abort();
    }
    return at;
}

void given_busy(void) {
    atomic_store(&g_machine->busy[place(&g_machine->busy_claimed, BUSY_CAP)], (int)getpid());
    atomic_fetch_add(&g_machine->busy_count, 1);
}

_Noreturn void given_ended(int64_t cpu_ms) {
    int at = place(&g_machine->ended_count, ENDED_CAP);
    atomic_store(&g_machine->ended_ms[at], cpu_ms);
    atomic_store(&g_machine->ended[at], (int)getpid());
    _exit(0);
}

void given_run(int busy, int ended) {
    atomic_store(&g_machine->reaped_wanted, ended);
    while (atomic_load(&g_machine->busy_count) < busy) {
        (void)poll(NULL, 0, 1);
    }
    atomic_store(&g_machine->running, 1);
}

_Noreturn void given_stay(void) {
    for (;;) {
        (void)pause();
    }
}

static void until_done(void) {
    while (!work_done()) {
        (void)poll(NULL, 0, 1);
    }
}

void given_work(int outside, int64_t ms) {
    given_scene(outside);
    atomic_store(&g_machine->work, ms);
    given_busy();
    given_run(1, 0);
    until_done();
}

void given_nap(int64_t ms, int ended) {
    atomic_store(&g_machine->nap, ms);
    given_run(0, ended);
    until_done();
}
