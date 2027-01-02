#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

static void t_sleeps(ctest_t *t) { CHECK(t, 1); given_scene(0); given_run(0, 0); given_stay(); }

CTEST_SUITE("timing_sleep", { "sleeps", t_sleeps })
