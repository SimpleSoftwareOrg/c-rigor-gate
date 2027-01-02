/* ctest property tests: runs the cases of a property, each run in a child of the test process, and judges them. See property.h
 * and docs/ctest.md. No clock and no random number decides anything here but the nonce of a report. */
#define _GNU_SOURCE
#include "property_internal.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
    CASES = 100,       /* of every property; not configurable by a test file */
    SEED = 1,          /* the same in every run: --seed shuffles the order of the tests only */
    SHRINK_RUNS = 400, /* the most runs the shrinker may use */
    SLOW_FAILURES = 6, /* the most of them that may end by an exit status: a sanitizer looks up symbols for each such report */
    WHY_CAP = 160,
    TEXT_CAP = 200,
    PATH_CAP = 4096
};

typedef enum { FIXED, COMBINATION, CONSTANT } origin_t;
typedef enum { PASSED, FAILED_CHECK, FAILED_DRAW, DIED, EXITED, EXITED_AFTER, CANNOT_FORK } kind_t;
typedef struct {
    kind_t kind;
    int number; /* the signal or the exit status */
} outcome_t;

/* What a child writes once, after its last case. */
typedef struct {
    uint64_t nonce;
    uint64_t drawn;       /* numbers, by all cases */
    uint64_t accepted;    /* cases that were not rejected */
    uint64_t asserts;     /* of the accepted cases that passed */
    ctest_counts_t last;  /* of the case that failed */
    int fault;            /* CTEST_DRAW_* of the case that failed */
} report_t;

typedef enum { NONE, SEARCHING, SHRINKING, SHRUNK, NOT_ALONE, AFTER_CASES, DONE } phase_t;

/* Shared by the runner, the test process and the children that run cases. */
typedef struct {
    ctest_draws_t drawn;       /* by the case that runs or ran last */
    volatile unsigned running; /* the number of the case that runs, from 1; 0 between cases */
    unsigned number;           /* the case that ran last, and its number among those of its origin */
    unsigned nth;
    origin_t origin;
    report_t report;
    phase_t phase;
    ctest_draws_t kept; /* the failing case */
    unsigned kept_nth;
    origin_t kept_origin;
    unsigned runs;
    char why[WHY_CAP];
} shared_t;

static shared_t *g_shared;
static const char *g_name = "";
static const char *g_san_log;
static uint64_t g_nonce;
static ctest_t *g_test;
static ctest_property_fn g_body;
static report_t g_report;
static outcome_t g_wanted;
static ctest_draws_t g_best;
static int g_replaying;
static int g_promise;
static ctest_draws_t g_token_draws;
static ctest_draws_t g_next;                      /* the child's: the next combination */
static ctest_range_t g_ranges[CTEST_DRAWS_MAX];   /* of the draws of the case that ran last */
static char g_tail[CTEST_PROPERTY_TAIL_CAP];
static unsigned g_seen;      /* the runner's: the case it saw running, since when, and when it first looked */
static int64_t g_seen_at;
static int64_t g_first_look;

/* ------------------------------------------------------------------ one case (in a child of the test process) */

/* Runs one case; 1 when it failed. Only the fixed cases are counted: the counts of a test do not change with the module's text. */
static int run_case(origin_t origin, unsigned nth, const ctest_draws_t *replayed, const ctest_target_t *targets, size_t target_count) {
    ctest_draw_t draw = {.recorded = &g_shared->drawn, .replayed = replayed, .ranges = g_ranges, .targets = targets, .target_count = target_count};
    g_shared->drawn.count = 0;
    g_shared->number++;
    g_shared->nth = nth;
    g_shared->origin = origin;
    draw.random = ctest_draw_seed(SEED, g_shared->number);
    g_shared->running = g_shared->number;
    g_body(g_test, &draw);
    g_shared->running = 0;
    ctest_counts_take(g_test, &g_report.last);
    g_report.fault = draw.fault;
    if (g_report.last.failed > 0 || draw.fault != CTEST_DRAW_OK) {
        return 1;
    }
    if (origin == FIXED) {
        g_report.drawn += g_shared->drawn.count;
        g_report.accepted += draw.rejected ? 0 : 1;
        g_report.asserts += draw.rejected ? 0 : g_report.last.asserts;
    }
    return 0;
}

