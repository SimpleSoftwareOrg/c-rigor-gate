#include <sys/wait.h>
#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@ctest@/given.h"

const int64_t given_step_ms = 100;

static void t_waits_on_children(ctest_t *t) {
    CHECK(t, 1);
    given_scene(0);
    for (int i = 0; i < 7; i++) {
        if (fork() == 0) {
            given_busy();
            given_stay();
        }
    }
    given_run(7, 0);
    for (;;) {
        (void)wait(NULL);
    }
}

CTEST_SUITE("timing_waits", { "waits_on_children", t_waits_on_children })
