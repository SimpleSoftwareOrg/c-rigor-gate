/* What the runner (run.c) and the process of the model (serve.c) say to each other, over one socket. Both are the gate's. */
#ifndef MODEL_PROTOCOL_H
#define MODEL_PROTOCOL_H

#include <stdint.h>

#include "model/model.h"

#define MODEL_MAGIC 0x6d6f64656c2d3031ULL
#define MODEL_BATCH 64U
#define MODEL_PASSES 2U
#define MODEL_SOCKET 3
#define MODEL_PROGRESS 4

/* First, from the model: what it is. */
typedef struct {
    uint64_t magic;
    uint32_t state_bytes;
    uint32_t action_count;
    char names[MODEL_ACTIONS_MAX][MODEL_NAME_MAX];
    uint8_t initial[MODEL_PASSES][MODEL_STATE_BYTES_MAX];
} model_hello_t;

/* Then, from the runner: a count of states (0: the end) and their bytes. */

/* And from the model: the count of states it answered, their looks in the first pass, their looks in the second, and the states
 * that the enabled actions of the first pass lead to, state by state and action by action, as each pass made them. The answer
 * stops behind the first state that is a verdict (the invariant does not hold, or a deadlock). */
typedef struct {
    uint32_t enabled; /* bit A: action A can happen */
    uint16_t holds;
    uint16_t is_final;
} model_look_t;

/* Where the model is, in memory that outlives it: what a crash happened in. */
typedef enum { MODEL_AT_START = 0, MODEL_AT_LOOK, MODEL_AT_STEP } model_place_t;

typedef struct {
    uint32_t place;
    uint32_t state; /* its number in the batch */
    uint32_t action;
} model_progress_t;

#endif