static int run_fixed(void) {
    ctest_plan_begin();
    for (unsigned nth = 1; nth <= CASES; nth++) {
        if (run_case(FIXED, nth, NULL, NULL, 0)) {
            return 1;
        }
        ctest_plan_note(&g_shared->drawn, g_ranges);
    }
    return 0;
}

/* 1 when a case failed; *all says whether no combination is left. */
static int run_combinations(int *all) {
    const unsigned most = ctest_plan_combinations();
    *all = 0;
    g_next.count = 0;
    for (unsigned nth = 1; nth <= most && !*all; nth++) {
        if (run_case(COMBINATION, nth, &g_next, NULL, 0)) {
            return 1;
        }
        *all = !ctest_plan_next(&g_next, &g_shared->drawn, g_ranges);
    }
    return 0;
}

static int run_constants(void) {
    ctest_target_t targets[CTEST_TARGETS];
    size_t count;
    ctest_plan_constants();
    for (unsigned nth = 1; (count = ctest_plan_targets(nth, ctest_draw_seed(~(uint64_t)SEED, nth), targets)) > 0; nth++) {
        if (run_case(CONSTANT, nth, NULL, targets, count)) {
            return 1;
        }
    }
    return 0;
}

/* The fixed cases, then every combination of the draws, or cases with the constants of the module when there are too many. */
static int run_cases(void) {
    int all = 0;
    if (run_fixed()) {
        return 1;
    }
    if (g_report.drawn == 0) {
        return 0; /* accept() refuses it */
    }
    return run_combinations(&all) || (!all && run_constants());
}

/* Returns only in a body that did not end the process: the nonce is written last, as in the report of a test. */
static void publish(void) {
    g_report.nonce = 0;
    g_shared->report = g_report;
    g_shared->report.nonce = g_nonce;
}

static _Noreturn void child(const ctest_draws_t *replayed) {
    int failed;
    ctest_counts_take(g_test, &g_report.last); /* the checks before the property stay with the test process */
    memset(&g_report, 0, sizeof g_report);
    g_shared->number = 0;
    if (replayed != NULL) {
        (void)run_case(FIXED, 1, replayed, NULL, 0);
        publish();
        (void)fflush(NULL); /* what the body printed */
        _exit(0);
    }
    failed = run_cases();
    publish();
    if (failed) {
        (void)fflush(NULL); /* what the body printed */
        _exit(0);
    }
    exit(0); /* not _exit: the leak sanitizer looks at what the cases left */
}

/* ------------------------------------------------------------------ running and judging a child */

/* A sanitizer report of the child becomes the test process's own, which the runner reads, or is removed. */
static void move_log(pid_t pid, int keep) {
    static char from[PATH_CAP];
    static char to[PATH_CAP];
    int a;
    int b;
    if (g_san_log == NULL) {
        return;
    }
    a = snprintf(from, sizeof from, "%s.%ld", g_san_log, (long)pid);
    b = snprintf(to, sizeof to, "%s.%ld", g_san_log, (long)getpid());
    if (a < 0 || (size_t)a >= sizeof from || b < 0 || (size_t)b >= sizeof to) {
        abort();
    }
    if ((keep ? rename(from, to) : unlink(from)) != 0 && errno != ENOENT) {
        abort();
    }
}

