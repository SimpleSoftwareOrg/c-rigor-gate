#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

static void t_works_4s(ctest_t *t) { given_work(31, 4000); CHECK(t, 1); }

CTEST_SUITE("timing_work", { "works_4s", t_works_4s })
