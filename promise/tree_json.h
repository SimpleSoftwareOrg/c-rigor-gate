/* Reads the JSON of clang's syntax tree in one pass, straight into the pool of tree.h. */
#ifndef PROMISE_TREE_JSON_H
#define PROMISE_TREE_JSON_H

#include "tree.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool tree_json_read(const char *text, size_t length, uint32_t *first, const char **error);

/* Of tree.c: a new node, or TREE_NONE when the pool is full, and the number of a name. */
uint32_t tree_add_node(uint32_t parent, uint32_t *last);

uint32_t tree_add_name(const char *text, size_t length);

#endif
