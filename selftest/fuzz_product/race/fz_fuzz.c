#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "selftest/scratch_fuzz/race/next.h"

typedef int (*stack_lookup)(pthread_t, pthread_attr_t *);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

enum { TURNS = 6 };

static atomic_int g_asked;
static atomic_int g_given;
static atomic_bool g_started;
static volatile uint32_t g_sink;

static void allocate_in_turn_with_the_inputs(stack_lookup lookup, pthread_t thread) {
    pthread_attr_t held[TURNS];
    for (int turn = 0; turn < TURNS; turn++) {
        while (atomic_load(&g_asked) <= turn) {
            sched_yield();
        }
        lookup(thread, &held[turn]);
        atomic_store(&g_given, turn + 1);
    }
    while (atomic_load(&g_asked) <= TURNS) {
        sched_yield();
    }
    for (int turn = 0; turn < TURNS; turn++) {
        pthread_attr_destroy(&held[turn]);
    }
}

int pthread_getattr_np(pthread_t thread, pthread_attr_t *attributes) {
    stack_lookup lookup = (stack_lookup)next_named("pthread_getattr_np");
    if (!atomic_exchange(&g_started, true)) {
        allocate_in_turn_with_the_inputs(lookup, thread);
    }
    return lookup(thread, attributes);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    int turn = atomic_load(&g_asked);
    if (turn <= TURNS) {
        atomic_store(&g_asked, turn + 1);
    }
    while (turn < TURNS && atomic_load(&g_given) <= turn) {
        sched_yield();
    }
    uint32_t sum = 0;
    for (size_t i = 0; i < size; i++) {
        sum += data[i];
    }
    g_sink = sum;
    return 0;
}
