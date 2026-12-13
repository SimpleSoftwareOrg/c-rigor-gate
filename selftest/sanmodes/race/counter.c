#include <pthread.h>
#include <stddef.h>

#include "selftest/scratch_sanmodes/@PKG@/counter.h"

enum { WORKER_COUNT = 2 };

static int g_count;

static void *worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 1000; i++) {
        g_count += 1;
    }
    return NULL;
}

int counter_run(void) {
    pthread_t workers[WORKER_COUNT];
    int started = 0;
    int joined = 0;
    g_count = 0;
    while (started < WORKER_COUNT && pthread_create(&workers[started], NULL, worker, NULL) == 0) {
        started++;
    }
    for (int index = 0; index < started; index++) {
        joined += pthread_join(workers[index], NULL) == 0 ? 1 : 0;
    }
    if (started < WORKER_COUNT || joined < WORKER_COUNT) {
        return -1;
    }
    return g_count > 0 ? 1 : 0;
}
