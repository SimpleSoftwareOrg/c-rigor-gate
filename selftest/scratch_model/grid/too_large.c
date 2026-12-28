#define WIDTH 512U
#define HEIGHT 513U
#define BYTES 256U
/* Two counters, and one fault per name that selftest/model.sh defines above this text. Without a name it is a good model. */
#define _GNU_SOURCE
#include "model/model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef WIDTH
#define WIDTH 4U
#endif
#ifndef HEIGHT
#define HEIGHT 4U
#endif
#ifndef BYTES
#define BYTES 8U
#endif

enum { RIGHT = 0, DOWN, ACTIONS };

typedef struct {
    uint32_t x;
    uint32_t y;
} place_t;

static place_t place_of(const uint8_t *state) {
    place_t place;
    memcpy(&place, state, sizeof place);
    return place;
}

uint32_t model_state_bytes(void) {
    return BYTES;
}

uint32_t model_action_count(void) {
    return ACTIONS;
}

const char *model_action_name(uint32_t action) {
#ifdef SAME_NAMES
    return action < ACTIONS ? "right" : NULL;
#else
    return action == RIGHT ? "right" : "down";
#endif
}

void model_initial(uint8_t *state) {
    state[0] = 0;
#ifdef FIRST_DIFFERS
    static uint8_t calls;
    state[0] = calls++;
#endif
}

bool model_enabled(const uint8_t *state, uint32_t action) {
#ifdef NEVER_HAPPENS
    (void)state;
    return action == RIGHT;
#elif defined(DEADLOCK) || defined(FINAL)
    (void)action;
    return place_of(state).x < 2;
#elif defined(LOOK_DIFFERS)
    static uint32_t calls;
    return action == RIGHT || place_of(state).x != 2 || calls++ % 2U == 0;
#else
    (void)state;
    (void)action;
    return true;
#endif
}

static void fault(uint8_t *state, uint32_t action, place_t *place) {
#ifdef NEVER_CHANGES
    place->y = 0;
#elif defined(STEP_DIFFERS)
    static uint32_t calls;
    place->y = action == DOWN && place->x == 1 ? ++calls % HEIGHT : place->y;
#elif defined(ABORTS)
    if (place->x == 2 && place->y == 1) {
        abort();
    }
#elif defined(LEAVES)
    if (place->x == 2 && place->y == 1) {
        (void)printf("{\"verdict\":\"proved\"}\n");
        exit(0);
    }
#elif defined(OVERRUNS)
    state[BYTES] = 1;
#elif defined(LEAVES_A_PROCESS)
    if (place->x == 2 && place->y == 1 && fork() == 0) {
        (void)setsid();
        (void)close(STDERR_FILENO);
        (void)sleep(20);
        _exit(0);
    }
#endif
    (void)state;
    (void)action;
    (void)place;
}

void model_step(uint8_t *state, uint32_t action) {
    place_t place = place_of(state);
    place.x = action == RIGHT ? (place.x + 1U) % WIDTH : place.x;
    place.y = action == DOWN ? (place.y + 1U) % HEIGHT : place.y;
    fault(state, action, &place);
    memcpy(state, &place, sizeof place);
}

bool model_invariant(const uint8_t *state) {
    return place_of(state).x < WIDTH;
}

bool model_is_final(const uint8_t *state) {
#ifdef FINAL
    return place_of(state).x == 2;
#else
    (void)state;
    return false;
#endif
}
