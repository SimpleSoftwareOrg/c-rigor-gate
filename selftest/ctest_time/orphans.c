#include <sys/wait.h>
#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@ctest@/given.h"

const int64_t given_step_ms = 100;

static void t_orphans(ctest_t *t) {
    CHECK(t, 1);
    given_scene(0);
    given_busy();
    for (int round = 0; round < 4; round++) {
        pid_t middle = fork();
        if (middle == 0) {
            for (int i = 0; i < 25; i++) {
                if (fork() == 0) {
                    given_ended(200);
                }
            }
            _exit(0);
        }
        (void)waitpid(middle, NULL, 0);
    }
    given_run(1, 100);
    given_stay();
}

CTEST_SUITE("timing_orphans", { "orphans", t_orphans })
