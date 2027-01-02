#ifndef RIGOR_SCAN_FUNCTION_KEYS_H
#define RIGOR_SCAN_FUNCTION_KEYS_H

#include "ast_node.h"

struct function_group {
    struct list members;
    bool has_key;
    struct text key;
};

struct function_keys {
    struct unit_files *files;
    struct id_map index;
    struct list parents;
    struct list groups;
    struct list nodes;
};

void function_keys_open(struct function_keys *keys, struct unit_files *files, struct node *root);
struct text function_key(struct function_keys *keys, const struct node *declaration);
struct text function_vendor_library(struct function_keys *keys, const struct node *declaration);
bool function_is_static(struct function_keys *keys, const struct node *function);
size_t function_definition_count(const struct function_keys *keys);
// The pthread_create of the system and not one that the product declares itself.
bool function_starts_thread(struct function_keys *keys, const struct node *function);
bool is_system_spot(const struct spot *spot);

#endif
