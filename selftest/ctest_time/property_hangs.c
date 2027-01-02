#include "@ctest@/ctest.h"
#include "@ctest@/given.h"
#include "@ctest@/property.h"

const int64_t given_step_ms = 100;

/* Keeps the one processor for ever. */
static _Noreturn void hang(void) {
    given_scene(0);
    given_busy();
    given_run(1, 0);
    given_stay();
}

static void hang_body(ctest_t *t, ctest_draw_t *draw) {
    CHECK(t, 1);
    if (ctest_draw_below(draw, 1000) >= 700) { hang(); }
}
static void slow_shrink_body(ctest_t *t, ctest_draw_t *draw) {
    uint64_t value = ctest_draw_below(draw, 1000);
    if (value == 0) { hang(); }
    CHECK(t, value < 700);
}
static void t_hang(ctest_t *t) { CHECK_PROPERTY(t, hang_body); }
static void t_slow_shrink(ctest_t *t) { CHECK_PROPERTY(t, slow_shrink_body); }

CTEST_SUITE("property_hangs", { "hang", t_hang }, { "slow_shrink", t_slow_shrink })
