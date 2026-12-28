/* The breadth-first search over the states of a model, and what it found. The states live here, in the runner. */
#ifndef MODEL_SEARCH_H
#define MODEL_SEARCH_H

#include <stdbool.h>
#include <stdint.h>

#include "model/peer.h"
#include "model/protocol.h"

/* The limits of a model. The product cannot raise them: a larger space is `bounded`. */
#define MODEL_STATES_MAX (UINT32_C(1) << 20)
#define MODEL_MEMORY_MAX (UINT32_C(64) << 20) /* the bytes of all states together */

typedef enum {
    MODEL_PROVED = 0,
    MODEL_VIOLATED,
    MODEL_BOUNDED,
    MODEL_VACUOUS,
    MODEL_NONDETERMINISTIC,
    MODEL_DEADLOCK
} model_verdict_t;

typedef struct {
    uint64_t steps;
    uint64_t changed; /* the steps that gave another state */
} model_count_t;

typedef struct {
    model_hello_t hello;
    model_verdict_t verdict;
    const char *reason;   /* why, or NULL when proved */
    const char *action;   /* the action the reason is about, or NULL */
    const uint8_t *state; /* the state of a failure, or NULL */
    const uint8_t *trace; /* the actions from the first state to the failure */
    uint32_t trace_length;
    uint32_t states;
    uint32_t depth;
    uint64_t steps;
    model_count_t counts[MODEL_ACTIONS_MAX];
} model_result_t;

/* Fills `result`; false when there is no verdict. Then `peer->failure` says why, and `trace` where the model was. */
bool search_run(peer_t *peer, const char *program, model_result_t *result);

#endif
