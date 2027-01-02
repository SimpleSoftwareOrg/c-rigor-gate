#include <sys/wait.h>
#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@ctest@/given.h"

const int64_t given_step_ms = 100;

/* 20 s of the processor in 20 processes. The runner reads the tree once a second of its clock, and it can have read it just before the last of
 * them was reaped, which moves the clock by at least 250 ms; so the clock ends between 20,000 and 20,999 ms. */
static void t_orphans(ctest_t *t) {
    CHECK(t, 1);
    given_scene(0);
    given_busy();
    for (int round = 0; round < 4; round++) {
        pid_t middle = fork();
        if (middle == 0) {
            for (int i = 0; i < 5; i++) {
                if (fork() == 0) {
                    given_ended(i == 0 ? 4000 : 250);
                }
            }
            _exit(0);
        }
        (void)waitpid(middle, NULL, 0);
    }
    given_run(1, 20);
    given_stay();
}

CTEST_SUITE("timing_orphans", { "orphans", t_orphans })
