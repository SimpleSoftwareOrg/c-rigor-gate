#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 4000;

static void t_works(ctest_t *t) { given_work(31, 1000); CHECK(t, 1); }

CTEST_SUITE("starved", @works@)
