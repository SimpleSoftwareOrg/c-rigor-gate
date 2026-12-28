/* ctest internal: property tests. Not part of the test API (the public part is in property.h). */
#ifndef CTEST_PROPERTY_INTERNAL_H
#define CTEST_PROPERTY_INTERNAL_H

#include "property.h"

#include <stddef.h>
#include <stdint.h>

enum {
    CTEST_MESSAGE_CAP = 256,      /* the first failure's text, in every report */
    CTEST_PROPERTY_TAIL_CAP = 512 /* what a property adds to a reason: with the 512 of the rest, within the judges' 1024 */
};

/* The counts of a test, or of one case of its property (implemented in ctest.c). */
typedef struct {
    uint64_t asserts;
    uint64_t failed;
    char message[CTEST_MESSAGE_CAP]; /* first failure */
} ctest_counts_t;
void ctest_counts_take(ctest_t *t, ctest_counts_t *counts); /* moves the counts out of t, which is then as before its first check */
void ctest_counts_add(ctest_t *t, const ctest_counts_t *counts);

typedef struct {
    size_t count;
    uint64_t values[CTEST_DRAWS_MAX];
} ctest_draws_t;

enum { CTEST_DRAW_OK, CTEST_DRAW_TOO_MANY, CTEST_DRAW_EMPTY_RANGE };

/* The source of one case. It writes each draw to `recorded` as it is made, so the draws of a case that dies are kept. */
struct ctest_draw {
    ctest_draws_t *recorded;       /* shared with the process that judges the case */
    const ctest_draws_t *replayed; /* NULL: draw from `random`. Past its end every draw is 0 */
    uint64_t random;
    int rejected;
    int fault; /* CTEST_DRAW_* */
};
uint64_t ctest_draw_seed(uint64_t seed, uint64_t number);

/* Lowers *draws while `fails` says that the case still fails, in at most `runs` runs of which at most `failures` fail; returns
 * how many runs it used. `fails` runs a case and, when it fails, replaces it by the draws the case really made. */
typedef int (*ctest_case_fails_fn)(ctest_draws_t *draws);
unsigned ctest_shrink(ctest_draws_t *draws, ctest_case_fails_fn fails, unsigned runs, unsigned failures);

/* The token: "p1", then ".<hex>" per draw, then "-<checksum>" over the test's name and all before it. Returns 0, or -1 when
 * it does not fit, or when the text is no token of this test. */
int ctest_token_write(const char *name, const ctest_draws_t *draws, char *out, size_t cap);
int ctest_token_read(const char *name, const char *token, ctest_draws_t *draws);

/* The runner's side (ctest.c). prepare: once, before any test. begin: before each test. watch: at each poll of a test that runs.
 * tail: after a test that failed, what its property adds to the reason ("" for a test that holds none). */
int ctest_property_prepare(const char *san_log);
int ctest_property_replay(const char *name, const char *token);
void ctest_property_begin(const char *name);
void ctest_property_watch(int64_t now);
int ctest_property_ran(void);
void ctest_property_tail(int timed_out, int64_t now, char *out, size_t cap);

#endif