static outcome_t judge(int status) {
    outcome_t result = {PASSED, 0};
    memcpy(&g_report, &g_shared->report, sizeof g_report);
    g_report.last.message[CTEST_MESSAGE_CAP - 1] = '\0';
    if (WIFSIGNALED(status)) {
        result.kind = DIED;
        result.number = WTERMSIG(status);
    } else if (g_report.nonce != g_nonce) {
        result.kind = EXITED;
        result.number = WEXITSTATUS(status);
    } else if (WEXITSTATUS(status) != 0) {
        result.kind = EXITED_AFTER;
        result.number = WEXITSTATUS(status);
    } else if (g_report.last.failed > 0) {
        result.kind = FAILED_CHECK;
    } else if (g_report.fault != CTEST_DRAW_OK) {
        result.kind = FAILED_DRAW;
        result.number = g_report.fault;
    }
    return result;
}

/* All cases (NULL), or the one with these draws. */
static outcome_t run(const ctest_draws_t *replayed, int keep_log) {
    outcome_t none = {CANNOT_FORK, 0};
    int status = 0;
    pid_t pid;
    g_nonce++;
    (void)fflush(NULL); /* the child must not inherit unflushed output */
    pid = fork();
    if (pid < 0) {
        return none;
    }
    if (pid == 0) {
        child(replayed);
    }
    while (waitpid(pid, &status, 0) != pid) { /* the runner ends a case that does not */
        if (errno != EINTR) {
            return none;
        }
    }
    move_log(pid, keep_log);
    return judge(status);
}

static int same(outcome_t a, outcome_t b) {
    return a.kind == b.kind && a.number == b.number;
}

static int still_fails(ctest_draws_t *draws) {
    if (!same(run(draws, 0), g_wanted)) {
        return 0;
    }
    *draws = g_shared->drawn;
    return 1;
}

/* ------------------------------------------------------------------ the verdict (in the test process) */

static void fail_text(ctest_t *t, const char *place, const char *text) {
    static ctest_counts_t counts;
    counts.asserts = 1;
    counts.failed = 1;
    (void)snprintf(counts.message, sizeof counts.message, "%s: property: %s", place, text);
    ctest_counts_add(t, &counts);
}

/* The test ends as its case did, so a crash inside a property is judged as a crash and not as a failed check. */
static _Noreturn void end_as(outcome_t outcome) {
    sigset_t all;
    if (outcome.kind == DIED && signal(outcome.number, SIG_DFL) != SIG_ERR) {
        (void)sigfillset(&all);
        (void)sigprocmask(SIG_UNBLOCK, &all, NULL);
        (void)raise(outcome.number);
    }
    if (outcome.kind == DIED) {
        (void)kill(getpid(), outcome.number); /* SIGKILL has no handler to reset */
    }
    _exit(outcome.kind == DIED ? 4 : outcome.number);
}

static void conclude(const char *place, outcome_t outcome, uint64_t asserts_before, phase_t phase) {
    g_shared->phase = phase;
    ctest_property_tail(0, 0, g_tail, sizeof g_tail);
    (void)fprintf(stderr, "ctest: %s%s\n", g_name, g_tail);
    if (outcome.kind == FAILED_CHECK) {
        g_report.last.asserts += asserts_before;
        ctest_counts_add(g_test, &g_report.last);
    } else if (outcome.kind == FAILED_DRAW) {
        fail_text(g_test, place,
                  outcome.number == CTEST_DRAW_TOO_MANY ? "a case draws more than 1024 numbers" : "a draw has an empty range");
    } else if (outcome.kind == CANNOT_FORK) {
        fail_text(g_test, place, "cannot run a case");
    } else {
        end_as(outcome);
    }
}

/* Every case passed: did they test anything? */
static void accept(const char *place) {
    static ctest_counts_t counts;
    static char why[WHY_CAP];
    counts.asserts = g_report.asserts;
    g_shared->phase = DONE;
    ctest_counts_add(g_test, &counts);
    if (g_report.drawn == 0) {
        fail_text(g_test, place, "the body draws nothing");
    } else if (g_promise && !g_replaying && g_report.accepted * 4 < CASES) {
        (void)snprintf(why, sizeof why, "the promise was not tested: only %llu of %d cases met requires",
                       (unsigned long long)g_report.accepted, CASES);
        fail_text(g_test, place, why);
    } else if (g_report.accepted == 0) {
        fail_text(g_test, place, "every case was rejected");
    } else if (g_report.asserts == 0) {
        fail_text(g_test, place, "the cases executed no check");
    }
}

