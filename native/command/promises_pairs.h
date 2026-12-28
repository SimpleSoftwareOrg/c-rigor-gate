#ifndef RIGOR_PROMISES_PAIRS_H
#define RIGOR_PROMISES_PAIRS_H

#include "promises_extract.h"
#include "promises_report.h"
#include "text_set.h"

struct file_list {
    struct promise_file_data *items;
    size_t count;
};

struct blob_store {
    struct text_set names;
    struct text *contents;
};

struct promise_key {
    struct text path;
    struct text name;
    const struct promise_file_data *base;
    const struct promise_file_data *head;
};

struct promise_binding_inputs {
    struct arena *arena;
    const struct file_list *base;
    const struct file_list *head;
    const struct blob_store *store;
};

int promises_file_step(const struct file_list *base, size_t left, const struct file_list *head, size_t right);
const struct promise_key *promises_keys_collect(struct arena *arena, const struct file_list *base, const struct file_list *head,
                                                size_t *count);
void promises_bindings_build(const struct promise_binding_inputs *inputs, struct promise_report *report);

#endif
