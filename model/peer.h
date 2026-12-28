/* The process of the model, as the runner sees it: started, asked, and ended with everything it started. */
#ifndef MODEL_PEER_H
#define MODEL_PEER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "model/protocol.h"

typedef struct {
    int socket;
    int pid;
    const char *failure; /* the first thing that went wrong between the two, or NULL */
    const volatile model_progress_t *progress;
} peer_t;

/* What the model says of a batch. `next` has the successors of both passes; `width` is the bytes of a state. */
typedef struct {
    uint32_t answered;
    const model_look_t *looks[MODEL_PASSES];
    const uint8_t *next[MODEL_PASSES];
} peer_answer_t;

bool peer_start(peer_t *peer, const char *program, model_hello_t *hello);
bool peer_ask(peer_t *peer, const model_hello_t *hello, const uint8_t *states, uint32_t count, peer_answer_t *answer);
/* Tell the model that this was all, and wait for its end. False unless it ended with status 0. */
bool peer_finish(peer_t *peer);
/* End the model and what it started. False when something of it still runs: then there is no verdict. */
bool peer_end(peer_t *peer);
/* How the model ended, for a message: written after peer_end. */
int peer_status(void);

#endif
