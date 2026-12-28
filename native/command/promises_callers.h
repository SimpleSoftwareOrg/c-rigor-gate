#ifndef RIGOR_PROMISES_CALLERS_H
#define RIGOR_PROMISES_CALLERS_H

#include "clex.h"
#include "git_objects.h"
#include "text.h"

struct promise_caller_file {
    struct text path;
    struct text package;
    struct text blob;
    struct text source;
};

struct promise_caller_files {
    struct promise_caller_file *items;
    size_t count;
};

struct promise_caller_query {
    struct text name;
    struct text module;
};

struct promise_caller_list {
    struct text *items;
    size_t count;
};

void promises_callers_select(struct arena *arena, const struct git_entries *head_tree, struct promise_caller_files *files);
struct promise_caller_list promises_callers_find(struct arena *arena, const struct clex_nfa *lexer,
                                                 const struct promise_caller_files *files, struct promise_caller_query query);

#endif
