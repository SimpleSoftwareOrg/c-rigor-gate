/* ctest/waits.h read against the kernel's own files and times() on real processes (selftest/ctest.sh). First, two processes share one
 * processor until each has used some of it and has waited for it; one is then reaped by its parent, the other is in a session of its own and
 * has a second thread that blocks, and a third process blocks all the while. Once all of them block no number changes any more, and both
 * must say the same. Then two more processes run without end, one that left the session and one that stays in it: each must be counted
 * while it runs, and ended. A process that ends before its time turns this program red by its state, not by a clock.
 * Nothing is compared with a bound that the load of the machine could pass: more load only makes this slower. Run it on one processor. */
#define _GNU_SOURCE
#include "ctest/waits.h"

#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/times.h>
#include <sys/wait.h>
#include <unistd.h>

enum { BLOCKED, PARENT, APART, RUNNING, INSIDE, ALL, LIVE = RUNNING };
enum { SPINNERS = 2, TEXT_CAP = 512, PATH_CAP = 64, NS_PER_MS = 1000000 };
/* The least that each spinner uses (ticks) and waits (ms), and the ticks after which one that never waited gives up. */
enum { USED_TICKS = 10, WAITED_MS = 10, LOST_TICKS = 6000 };
/* The ticks that a process may still use once it was sent SIGKILL. */
enum { GONE_TICKS = 100, STACK_CAP = 1 << 16 };

struct times_of {
    long long own;    /* ticks */
    long long reaped; /* ticks, of the children it reaped */
};

static atomic_int *g_satisfied;
static char g_text[TEXT_CAP];
static volatile unsigned long g_spin;
static _Alignas(16) char g_stack[STACK_CAP];

static _Noreturn void give_up(const char *what) {
    (void)fprintf(stderr, "kernel: %s\n", what);
    exit(1);
}

static void read_file(pid_t pid, const char *name) {
    char path[PATH_CAP];
    size_t n;
    FILE *file;
    (void)snprintf(path, sizeof path, "/proc/%ld/%s", (long)pid, name);
    file = fopen(path, "re");
    if (file == NULL) {
        give_up("no file of the process");
    }
    n = fread(g_text, 1, sizeof g_text - 1, file);
    (void)fclose(file);
    g_text[n] = '\0';
}

static long long waited_ms_of(pid_t pid) {
    long long ran = 0, waited = 0;
    read_file(pid, "schedstat");
    if (sscanf(g_text, "%lld %lld", &ran, &waited) != 2) {
        give_up("no schedstat");
    }
    return waited / NS_PER_MS;
}

/* The state of the process; its times go to *out. */
static char stat_of(pid_t pid, struct times_of *out) {
    char state = '?';
    long long user = 0, kernel = 0, reaped_user = 0, reaped_kernel = 0;
    const char *name_end;
    read_file(pid, "stat");
    name_end = strrchr(g_text, ')');
    if (name_end == NULL ||
        sscanf(name_end, ") %c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lld %lld %lld %lld", &state, &user, &kernel, &reaped_user, &reaped_kernel) != 5) {
        give_up("no stat");
    }
    out->own = user + kernel;
    out->reaped = reaped_user + reaped_kernel;
    return state;
}

/* stat_of for a process that must still be there. */
static char live_stat_of(pid_t pid, struct times_of *out) {
    char state = stat_of(pid, out);
    if (state == 'Z' || state == 'X') {
        give_up("a process ended early");
    }
    return state;
}

static void until_blocked(pid_t pid) {
    struct times_of unused;
    while (live_stat_of(pid, &unused) != 'S') {
        (void)usleep(1);
    }
}

static long long used_ticks(void) {
    struct tms now;
    if (times(&now) == (clock_t)-1) {
        give_up("times");
    }
    return (long long)now.tms_utime + (long long)now.tms_stime;
}

