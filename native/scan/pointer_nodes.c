#include "pointer_flow.h"

#include "pytext.h"

#include <string.h>

static void place_fields(struct unit_scan *scan, const struct node *record)
{
    unsigned position = 0;
    for (size_t i = 0; i < record->inner_count; i++) {
        const struct node *field = record->inner[i];
        if (field != NULL && field->kind == KIND_FIELD) {
            position++;
            bool apart = !node_is(record, NODE_UNION) && position < FIELD_LIMIT;
            id_map_add(scan->work.arena, &scan->field_places, field->identity, apart ? position : 0);
        }
    }
}

void field_places_open(struct unit_scan *scan)
{
    struct list stack = {NULL, 0, 0};
    struct node **slot = list_add(scan->work.arena, &stack, sizeof *slot);
    *slot = scan->ast.root;
    while (stack.count > 0) {
        struct node *const *nodes = stack.items;
        const struct node *node = nodes[--stack.count];
        if (node != NULL && node->kind == KIND_RECORD) {
            place_fields(scan, node);
        }
        for (size_t i = 0; node != NULL && i < node->inner_count; i++) {
            slot = list_add(scan->work.arena, &stack, sizeof *slot);
            *slot = node->inner[i];
        }
    }
}

struct flow_entry *flow_entry_at(const struct pointer_flow *flow, size_t index)
{
    struct flow_entry *entries = flow->entries.items;
    return &entries[index];
}

struct flow_entry *flow_child(const struct pointer_flow *flow, const struct flow_entry *entry, size_t index)
{
    return index < entry->node->inner_count ? flow_entry_at(flow, entry->first_child + index) : flow->nothing;
}

const struct pointer_origin *flow_origin(const struct pointer_flow *flow, size_t index)
{
    const struct pointer_origin *origins = flow->origins.items;
    return &origins[index];
}

bool flow_carries(const struct node *node)
{
    static const char *const plain[] = {"void", "char", "signed", "unsigned", "short", "int", "long", "_Bool", "float", "double", "enum"};
    struct text type = node_type(node);
    if (text_contains(type, "*") || text_contains(type, "[")) {
        return true;
    }
    while (type.length > 0) {
        size_t space = text_find(type, text_of(" "), 0);
        struct text word = text_slice(type, 0, space);
        for (size_t i = 0; i < sizeof plain / sizeof plain[0]; i++) {
            if (text_is(word, plain[i])) {
                return false;
            }
        }
        if (!(text_is(word, "const") || text_is(word, "volatile")) || space >= type.length) {
            return true;
        }
        type = text_from(type, space + 1);
    }
    return false;
}

bool flow_assigns(const struct node *node)
{
    static const char *const assignment[] = {"="};
    return node->kind == KIND_BINARY && node_operator_is(node, assignment, 1);
}

static size_t add_origin(struct pointer_flow *flow, enum origin_kind kind, size_t number, struct text name)
{
    struct pointer_origin *origin = list_add(flow->arena, &flow->origins, sizeof *origin);
    *origin = (struct pointer_origin){kind, number, name};
    return flow->origins.count - 1;
}

static void add_parameters(struct pointer_flow *flow, const struct node *function)
{
    size_t position = 0;
    for (size_t i = 0; i < function->inner_count; i++) {
        const struct node *parameter = function->inner[i];
        if (parameter != NULL && parameter->kind == KIND_PARAMETER) {
            add_origin(flow, ORIGIN_PARAMETER, position++, parameter->name);
            size_t object = add_origin(flow, ORIGIN_LOCAL, 0, parameter->name);
            id_map_add(flow->arena, &flow->objects, parameter->identity, (unsigned)object);
        }
    }
}

static void add_entry(struct pointer_flow *flow, struct node *node, size_t depth)
{
    struct flow_entry *entry = list_add(flow->arena, &flow->entries, sizeof *entry);
    *entry = (struct flow_entry){node, 0, depth, 0, 0, NULL};
    if (node == NULL) {
        return;
    }
    if (node->kind == KIND_VARIABLE && !node_is(node, NODE_STATIC) && !node_is(node, NODE_EXTERN) && !node_is(node, NODE_THREAD)) {
        entry->origin = add_origin(flow, ORIGIN_LOCAL, depth, node->name);
        id_map_add(flow->arena, &flow->objects, node->identity, (unsigned)entry->origin);
    } else if (node->kind == KIND_COMPOUND_LITERAL) {
        entry->origin = add_origin(flow, ORIGIN_LOCAL, depth, text_of("compound literal"));
    } else if (node->kind == KIND_CALL) {
        entry->origin = add_origin(flow, ORIGIN_RESULT, flow->calls++, text_of(""));
    }
}

static void add_children(struct pointer_flow *flow, size_t index)
{
    struct flow_entry *entry = flow_entry_at(flow, index);
    const struct node *node = entry->node;
    if (node == NULL) {
        return;
    }
    size_t depth = entry->depth + (node->kind == KIND_COMPOUND || node->kind == KIND_FOR ? 1 : 0);
    entry->first_child = flow->entries.count;
    for (size_t i = 0; i < node->inner_count; i++) {
        add_entry(flow, node->inner[i], depth);
    }
}

static void add_set(struct pointer_flow *flow, struct flow_entry *entry)
{
    entry->set = arena_allocate(flow->arena, flow->words * sizeof *entry->set);
    memset(entry->set, 0, flow->words * sizeof *entry->set);
}

static void add_sets(struct pointer_flow *flow)
{
    flow->words = (ORIGIN_REACHES * flow->origins.count + WORD_BITS - 1) / WORD_BITS;
    flow->nothing = arena_allocate(flow->arena, sizeof *flow->nothing);
    memset(flow->nothing, 0, sizeof *flow->nothing);
    add_set(flow, flow->nothing);
    for (size_t i = 0; i < flow->entries.count; i++) {
        add_set(flow, flow_entry_at(flow, i));
    }
}

void pointer_flow_open(struct pointer_flow *flow, struct unit_scan *scan, const struct node *function)
{
    memset(flow, 0, sizeof *flow);
    flow->scan = scan;
    flow->arena = scan->work.arena;
    flow->function = function;
    add_origin(flow, ORIGIN_STATIC, 0, text_of(""));
    add_origin(flow, ORIGIN_UNKNOWN, 0, text_of(""));
    add_parameters(flow, function);
    add_entry(flow, node_body(function), 0);
    for (size_t i = 0; i < flow->entries.count; i++) {
        add_children(flow, i);
    }
    add_sets(flow);
}
