/* The process of the model: `main` of every `c_model` binary. It answers what the runner asks about states, and holds neither the
 * states seen so far nor the verdict (docs/model.md, "Who can write the verdict"). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "model/model.h"
#include "model/protocol.h"

#define GUARD_BYTES 16U
#define GUARD_BYTE 0xa5

typedef struct {
    uint32_t count;
    uint32_t answered;
    size_t successors;
} batch_t;

static model_hello_t g_hello;
static uint8_t g_states[MODEL_BATCH][MODEL_STATE_BYTES_MAX];
static model_look_t g_looks[MODEL_PASSES][MODEL_BATCH];
static uint8_t g_next[MODEL_PASSES][(size_t)MODEL_BATCH * MODEL_ACTIONS_MAX * MODEL_STATE_BYTES_MAX];
static _Alignas(16) uint8_t g_state[MODEL_STATE_BYTES_MAX + GUARD_BYTES];
static model_progress_t *g_progress;

static _Noreturn void stop(const char *why) {
    (void)fprintf(stderr, "model: %s\n", why);
    exit(4);
}

static void at(model_place_t place, uint32_t state, uint32_t action) {
    volatile model_progress_t *progress = g_progress;
    progress->place = (uint32_t)place;
    progress->state = state;
    progress->action = action;
}

/* A fresh copy for every call, so that no call sees what another did to its bytes. */
static uint8_t *copy_of(const uint8_t *bytes) {
    memcpy(g_state, bytes, g_hello.state_bytes);
    memset(g_state + g_hello.state_bytes, GUARD_BYTE, GUARD_BYTES);
    return g_state;
}

static void check_guard(void) {
    for (size_t i = 0; i < GUARD_BYTES; i++) {
        if (g_state[g_hello.state_bytes + i] != GUARD_BYTE) {
            stop("the model wrote past the end of the state");
        }
    }
}

static model_look_t look(const uint8_t *bytes) {
    model_look_t seen = {0, 0, 0};
    seen.holds = model_invariant(copy_of(bytes)) ? 1 : 0;
    seen.is_final = model_is_final(copy_of(bytes)) ? 1 : 0;
    for (uint32_t action = 0; action < g_hello.action_count; action++) {
        seen.enabled |= model_enabled(copy_of(bytes), action) ? UINT32_C(1) << action : 0;
    }
    check_guard();
    return seen;
}

static bool is_verdict(model_look_t seen) {
    return seen.holds == 0 || (seen.enabled == 0 && seen.is_final == 0);
}

static void step(uint32_t state, uint32_t action, uint8_t *next) {
    at(MODEL_AT_STEP, state, action);
    uint8_t *bytes = copy_of(g_states[state]);
    model_step(bytes, action);
    check_guard();
    memcpy(next, bytes, g_hello.state_bytes);
}

static void first_pass(batch_t *batch) {
    size_t width = g_hello.state_bytes;
    bool done = false;
    while (batch->answered < batch->count && !done) {
        uint32_t state = batch->answered++;
        at(MODEL_AT_LOOK, state, 0);
        g_looks[0][state] = look(g_states[state]);
        done = is_verdict(g_looks[0][state]);
        for (uint32_t action = 0; action < g_hello.action_count && !done; action++) {
            if ((g_looks[0][state].enabled >> action & 1U) != 0) {
                step(state, action, g_next[0] + width * batch->successors++);
            }
        }
    }
}

/* The same calls backwards: something kept between two calls meets each of them after another one than in the first pass. */
static void second_pass(const batch_t *batch) {
    size_t width = g_hello.state_bytes;
    size_t left = batch->successors;
    for (uint32_t state = batch->answered; state-- > 0;) {
        for (uint32_t action = g_hello.action_count; action-- > 0 && !is_verdict(g_looks[0][state]);) {
            if ((g_looks[0][state].enabled >> action & 1U) != 0) {
                step(state, action, g_next[1] + width * --left);
            }
        }
        at(MODEL_AT_LOOK, state, 0);
        g_looks[1][state] = look(g_states[state]);
    }
}

static void say(const void *bytes, size_t length) {
    const uint8_t *from = bytes;
    while (length > 0) {
        ssize_t sent = write(MODEL_SOCKET, from, length);
        if (sent <= 0) {
            stop("the runner does not listen");
        }
        from += sent;
        length -= (size_t)sent;
    }
}

static void hear(void *bytes, size_t length) {
    uint8_t *to = bytes;
    while (length > 0) {
        ssize_t got = read(MODEL_SOCKET, to, length);
        if (got <= 0) {
            stop("the runner does not speak");
        }
        to += got;
        length -= (size_t)got;
    }
}

static void answer(uint32_t count) {
    batch_t batch = {count, 0, 0};
    for (uint32_t state = 0; state < count; state++) {
        hear(g_states[state], g_hello.state_bytes);
    }
    first_pass(&batch);
    second_pass(&batch);
    say(&batch.answered, sizeof batch.answered);
    for (size_t pass = 0; pass < MODEL_PASSES; pass++) {
        say(g_looks[pass], batch.answered * sizeof(model_look_t));
    }
    for (size_t pass = 0; pass < MODEL_PASSES; pass++) {
        say(g_next[pass], batch.successors * g_hello.state_bytes);
    }
}

static void name_actions(void) {
    for (uint32_t action = 0; action < g_hello.action_count; action++) {
        const char *name = model_action_name(action);
        size_t length = name == NULL ? 0 : strnlen(name, MODEL_NAME_MAX);
        if (length == 0 || length == MODEL_NAME_MAX) {
            stop("an action has no name, or one of more than 47 bytes");
        }
        memcpy(g_hello.names[action], name, length);
    }
}

static void introduce(void) {
    static const uint8_t zeros[MODEL_STATE_BYTES_MAX];
    g_hello.magic = MODEL_MAGIC;
    g_hello.state_bytes = model_state_bytes();
    g_hello.action_count = model_action_count();
    if (g_hello.state_bytes == 0 || g_hello.state_bytes > MODEL_STATE_BYTES_MAX) {
        stop("a state has 1 to 256 bytes");
    }
    if (g_hello.action_count == 0 || g_hello.action_count > MODEL_ACTIONS_MAX) {
        stop("a model has 1 to 32 actions");
    }
    name_actions();
    for (size_t pass = 0; pass < MODEL_PASSES; pass++) {
        uint8_t *bytes = copy_of(zeros);
        model_initial(bytes);
        check_guard();
        memcpy(g_hello.initial[pass], bytes, g_hello.state_bytes);
    }
    say(&g_hello, sizeof g_hello);
}

int main(void) {
    void *shared = mmap(NULL, sizeof *g_progress, PROT_READ | PROT_WRITE, MAP_SHARED, MODEL_PROGRESS, 0);
    if (shared == MAP_FAILED) {
        stop("this program runs only below the gate's runner");
    }
    g_progress = shared;
    introduce();
    for (;;) {
        uint32_t count = 0;
        hear(&count, sizeof count);
        if (count == 0) {
            return 0;
        }
        if (count > MODEL_BATCH) {
            stop("the runner asked for too many states");
        }
        answer(count);
    }
}