static void keep_first(outcome_t outcome) {
    g_shared->kept = g_shared->drawn;
    g_shared->kept_nth = g_shared->nth;
    g_shared->kept_origin = g_shared->origin;
    if (outcome.kind == FAILED_CHECK) {
        (void)snprintf(g_shared->why, sizeof g_shared->why, "%s", g_report.last.message);
    } else if (outcome.kind == DIED) {
        (void)snprintf(g_shared->why, sizeof g_shared->why, "killed by signal %d", outcome.number);
    } else {
        (void)snprintf(g_shared->why, sizeof g_shared->why, "exited with status %d", outcome.number);
    }
}

/* The first failure is run again alone, shrunk, and run a last time for its message and its sanitizer report. */
static void shrink(const char *place, outcome_t first) {
    static report_t report;
    uint64_t asserts = g_report.asserts;
    outcome_t last;
    report = g_report;
    g_wanted = first;
    g_best = g_shared->kept;
    g_shared->phase = SHRINKING;
    if (still_fails(&g_best)) {
        g_shared->runs = ctest_shrink(&g_best, still_fails, SHRINK_RUNS, first.kind == EXITED && first.number != 0 ? SLOW_FAILURES : SHRINK_RUNS);
        last = run(&g_best, 1);
        if (same(last, first)) {
            g_shared->kept = g_best;
            conclude(place, last, asserts, SHRUNK);
            return;
        }
    }
    g_report = report;
    conclude(place, first, asserts, NOT_ALONE);
}

static void check_property(const char *place) {
    outcome_t first = run(g_replaying ? &g_token_draws : NULL, 1);
    if (first.kind == PASSED) {
        accept(place);
        return;
    }
    if (first.kind == CANNOT_FORK) {
        conclude(place, first, 0, DONE);
    } else if (first.kind == EXITED_AFTER) {
        conclude(place, first, 0, AFTER_CASES);
    } else {
        keep_first(first);
        if (g_replaying || first.kind == FAILED_DRAW) {
            conclude(place, first, g_report.asserts, SHRUNK);
        } else {
            shrink(place, first);
        }
    }
}

static void run_property(ctest_t *t, ctest_property_fn body, const char *file, int line, int is_promise) {
    static char place[TEXT_CAP]; /* static, as the counts: the frames of the inlined helpers stay small */
    if (g_shared == NULL || t == NULL || body == NULL) {
        abort();
    }
    (void)snprintf(place, sizeof place, "%s:%d", file, line);
    if (g_shared->phase != NONE) {
        fail_text(t, place, "a test holds at most one property");
        return;
    }
    if (getrandom(&g_nonce, sizeof g_nonce, 0) != (ssize_t)sizeof g_nonce) {
        abort();
    }
    g_nonce |= 1U << 31; /* never 0 on the way up */
    g_test = t;
    g_body = body;
    g_promise = is_promise;
    g_shared->phase = SEARCHING;
    check_property(place);
}

void ctest_property(ctest_t *t, ctest_property_fn body, const char *file, int line) {
    run_property(t, body, file, line, 0);
}

void ctest_property_promise(ctest_t *t, ctest_property_fn body, const char *file, int line) {
    run_property(t, body, file, line, 1);
}

/* ------------------------------------------------------------------ the runner's side */

int ctest_property_prepare(const char *san_log) {
    void *page = mmap(NULL, sizeof *g_shared, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) {
        return -1;
    }
    g_shared = page;
    g_san_log = san_log;
    return 0;
}

int ctest_property_replay(const char *name, const char *token) {
    g_replaying = 1;
    return ctest_token_read(name, token, &g_token_draws);
}

