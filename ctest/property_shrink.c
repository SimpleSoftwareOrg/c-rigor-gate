/* ctest property tests: the shrinker. It edits the list of draws and runs the case again; it knows no types. */
#include "property_internal.h"

#include <string.h>

enum {
    SMALL_VALUES = 4, /* 0..3 are tried first: a failure that comes and goes with the value hides them from the halving */
    SMALL_RUN = 4     /* runs of draws up to this length are tried at every place */
};

typedef struct {
    ctest_draws_t *best;
    ctest_case_fails_fn fails;
    unsigned used;
    unsigned runs;     /* the most it may use */
    unsigned failures; /* how many more of them may fail */
} shrink_t;

static ctest_draws_t g_candidate;

/* Fewer draws are simpler; of as many, the lower first difference. */
static int simpler(const ctest_draws_t *a, const ctest_draws_t *b) {
    size_t i = 0;
    if (a->count != b->count) {
        return a->count < b->count;
    }
    while (i < a->count && a->values[i] == b->values[i]) {
        i++;
    }
    return i < a->count && a->values[i] < b->values[i];
}

static int spent(const shrink_t *s) {
    return s->used >= s->runs || s->failures == 0;
}

/* 1 when the candidate fails too and is simpler: it is the best then. */
static int keep_candidate(shrink_t *s) {
    if (spent(s)) {
        return 0;
    }
    s->used++;
    if (!s->fails(&g_candidate)) {
        return 0;
    }
    s->failures--;
    if (!simpler(&g_candidate, s->best)) {
        return 0;
    }
    *s->best = g_candidate;
    return 1;
}

static int without(shrink_t *s, size_t start, size_t length) {
    size_t rest = s->best->count - start - length;
    g_candidate.count = s->best->count - length;
    memcpy(g_candidate.values, s->best->values, start * sizeof g_candidate.values[0]);
    memcpy(g_candidate.values + start, s->best->values + start + length, rest * sizeof g_candidate.values[0]);
    return keep_candidate(s);
}

/* Takes out runs of `length` draws, from the end to the front. */
static int delete_runs(shrink_t *s, size_t length) {
    size_t end = s->best->count;
    size_t step = length > SMALL_RUN ? length : 1;
    int better = 0;
    while (end >= length && !spent(s)) {
        if (without(s, end - length, length)) {
            better = 1;
            end = end - length < s->best->count ? end - length : s->best->count;
        } else {
            end = end > step ? end - step : 0;
        }
    }
    return better;
}

static int delete_all_runs(shrink_t *s) {
    size_t length = s->best->count;
    int better = 0;
    while (length > 0) {
        better |= delete_runs(s, length);
        length = length > SMALL_RUN ? length / 2 : length - 1;
    }
    return better;
}

static int with_value(shrink_t *s, size_t i, uint64_t value) {
    g_candidate = *s->best;
    g_candidate.values[i] = value;
    return keep_candidate(s);
}

static int lower_value(shrink_t *s, size_t i) {
    uint64_t low = 0;
    int better = 0;
    while (low < SMALL_VALUES && low < s->best->values[i]) {
        if (with_value(s, i, low)) {
            return 1;
        }
        low++;
    }
    while (!spent(s) && i < s->best->count && low < s->best->values[i]) {
        uint64_t middle = low + (s->best->values[i] - low) / 2;
        if (with_value(s, i, middle)) {
            better = 1;
        } else {
            low = middle + 1;
        }
    }
    return better;
}

unsigned ctest_shrink(ctest_draws_t *draws, ctest_case_fails_fn fails, unsigned runs, unsigned failures) {
    shrink_t s = {draws, fails, 0, runs, failures};
    int better = 1;
    while (better && !spent(&s)) {
        better = delete_all_runs(&s);
        for (size_t i = 0; i < s.best->count; i++) {
            better |= lower_value(&s, i);
        }
    }
    return s.used;
}
