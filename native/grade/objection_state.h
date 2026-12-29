#ifndef RIGOR_OBJECTION_STATE_H
#define RIGOR_OBJECTION_STATE_H

#include "assemble.h"
#include "objection_command.h"
#include "objection_ledger.h"
#include "objection_package.h"

struct objection_state {
    struct command *command;
    struct grading *grading;
    struct objection_request request;
    struct objection_ledger ledger;
    struct objection objection;
    struct assembled_tree head_tree;
    struct assembled_tree witness_tree;
    struct objection_package package;
    struct text witness_digest;
    struct text input_hash;
    struct text promise_source;
    struct text deps;
    bool tree_open;
};

bool objection_work_open(struct objection_state *state);
bool objection_bind_witness(struct objection_state *state);
bool objection_prepare_product(struct objection_state *state);
bool objection_clone_resolve(struct objection_state *state);
bool objection_read_promise(struct objection_state *state);
bool objection_hash_input(struct objection_state *state);
bool objection_make_nonce(char *nonce, size_t capacity);

#endif
