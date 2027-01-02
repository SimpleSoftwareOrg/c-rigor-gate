#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

/* Keeps the one processor for ever. */
static _Noreturn void hang(void) {
    given_scene(0);
    given_busy();
    given_run(1, 0);
    given_stay();
}

static void t_hang(ctest_t *t) { CHECK(t, 1); hang(); }
static void t_hang_no_checks(ctest_t *t) { (void)t; hang(); }

CTEST_SUITE("hangs", { "hang", t_hang }, { "hang_no_checks", t_hang_no_checks })
