#ifndef RIGOR_PROMISES_REPORT_H
#define RIGOR_PROMISES_REPORT_H

#include "arena.h"
#include "git_objects.h"
#include "promises_extract.h"

enum promise_change { PROMISE_UNCHANGED, PROMISE_NEW, PROMISE_REMOVED, PROMISE_CHANGED, PROMISE_HELPER_CHANGED };

enum promise_approval { PROMISE_APPROVAL_NONE, PROMISE_APPROVAL_APPROVED, PROMISE_APPROVAL_NOT_APPROVED };

enum promise_binding { PROMISE_BINDING_NONE, PROMISE_BINDING_BOUND, PROMISE_BINDING_UNBOUND };

struct promise_entry {
    struct text path;
    struct text shown;
    struct text name;
    enum promise_change kind;
    struct text_list old_lines;
    struct text_list new_lines;
    struct text_list old_tokens;
    struct text_list new_tokens;
    const char *word;
    struct text reason;
    bool not_proved;
    struct text not_proved_reason;
    enum promise_approval approval;
    struct text *callers;
    size_t caller_count;
};

struct promise_binding_file {
    struct text path;
    struct text old_sha256;
    struct text new_sha256;
    bool has_old;
    bool has_new;
};

struct promise_report {
    struct text base;
    struct text head;
    struct promise_entry *items;
    size_t count;
    size_t changed_count;
    size_t unchanged_count;
    struct promise_binding_file *bindings;
    size_t binding_count;
    enum promise_binding result_binding;
};

struct promise_build_inputs {
    struct arena *arena;
    const struct git *git;
    const struct git_entries *base_tree;
    const struct git_entries *head_tree;
    struct text base;
    struct text head;
};

bool promises_report_build(const struct promise_build_inputs *inputs, struct promise_report *report);
const char *promises_change_word(enum promise_change kind);

#endif
