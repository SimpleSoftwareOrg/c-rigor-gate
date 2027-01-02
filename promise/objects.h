/* The objects that an expression of C names: a variable, what a parameter points to, or memory reached in another way. */
#ifndef PROMISE_OBJECTS_H
#define PROMISE_OBJECTS_H

#include "effects.h"
#include "tree.h"

#include <stdbool.h>
#include <stdint.h>

/* Finds the variables of all units and what their pointers may point to. */
bool objects_collect(const char **error);

/* Whether two objects may share bytes, seen from inside one function. */
bool objects_may_meet(uint32_t left, uint32_t right);

/* A variable that no program may change. */
bool object_constant(uint32_t object);

/* A variable that ends with the call of its function. */
bool object_automatic(uint32_t object);

/* The number of a parameter that always keeps the value of the call, or PARAMETERS_MAX. */
uint32_t object_steady_parameter(uint32_t object);

/* What the value of a pointer may point to. */
void objects_of_pointer(uint32_t node, effect_set_t *out);

/* What an expression with an address names. */
void objects_of_place(uint32_t node, effect_set_t *out);

/* A place inside a fresh object without a name, such as `(struct pair){1, 2}`. */
bool objects_fresh(uint32_t node);

/* The first node after the tree of `node`. */
uint32_t tree_end(uint32_t node);

uint32_t tree_skip_parens(uint32_t node);

/* `NULL` or `(void *)0`, under any conversions. */
bool tree_null_constant(uint32_t node);

/* The first or the second part of an expression, without attributes and types. */
uint32_t tree_part(uint32_t node, uint32_t number);

/* One number for each name of a unit (or of the whole program, with TREE_NONE as unit) in one of two spaces. */
uint32_t *linkage_slot(uint32_t name, uint32_t unit, bool function);

void linkage_reset(void);

#endif
