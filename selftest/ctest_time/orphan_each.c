#include <sys/wait.h>
#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

/* The runner reaps a process that used 8 s of the processor, and the test goes on for 1 s. */
static void leaves_one(ctest_t *t) {
    pid_t middle;
    given_scene(0);
    middle = fork();
    if (middle == 0) {
        if (fork() == 0) {
            given_ended(8000);
        }
        _exit(0);
    }
    (void)waitpid(middle, NULL, 0);
    given_nap(9000, 1);
    CHECK(t, 1);
}

static void t_one(ctest_t *t) { leaves_one(t); }
static void t_two(ctest_t *t) { leaves_one(t); }
static void t_three(ctest_t *t) { leaves_one(t); }

CTEST_SUITE("timing_orphan_each", { "one", t_one }, { "two", t_two }, { "three", t_three })
