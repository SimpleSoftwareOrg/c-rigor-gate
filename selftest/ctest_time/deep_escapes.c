#include <sys/wait.h>
#include <unistd.h>
#include "@ctest@/ctest.h"
#include "@given@/given.h"

const int64_t given_step_ms = 100;

static _Noreturn void spin(void) {
    given_busy();
    given_stay();
}

static void t_deep_escapes(ctest_t *t) {
    CHECK(t, 1);
    given_scene(0);
    if (fork() == 0) {
        for (int depth = 1; depth < 80; depth++) {
            pid_t child = fork();
            if (child != 0) {
                (void)waitpid(child, NULL, 0);
                _exit(0);
            }
        }
        for (int i = 0; i < 31; i++) {
            if (fork() == 0) {
                (void)setsid();
                spin();
            }
        }
        given_stay();
    }
    given_busy();
    given_run(32, 0);
    given_stay();
}

CTEST_SUITE("timing_deep_escapes", { "deep_escapes", t_deep_escapes })
