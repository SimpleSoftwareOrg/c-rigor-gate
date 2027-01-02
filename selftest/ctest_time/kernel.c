/* ctest/waits.h read against the kernel's own files and times() on real processes (selftest/ctest.sh). Two processes share one processor
 * until each has used some of it and has waited for it; one is then reaped by its parent, the other is in a session of its own, and a
 * third blocks all the while. Everything is read once all of them block, so no number can change between the two reads, and nothing is
 * compared with a bound that the load of the machine could pass: more load only makes the two wait sooner. Run it on one processor. */
#define _GNU_SOURCE
#include "ctest/waits.h"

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

enum { SPINNERS = 2, LIVE = 3, TEXT_CAP = 512, PATH_CAP = 64, NS_PER_MS = 1000000 };
/* The least that each spinner uses (ticks) and waits (ms), and the ticks after which one that never waited gives up. */
enum { USED_TICKS = 10, WAITED_MS = 10, LOST_TICKS = 6000 };

struct times_of {
    long long own;    /* ticks */
    long long reaped; /* ticks, of the children it reaped */
};

static atomic_int *g_satisfied;
static char g_text[TEXT_CAP];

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

static void until_blocked(pid_t pid) {
    struct times_of unused;
    while (stat_of(pid, &unused) != 'S') {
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
static void spin(void) {
    int satisfied = 0;
    while (atomic_load(g_satisfied) < SPINNERS) {
        long long used = used_ticks();
        if (!satisfied && used >= USED_TICKS && waited_ms_of(getpid()) >= WAITED_MS) {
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
        spin();
        _exit(0);
    }
    if (waitpid(spinner, &status, 0) != spinner || status != 0) {
        give_up("the spinner did not end well");
    }
}

static void spins_apart(void) {
    (void)setsid();
    spin();
}

static void only_blocks(void) {}

/* Waits until the two have spun. One that gave up has ended: its state is Z. */
static void until_spun(const pid_t *live) {
    while (atomic_load(g_satisfied) < SPINNERS) {
        for (int i = 0; i < LIVE; i++) {
            struct times_of unused;
            if (stat_of(live[i], &unused) == 'Z') {
                give_up("a process ended early");
            }
        }
        (void)usleep(1000);
    }
}

static void end_all(const pid_t *live) {
    for (int i = 0; i < LIVE; i++) {
        (void)kill(live[i], SIGKILL);
        (void)waitpid(live[i], NULL, 0);
    }
}

int main(void) {
    enum { BLOCKED, PARENT, APART };
    pid_t live[LIVE];
    struct times_of seen[LIVE];
    int64_t waited = 0, cpu = 0;
    long long before, longest = 0, ticks = 0, cpu_ms;
    int same, enough;
    void *page = mmap(NULL, sizeof *g_satisfied, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED || !ctest_waits_available()) {
        give_up("no shared page or no schedstat");
    }
    g_satisfied = page;
    live[BLOCKED] = start(only_blocks);
    until_blocked(live[BLOCKED]);
    before = (long long)ctest_waited_ms(live[BLOCKED]);
    live[PARENT] = start(reaps_a_spinner);
    live[APART] = start(spins_apart);
    until_spun(live);
    do {
        (void)stat_of(live[PARENT], &seen[PARENT]);
    } while (seen[PARENT].reaped == 0);
    until_blocked(live[PARENT]);
    until_blocked(live[APART]);
    for (int i = 0; i < LIVE; i++) {
        long long one = waited_ms_of(live[i]);
        (void)stat_of(live[i], &seen[i]);
        ticks += seen[i].own + seen[i].reaped;
        longest = one > longest ? one : longest;
    }
    if (ctest_tree_usage(getpid(), &waited, &cpu) != 0) {
        give_up("the tree cannot be read");
    }
    cpu_ms = ticks * 1000 / sysconf(_SC_CLK_TCK);
    same = (long long)waited == longest && (long long)cpu == cpu_ms && (long long)ctest_waited_ms(live[APART]) == waited_ms_of(live[APART]) &&
           (long long)ctest_waited_ms(live[BLOCKED]) == before && waited_ms_of(live[BLOCKED]) == before;
    enough = seen[APART].own >= USED_TICKS && seen[PARENT].reaped >= USED_TICKS && waited_ms_of(live[APART]) >= WAITED_MS;
    (void)printf("waited %lld ms (kernel %lld), CPU %lld ms (kernel %lld), the blocked one %lld ms (before %lld)\n", (long long)waited, longest,
                 (long long)cpu, cpu_ms, (long long)ctest_waited_ms(live[BLOCKED]), before);
    end_all(live);
    return same && enough ? 0 : 1;
}
