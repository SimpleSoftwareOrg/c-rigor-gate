#ifndef RIGOR_SCAN_POINTER_FLOW_H
#define RIGOR_SCAN_POINTER_FLOW_H

#include "conversions.h"

enum origin_kind { ORIGIN_STATIC, ORIGIN_UNKNOWN, ORIGIN_PARAMETER, ORIGIN_LOCAL, ORIGIN_RESULT };
enum { FIELD_LIMIT = 64, WORD_BITS = 64, ORIGIN_REACHES = 3 };

struct pointer_origin {
    enum origin_kind kind;
    size_t number;
    struct text name;
};

struct flow_entry {
    struct node *node;
    size_t first_child;
    size_t depth;
    size_t origin;
    unsigned field;
    unsigned long long *set;
};

struct pointer_flow {
    struct unit_scan *scan;
    struct arena *arena;
    const struct node *function;
    struct list origins;
    struct list entries;
    struct flow_entry *nothing;
    struct id_map objects;
    struct id_map slot_index;
    struct list slots;
    size_t words;
    size_t calls;
    bool changed;
};

void field_places_open(struct unit_scan *scan);
void pointer_flow_open(struct pointer_flow *flow, struct unit_scan *scan, const struct node *function);
void pointer_flow_run(struct pointer_flow *flow);
struct json_value *pointer_moves_json(struct pointer_flow *flow);
struct json_value *pointer_calls_json(struct pointer_flow *flow);

struct flow_entry *flow_entry_at(const struct pointer_flow *flow, size_t index);
struct flow_entry *flow_child(const struct pointer_flow *flow, const struct flow_entry *entry, size_t index);
const struct pointer_origin *flow_origin(const struct pointer_flow *flow, size_t index);
bool flow_has(const struct flow_entry *entry, size_t origin, bool through);
bool flow_is_empty(const struct pointer_flow *flow, const struct flow_entry *entry);
bool flow_carries(const struct node *node);
bool flow_assigns(const struct node *node);

void pointer_flow_facts(struct unit_scan *scan, const struct node *function, struct json_value *fact);

#endif