/* Uses the processor until both spinners have used and waited enough. */
static void spin(long long waited_ms) {
    int satisfied = 0;
    while (atomic_load(g_satisfied) < SPINNERS) {
        long long used = used_ticks();
        if (!satisfied && used >= USED_TICKS && waited_ms_of(getpid()) >= waited_ms) {
            satisfied = 1;
            (void)atomic_fetch_add(g_satisfied, 1);
        }
        if (used >= LOST_TICKS) {
            give_up("two processes on one processor, and one never waited");
        }
    }
}

static _Noreturn void block(void) {
    for (;;) {
        (void)pause();
    }
}

/* fork; the child ends with its parent, so nothing is left when a process gives up. */
static pid_t fork_bound(void) {
    pid_t pid = fork();
    if (pid < 0 || (pid == 0 && prctl(PR_SET_PDEATHSIG, (unsigned long)SIGKILL, 0L, 0L, 0L) != 0)) {
        give_up("fork");
    }
    return pid;
}

static pid_t start(void (*body)(void)) {
    pid_t pid = fork_bound();
    if (pid == 0) {
        body();
        block();
    }
    return pid;
}

static void reaps_a_spinner(void) {
    int status = 0;
    pid_t spinner = fork_bound();
    if (spinner == 0) {
        spin(WAITED_MS);
        _exit(0);
    }
    if (waitpid(spinner, &status, 0) != spinner || status != 0) {
        give_up("the spinner did not end well");
    }
}

static int thread_blocks(void *unused) {
    (void)unused;
    block();
}

/* The second thread is the last one that the kernel lists, and it waited less than the first. It needs no library of threads: it only blocks. */
static void spins_apart(void) {
    int thread;
    (void)setsid();
    thread = clone(thread_blocks, g_stack + STACK_CAP, CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND | CLONE_THREAD, NULL);
    if (thread < 0) {
        give_up("clone");
    }
    until_blocked(thread);
    spin(waited_ms_of(thread) + WAITED_MS);
}

static void only_blocks(void) {}

/* Waits until the two have spun. */
static void until_spun(const pid_t *live) {
    while (atomic_load(g_satisfied) < SPINNERS) {
        for (int i = 0; i < LIVE; i++) {
            struct times_of unused;
            (void)live_stat_of(live[i], &unused);
        }
        (void)usleep(1000);
    }
}

/* What the kernel's files say of these processes together: their longest wait and their CPU with that of the children they reaped, ms. */
struct usage_of {
    long long waited;
    long long cpu;
};

static struct usage_of kernel_says(const pid_t *pids, int count) {
    struct usage_of all = {0, 0};
    long long ticks = 0;
    for (int i = 0; i < count; i++) {
        struct times_of one;
        long long waited = waited_ms_of(pids[i]);
        (void)stat_of(pids[i], &one);
        ticks += one.own + one.reaped;
        all.waited = waited > all.waited ? waited : all.waited;
    }
    all.cpu = ticks * 1000 / sysconf(_SC_CLK_TCK);
    return all;
}

static struct usage_of ctest_says(void) {
    int64_t waited = 0, cpu = 0;
    if (ctest_tree_usage(getpid(), &waited, &cpu) != 0) {
        give_up("the tree cannot be read");
    }
    return (struct usage_of){(long long)waited, (long long)cpu};
}

