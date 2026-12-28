/* See search.h. */
#include "model/search.h"

#include <string.h>

#define SLOTS (MODEL_STATES_MAX * 2U)
#define NO_PARENT UINT32_MAX

typedef enum { ADD_NEW, ADD_KNOWN, ADD_FULL } add_t;

/* State I is `width` bytes at I * width; the queue is the order of the states, and `g_head` its first open one. */
static uint8_t g_states[MODEL_MEMORY_MAX];
static uint32_t g_slots[SLOTS]; /* the number of a state, plus 1 */
static uint32_t g_parent[MODEL_STATES_MAX];
static uint32_t g_depth[MODEL_STATES_MAX];
static uint8_t g_action[MODEL_STATES_MAX];
static uint8_t g_trace[MODEL_STATES_MAX + 1U];
static uint32_t g_head;

static const uint8_t *state_at(const model_result_t *result, uint32_t state) {
    return g_states + (size_t)state * result->hello.state_bytes;
}

static uint32_t capacity(const model_result_t *result) {
    uint32_t fit = MODEL_MEMORY_MAX / result->hello.state_bytes;
    return fit < MODEL_STATES_MAX ? fit : MODEL_STATES_MAX;
}

/* FNV-1a and a last mix. It only chooses the slot: whether two states are the same is said by all their bytes. */
static uint32_t slot_of(const uint8_t *bytes, uint32_t width) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (uint32_t i = 0; i < width; i++) {
        hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
    }
    return (uint32_t)((hash ^ (hash >> 32)) % SLOTS);
}

static add_t add(model_result_t *result, const uint8_t *bytes, uint32_t parent, uint32_t action) {
    uint32_t width = result->hello.state_bytes;
    uint32_t slot = slot_of(bytes, width);
    while (g_slots[slot] != 0) {
        if (memcmp(state_at(result, g_slots[slot] - 1U), bytes, width) == 0) {
            return ADD_KNOWN;
        }
        slot = (slot + 1U) % SLOTS;
    }
    if (result->states == capacity(result)) {
        return ADD_FULL;
    }
    uint32_t state = result->states++;
    memcpy(g_states + (size_t)state * width, bytes, width);
    g_slots[slot] = state + 1U;
    g_parent[state] = parent;
    g_action[state] = (uint8_t)action;
    g_depth[state] = parent == NO_PARENT ? 0 : g_depth[parent] + 1U;
    result->depth = g_depth[state]; /* breadth first: never smaller than the one before */
    return ADD_NEW;
}

/* The verdict, unless there is one already: the first in the order of the search stays. */
static bool settle(model_result_t *result, model_verdict_t verdict, const char *reason) {
    result->verdict = verdict;
    result->reason = reason;
    return true;
}

static void trace_to(model_result_t *result, uint32_t state) {
    uint32_t at = g_depth[state];
    result->state = state_at(result, state);
    result->trace = g_trace;
    result->trace_length = at;
    for (uint32_t i = state; at > 0; i = g_parent[i]) {
        g_trace[--at] = g_action[i];
    }
}

static void trace_step(model_result_t *result, uint32_t state, uint32_t action) {
    trace_to(result, state);
    g_trace[result->trace_length++] = (uint8_t)action;
    result->action = result->hello.names[action];
}

/* One step as both passes made it. True when it is a verdict. */
static bool judge_step(model_result_t *result, uint32_t state, uint32_t action, const uint8_t *const next[MODEL_PASSES]) {
    uint32_t width = result->hello.state_bytes;
    model_count_t *count = &result->counts[action];
    count->steps++;
    result->steps++;
    if (memcmp(next[0], next[1], width) != 0) {
        trace_step(result, state, action);
        return settle(result, MODEL_NONDETERMINISTIC, "two results of one step");
    }
    count->changed += memcmp(next[0], state_at(result, state), width) != 0 ? 1U : 0U;
    if (add(result, next[0], state, action) == ADD_FULL) {
        return settle(result, MODEL_BOUNDED, capacity(result) == MODEL_STATES_MAX ? "the limit of states" : "the limit of memory");
    }
    return false;
}

static bool judge_look(model_result_t *result, uint32_t state, const model_look_t *first, const model_look_t *second) {
    if (first->enabled == second->enabled && first->holds == second->holds && first->is_final == second->is_final) {
        if (first->holds != 0 && (first->enabled != 0 || first->is_final != 0)) {
            return false;
        }
        trace_to(result, state);
        return first->holds == 0 ? settle(result, MODEL_VIOLATED, "the invariant does not hold")
                                 : settle(result, MODEL_DEADLOCK, "no action, and not final");
    }
    trace_to(result, state);
    return settle(result, MODEL_NONDETERMINISTIC, "two answers about one state");
}

static bool judge_batch(model_result_t *result, const peer_answer_t *answer) {
    uint32_t width = result->hello.state_bytes;
    const uint8_t *next[MODEL_PASSES] = {answer->next[0], answer->next[1]};
    for (uint32_t i = 0; i < answer->answered; i++) {
        uint32_t state = g_head++;
        if (judge_look(result, state, &answer->looks[0][i], &answer->looks[1][i])) {
            return true;
        }
        for (uint32_t action = 0; action < result->hello.action_count; action++) {
            if ((answer->looks[0][i].enabled >> action & 1U) == 0) {
                continue;
            }
            if (judge_step(result, state, action, next)) {
                return true;
            }
            next[0] += width;
            next[1] += width;
        }
    }
    return false;
}

/* The queue is empty: every reachable state was seen. Did the model do anything? */
static void judge_whole(model_result_t *result) {
    if (result->states == 1) {
        (void)settle(result, MODEL_VACUOUS, "only one state");
        return;
    }
    for (uint32_t action = 0; action < result->hello.action_count; action++) {
        if (result->counts[action].changed == 0) {
            result->action = result->hello.names[action];
            (void)settle(result, MODEL_VACUOUS, result->counts[action].steps == 0 ? "an action never happened" : "an action never changed a state");
            return;
        }
    }
    (void)settle(result, MODEL_PROVED, NULL);
}

/* No verdict: where was the model? The number of the state is the model's word, so it is checked. */
static void trace_failure(const peer_t *peer, model_result_t *result, uint32_t asked) {
    uint32_t place = peer->progress == NULL ? 0U : peer->progress->place;
    uint32_t state = place == 0 ? 0 : peer->progress->state;
    uint32_t action = place == 0 ? 0 : peer->progress->action;
    if (place == 0 || state >= asked || action >= result->hello.action_count) {
        return;
    }
    if (place == (uint32_t)MODEL_AT_STEP) {
        trace_step(result, g_head + state, action);
    } else {
        trace_to(result, g_head + state);
    }
}

bool search_run(peer_t *peer, const char *program, model_result_t *result) {
    if (!peer_start(peer, program, &result->hello)) {
        return false;
    }
    (void)add(result, result->hello.initial[0], NO_PARENT, 0);
    if (memcmp(result->hello.initial[0], result->hello.initial[1], result->hello.state_bytes) != 0) {
        trace_to(result, 0);
        return settle(result, MODEL_NONDETERMINISTIC, "two first states");
    }
    while (g_head < result->states) {
        uint32_t open = result->states - g_head;
        uint32_t asked = open < MODEL_BATCH ? open : MODEL_BATCH;
        peer_answer_t answer;
        if (!peer_ask(peer, &result->hello, state_at(result, g_head), asked, &answer)) {
            trace_failure(peer, result, asked);
            return false;
        }
        if (judge_batch(result, &answer)) {
            return true;
        }
    }
    judge_whole(result);
    return peer_finish(peer);
}
