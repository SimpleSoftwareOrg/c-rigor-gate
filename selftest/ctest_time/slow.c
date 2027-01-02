#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 3000;

static void t_naps(ctest_t *t) {
    given_scene(0);
    given_nap(9000, 0);
    CHECK(t, 1);
}

CTEST_SUITE("slow", @naps@)