static void blocked_processes(pid_t *live) {
    struct times_of parent, apart;
    struct usage_of kernel, ctest;
    long long before;
    live[BLOCKED] = start(only_blocks);
    until_blocked(live[BLOCKED]);
    before = (long long)ctest_waited_ms(live[BLOCKED]);
    live[PARENT] = start(reaps_a_spinner);
    live[APART] = start(spins_apart);
    until_spun(live);
    do {
        (void)live_stat_of(live[PARENT], &parent);
    } while (parent.reaped == 0);
    until_blocked(live[PARENT]);
    until_blocked(live[APART]);
    kernel = kernel_says(live, LIVE);
    ctest = ctest_says();
    (void)stat_of(live[APART], &apart);
    (void)printf("blocked: waited %lld ms (kernel %lld), CPU %lld ms (kernel %lld)", ctest.waited, kernel.waited, ctest.cpu, kernel.cpu);
    if (ctest.waited != kernel.waited || ctest.cpu != kernel.cpu) {
        give_up("ctest/waits.c and the kernel differ on processes that block");
    }
    if ((long long)ctest_waited_ms(live[APART]) != waited_ms_of(live[APART])) {
        give_up("the longest wait of two threads is not that of the thread that waited");
    }
    if ((long long)ctest_waited_ms(live[BLOCKED]) != before || waited_ms_of(live[BLOCKED]) != before) {
        give_up("the wait of a process that blocks grew");
    }
    if (apart.own < USED_TICKS || parent.reaped < USED_TICKS || kernel.waited < WAITED_MS) {
        give_up("the processes did not use and wait as they should");
    }
}

static void runs_on(void) {
    for (;;) {
        g_spin = g_spin + 1;
    }
}

static void runs_apart(void) {
    (void)setsid();
    runs_on();
}

/* Waits until the process has used so many ticks itself and is read while it runs (R); what it has used then. */
static long long until_used(pid_t pid, long long ticks) {
    struct times_of now;
    while (live_stat_of(pid, &now) != 'R' || now.own < ticks) {
        g_spin = g_spin + 1;
    }
    return now.own;
}

/* Processes that run are counted: ctest's answer lies between what the kernel says before it and after it, and each ran on between the two.
 * Without one of them the answer would be under the first by at least USED_TICKS. */
static void running_processes(const pid_t *all) {
    struct usage_of before, ctest, after;
    long long apart = until_used(all[RUNNING], USED_TICKS);
    long long inside = until_used(all[INSIDE], USED_TICKS);
    before = kernel_says(all, ALL);
    ctest = ctest_says();
    (void)until_used(all[RUNNING], apart + USED_TICKS);
    (void)until_used(all[INSIDE], inside + USED_TICKS);
    after = kernel_says(all, ALL);
    (void)printf("; two run: waited %lld ms (kernel %lld to %lld), CPU %lld ms (kernel %lld to %lld)", ctest.waited, before.waited,
                 after.waited, ctest.cpu, before.cpu, after.cpu);
    if (ctest.cpu < before.cpu || ctest.cpu > after.cpu || ctest.waited < before.waited || ctest.waited > after.waited) {
        give_up("ctest/waits.c and the kernel differ on processes that run");
    }
    if (after.cpu <= before.cpu) {
        give_up("the processes did not run between the two reads");
    }
}

/* A process that runs is ended: it never gets as far as GONE_TICKS more of the processor, which is its own time and not the clock's. */
static void until_ended(pid_t pid, long long used) {
    while (waitpid(pid, NULL, WNOHANG) == 0) {
        struct times_of now;
        (void)stat_of(pid, &now);
        if (now.own >= used + GONE_TICKS) {
            give_up("a process that runs was not ended");
        }
    }
}

static void ends_all(const pid_t *all) {
    long long apart = until_used(all[RUNNING], 0);
    long long inside = until_used(all[INSIDE], 0);
    int found = ctest_tree_kill(getpid());
    until_ended(all[RUNNING], apart);
    until_ended(all[INSIDE], inside);
    if (found != ALL) {
        give_up("ctest_tree_kill did not find each process once");
    }
    (void)printf("; %d ended\n", found);
}

int main(void) {
    pid_t all[ALL];
    void *page = mmap(NULL, sizeof *g_satisfied, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED || !ctest_waits_available() || setvbuf(stdout, NULL, _IONBF, 0) != 0) {
        give_up("no shared page or no schedstat");
    }
    g_satisfied = page;
    blocked_processes(all);
    all[RUNNING] = start(runs_apart);
    all[INSIDE] = start(runs_on);
    running_processes(all);
    ends_all(all);
    return 0;
}
