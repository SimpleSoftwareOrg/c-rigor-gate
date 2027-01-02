/* The clock of the real ctest: its now_ms is read between two reads of the monotonic clock, so the load of the machine cannot change the
 * answer. It goes on until that clock has moved, off a full second too, so a clock that stands still or counts only seconds is seen. */
#define _GNU_SOURCE
#include <time.h>
#include "@ctest@/ctest.h"

int64_t ctest_now_ms(void);

static int64_t monotonic_ms(void) {
    struct timespec now = {0, 0};
    return clock_gettime(CLOCK_MONOTONIC, &now) != 0 ? -1 : (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void t_is_monotonic(ctest_t *t) {
    int64_t first = monotonic_ms(), before, now, after;
    do {
        before = monotonic_ms();
        now = ctest_now_ms();
        after = monotonic_ms();
        CHECK(t, before <= now && now <= after);
    } while (after < first + 2 || before % 1000 == 0);
}

CTEST_SUITE("clock", { "is_monotonic", t_is_monotonic })
