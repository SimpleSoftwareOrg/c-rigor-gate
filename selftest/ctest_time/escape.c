#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

static void t_escapes(ctest_t *t) {
    CHECK(t, 1);
    given_scene(0);
    for (int i = 0; i < 31; i++) {
        if (fork() == 0) {
            (void)setsid();
            given_busy();
            given_stay();
        }
    }
    given_busy();
    given_run(32, 0);
    given_stay();
}

CTEST_SUITE("timing_escape", { "escapes", t_escapes })