void ctest_property_begin(const char *name) {
    g_name = name;
    g_shared->phase = NONE;
    g_shared->running = 0;
    g_shared->runs = 0;
    g_seen = 0;
    g_first_look = 0;
}

void ctest_property_watch(int64_t now) {
    unsigned running = g_shared->running;
    if (g_first_look == 0) {
        g_first_look = now;
    }
    if (running != g_seen) {
        g_seen = running;
        g_seen_at = now;
    }
}

int ctest_property_ran(void) {
    return g_shared->phase != NONE;
}

/* The case that runs has taken at least half of the test's time: it is the one that does not end. */
static int case_hangs(int64_t now) {
    return g_seen != 0 && g_seen == g_shared->running && now - g_seen_at >= (now - g_first_look) / 2;
}

/* "case 3 of 100", or the same for a case of the other two kinds. */
static const char *case_name(unsigned nth, origin_t origin) {
    static char name[TEXT_CAP];
    if (origin == FIXED) {
        (void)snprintf(name, sizeof name, "case %u of %d", nth, CASES);
    } else {
        (void)snprintf(name, sizeof name, "case %u of %s", nth,
                       origin == COMBINATION ? "all combinations of its draws" : "those with constants of the module");
    }
    return name;
}

/* The words before the token, by what became of the property. Returns 0 when no token goes with them. */
static int describe(int timed_out, int64_t now, char *out, size_t cap) {
    const shared_t *s = g_shared;
    switch (s->phase) {
    case SHRUNK:
        if (g_replaying) {
            (void)snprintf(out, cap, "; property: the replayed case");
        } else {
            (void)snprintf(out, cap, "; property: %s, shrunk in %u runs to %zu draw%s", case_name(s->kept_nth, s->kept_origin),
                           s->runs, s->kept.count, s->kept.count == 1 ? "" : "s");
        }
        return 1;
    case SEARCHING:
        if (timed_out && !case_hangs(now)) {
            (void)snprintf(out, cap, "; property: no single case took most of that time%s",
                           s->origin == COMBINATION ? " (all combinations of its draws were being run)" : "");
        } else if (timed_out && g_replaying) {
            (void)snprintf(out, cap, "; property: the replayed case did not end");
        } else if (timed_out) {
            (void)snprintf(out, cap, "; property: %s did not end", case_name(s->nth, s->origin));
        }
        return timed_out && case_hangs(now);
    case SHRINKING:
        if (timed_out) {
            (void)snprintf(out, cap, "; property: %s failed (%.*s) and shrinking it did not end",
                           case_name(s->kept_nth, s->kept_origin), WHY_CAP - 1, s->why);
        }
        return timed_out;
    case NOT_ALONE:
        (void)snprintf(out, cap, "; property: %s (seed %d) fails only after the cases before it",
                       case_name(s->kept_nth, s->kept_origin), SEED);
        return 0;
    case AFTER_CASES:
        (void)snprintf(out, cap, "; property: at the end of the process, after its %u cases (seed %d)", s->number, SEED);
        return 0;
    case NONE:
    case DONE:
        return 0;
    }
    return 0;
}

void ctest_property_tail(int timed_out, int64_t now, char *out, size_t cap) {
    const shared_t *s = g_shared;
    const ctest_draws_t *draws = s->phase == SEARCHING ? &s->drawn : &s->kept;
    size_t used;
    int n;
    out[0] = '\0';
    if (!describe(timed_out, now, out, cap)) {
        return;
    }
    used = strlen(out);
    n = snprintf(out + used, cap - used, "; replay with --replay %s ", g_name);
    if (n > 0 && (size_t)n < cap - used && draws->count <= CTEST_DRAWS_MAX &&
        ctest_token_write(g_name, draws, out + used + (size_t)n, cap - used - (size_t)n) == 0) {
        return;
    }
    (void)snprintf(out + used, cap - used, "; its token does not fit here: seed %d, %s", SEED,
                   s->phase == SEARCHING ? case_name(s->nth, s->origin) : case_name(s->kept_nth, s->kept_origin));
}
