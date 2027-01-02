/* The class of a C type from the way clang writes it, and the class of each operator and cast. */
#ifndef PROMISE_TREE_TYPES_H
#define PROMISE_TREE_TYPES_H

#include "tree.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *text;
    size_t length;
} tree_text_t;

bool tree_text_is(tree_text_t text, const char *word);

void tree_types_reset(void);

/* A name that stands for an enum or a record without a tag. */
bool tree_types_alias(tree_text_t name, tree_type_t type);

tree_type_t tree_type_class(tree_text_t type);

/* A type that is built around a name in brackets, such as `int (*)[3]`: the sign after the innermost star is `)` for a pointer, `[` for an
 * array of pointers and `(` for a function that gives a pointer back. 0 for every other type, also for `int (int (*)[3])`. */
char tree_type_inner_sign(tree_text_t type);

uint32_t tree_type_flags(tree_text_t type);

tree_kind_t tree_kind_of(tree_text_t kind);

/* 'f', 'w' or 'd' for a loop, 0 for everything else. */
char tree_loop_sign(tree_text_t kind);

tree_op_t tree_op_of(tree_text_t opcode, tree_kind_t kind);

tree_cast_t tree_cast_of(tree_text_t cast);

#endif
