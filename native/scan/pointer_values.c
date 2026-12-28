#include "pointer_flow.h"

#include "expressions.h"
#include "pytext.h"

#include <string.h>

enum reach { REACH_WHOLE, REACH_THROUGH, REACH_INSIDE };

static void add_bit(unsigned long long *set, size_t origin, enum reach reach)
{
    size_t bit = ORIGIN_REACHES * origin + reach;
    set[bit / WORD_BITS] |= 1ULL << (bit % WORD_BITS);
}

static bool has_bit(const unsigned long long *set, size_t origin, enum reach reach)
{
    size_t bit = ORIGIN_REACHES * origin + reach;
    return (set[bit / WORD_BITS] >> (bit % WORD_BITS) & 1ULL) != 0;
}

bool flow_has(const struct flow_entry *entry, size_t origin, bool through)
{
    bool direct = has_bit(entry->set, origin, REACH_WHOLE) || has_bit(entry->set, origin, REACH_INSIDE);
    return through ? has_bit(entry->set, origin, REACH_THROUGH) : direct;
}

bool flow_is_empty(const struct pointer_flow *flow, const struct flow_entry *entry)
{
    for (size_t i = 0; i < flow->words; i++) {
        if (entry->set[i] != 0) {
            return false;
        }
    }
    return true;
}

static bool join(const struct pointer_flow *flow, unsigned long long *into, const unsigned long long *from)
{
    bool grown = false;
    for (size_t i = 0; i < flow->words; i++) {
        grown = grown || (from[i] & ~into[i]) != 0;
        into[i] |= from[i];
    }
    return grown;
}

static unsigned long long *slot_of(struct pointer_flow *flow, size_t object, unsigned field)
{
    unsigned key = (unsigned)object * FIELD_LIMIT + field;
    if (id_map_add(flow->arena, &flow->slot_index, key, (unsigned)flow->slots.count)) {
        unsigned long long **fresh = list_add(flow->arena, &flow->slots, sizeof *fresh);
        *fresh = arena_allocate(flow->arena, flow->words * sizeof **fresh);
        memset(*fresh, 0, flow->words * sizeof **fresh);
    }
    unsigned long long *const *slots = flow->slots.items;
    return slots[*id_map_value(&flow->slot_index, key)];
}

static bool read_slot(const struct pointer_flow *flow, size_t object, unsigned field, unsigned long long *into)
{
    const unsigned *index = id_map_value(&flow->slot_index, (unsigned)object * FIELD_LIMIT + field);
    unsigned long long *const *slots = flow->slots.items;
    bool filled = false;
    for (size_t i = 0; index != NULL && i < flow->words; i++) {
        into[i] |= slots[*index][i];
        filled = filled || slots[*index][i] != 0;
    }
    return filled;
}

static void load_object(const struct pointer_flow *flow, size_t object, unsigned field, unsigned long long *into)
{
    bool filled = read_slot(flow, object, 0, into);
    for (unsigned i = 1; i < FIELD_LIMIT; i++) {
        filled = ((field == 0 || field == i) && read_slot(flow, object, i, into)) || filled;
    }
    if (!filled) {
        add_bit(into, object, REACH_THROUGH);
    }
}

static void load(struct pointer_flow *flow, const struct flow_entry *place, struct flow_entry *entry)
{
    if (!flow_carries(entry->node)) {
        return;
    }
    for (size_t i = 0; i < flow->origins.count; i++) {
        bool local = flow_origin(flow, i)->kind == ORIGIN_LOCAL;
        if (local && has_bit(place->set, i, REACH_WHOLE)) {
            load_object(flow, i, place->field, entry->set);
        }
        if (local && has_bit(place->set, i, REACH_INSIDE)) {
            load_object(flow, i, 0, entry->set);
        }
        if (flow_has(place, i, true) || (!local && flow_has(place, i, false))) {
            add_bit(entry->set, i, REACH_THROUGH);
        }
    }
}

static void store_set(struct pointer_flow *flow, size_t object, unsigned field, const struct flow_entry *value)
{
    if (!flow_is_empty(flow, value)) {
        flow->changed = join(flow, slot_of(flow, object, field), value->set) || flow->changed;
    }
}

static void store(struct pointer_flow *flow, size_t object, unsigned field, const struct flow_entry *value)
{
    const struct node *node = value->node;
    bool fields = node != NULL && node->kind == KIND_INIT_LIST && field == 0 && !text_contains(node_type(node), "[");
    if (!fields) {
        store_set(flow, object, field, value);
        return;
    }
    for (size_t i = 0; i < node->inner_count; i++) {
        store_set(flow, object, i + 1 < FIELD_LIMIT ? (unsigned)i + 1 : 0, flow_child(flow, value, i));
    }
}

static void join_child(struct pointer_flow *flow, struct flow_entry *entry, size_t index)
{
    if (index < entry->node->inner_count) {
        join(flow, entry->set, flow_child(flow, entry, index)->set);
    }
}

static void join_children(struct pointer_flow *flow, struct flow_entry *entry)
{
    for (size_t i = 0; i < entry->node->inner_count; i++) {
        join_child(flow, entry, i);
    }
}

static void visit_reference(struct pointer_flow *flow, struct flow_entry *entry)
{
    const struct node *referenced = entry->node->referenced;
    if (referenced != NULL && (referenced->kind == KIND_VARIABLE || referenced->kind == KIND_PARAMETER)) {
        const unsigned *object = id_map_value(&flow->objects, referenced->identity);
        add_bit(entry->set, object == NULL ? 0 : *object, REACH_WHOLE);
    }
}

static void visit_same(struct pointer_flow *flow, struct flow_entry *entry)
{
    join_children(flow, entry);
    entry->field = entry->node->inner_count == 0 ? 0 : flow_child(flow, entry, 0)->field;
}

static void visit_member(struct pointer_flow *flow, struct flow_entry *entry)
{
    visit_same(flow, entry);
    if (entry->field == 0 || node_is(entry->node, NODE_ARROW)) {
        const unsigned *place = id_map_value(&flow->scan->field_places, entry->node->member);
        entry->field = place == NULL ? 0 : *place;
    }
}

static void join_address(struct pointer_flow *flow, struct flow_entry *entry)
{
    const struct flow_entry *place = flow_child(flow, entry, 0);
    join_children(flow, entry);
    for (size_t i = 0; place->field != 0 && i < flow->origins.count; i++) {
        if (has_bit(place->set, i, REACH_WHOLE) && flow_origin(flow, i)->kind == ORIGIN_LOCAL) {
            size_t bit = ORIGIN_REACHES * i + REACH_WHOLE;
            entry->set[bit / WORD_BITS] &= ~(1ULL << (bit % WORD_BITS));
            add_bit(entry->set, i, REACH_INSIDE);
        }
    }
}

static void visit_unary(struct pointer_flow *flow, struct flow_entry *entry)
{
    static const char *const pointed[] = {"*", "&"};
    static const char *const steps[] = {"++", "--"};
    if (node_operator_is(entry->node, pointed, 2)) {
        join_address(flow, entry);
    } else if (node_operator_is(entry->node, steps, 2) && entry->node->inner_count == 1) {
        load(flow, flow_child(flow, entry, 0), entry);
    } else if (text_is(entry->node->operator, "__extension__")) {
        visit_same(flow, entry);
    }
}

static void visit_cast(struct pointer_flow *flow, struct flow_entry *entry)
{
    if (entry->node->cast == CAST_LVALUE_TO_RVALUE && entry->node->inner_count == 1) {
        load(flow, flow_child(flow, entry, 0), entry);
    } else if (entry->node->cast == CAST_INTEGER_TO_POINTER) {
        add_bit(entry->set, 1, REACH_WHOLE);
    } else if (entry->node->cast == CAST_ARRAY_TO_POINTER && entry->node->inner_count == 1) {
        join_address(flow, entry);
    } else if (flow_carries(entry->node)) {
        join_children(flow, entry);
    }
}

static void store_places(struct pointer_flow *flow, const struct flow_entry *place, const struct flow_entry *value)
{
    for (size_t i = 0; i < flow->origins.count; i++) {
        if (flow_origin(flow, i)->kind != ORIGIN_LOCAL) {
            continue;
        }
        if (has_bit(place->set, i, REACH_WHOLE)) {
            store(flow, i, place->field, value);
        }
        if (has_bit(place->set, i, REACH_INSIDE)) {
            store_set(flow, i, 0, value);
        }
    }
}

static void visit_binary(struct pointer_flow *flow, struct flow_entry *entry)
{
    static const char *const comma[] = {","};
    if (flow_assigns(entry->node) && entry->node->inner_count == 2) {
        store_places(flow, flow_child(flow, entry, 0), flow_child(flow, entry, 1));
        join_child(flow, entry, 1);
    } else if (node_operator_is(entry->node, comma, 1)) {
        join_child(flow, entry, 1);
    } else if (flow_carries(entry->node)) {
        join_children(flow, entry);
    }
}

static void visit_compound_assign(struct pointer_flow *flow, struct flow_entry *entry)
{
    if (entry->node->inner_count > 0) {
        load(flow, flow_child(flow, entry, 0), entry);
    }
}

static void visit_conditional(struct pointer_flow *flow, struct flow_entry *entry)
{
    join_child(flow, entry, 1);
    join_child(flow, entry, 2);
}

static void visit_call(struct pointer_flow *flow, struct flow_entry *entry)
{
    (void)flow;
    if (flow_carries(entry->node)) {
        add_bit(entry->set, entry->origin, REACH_WHOLE);
    }
}

static void visit_literal(struct pointer_flow *flow, struct flow_entry *entry)
{
    add_bit(entry->set, entry->origin, REACH_WHOLE);
    if (entry->node->inner_count > 0) {
        store(flow, entry->origin, 0, flow_child(flow, entry, 0));
    }
}

static void visit_variable(struct pointer_flow *flow, struct flow_entry *entry)
{
    for (size_t i = 0; entry->origin != 0 && i < entry->node->inner_count; i++) {
        const struct flow_entry *value = flow_child(flow, entry, i);
        if (value->node != NULL && node_is(value->node, NODE_EXPRESSION)) {
            store(flow, entry->origin, 0, value);
        }
    }
}

static void visit_last(struct pointer_flow *flow, struct flow_entry *entry)
{
    join_child(flow, entry, entry->node->inner_count - 1);
}

static void visit_unknown(struct pointer_flow *flow, struct flow_entry *entry)
{
    join_children(flow, entry);
    if (flow_carries(entry->node) && entry->node->inner_count > 0) {
        add_bit(entry->set, 1, REACH_WHOLE);
    }
}

static void visit_argument(struct pointer_flow *flow, struct flow_entry *entry)
{
    (void)flow;
    if (flow_carries(entry->node)) {
        add_bit(entry->set, 1, REACH_WHOLE);
    }
}

typedef void visitor(struct pointer_flow *flow, struct flow_entry *entry);

static visitor *const visitors[NODE_KIND_COUNT] = {
    [KIND_OTHER] = visit_unknown,
    [KIND_BINARY] = visit_binary,
    [KIND_BINARY_CONDITIONAL] = visit_same,
    [KIND_CALL] = visit_call,
    [KIND_COMPOUND] = visit_last,
    [KIND_COMPOUND_ASSIGN] = visit_compound_assign,
    [KIND_COMPOUND_LITERAL] = visit_literal,
    [KIND_CONDITIONAL] = visit_conditional,
    [KIND_DECLARATION_REFERENCE] = visit_reference,
    [KIND_EXPLICIT_CAST] = visit_cast,
    [KIND_IMPLICIT_CAST] = visit_cast,
    [KIND_INIT_LIST] = visit_same,
    [KIND_MEMBER] = visit_member,
    [KIND_PARENTHESES] = visit_same,
    [KIND_RETURN] = visit_same,
    [KIND_STATEMENT_EXPRESSION] = visit_last,
    [KIND_SUBSCRIPT] = visit_same,
    [KIND_UNARY] = visit_unary,
    [KIND_VARIABLE] = visit_variable,
    [KIND_VARIADIC_ARGUMENT] = visit_argument,
};

static void open_parameters(struct pointer_flow *flow)
{
    for (size_t i = 0; i < flow->origins.count; i++) {
        if (flow_origin(flow, i)->kind == ORIGIN_PARAMETER) {
            add_bit(slot_of(flow, i + 1, 0), i, REACH_WHOLE);
        }
    }
}

void pointer_flow_run(struct pointer_flow *flow)
{
    open_parameters(flow);
    do {
        flow->changed = false;
        for (size_t i = flow->entries.count; i > 0; i--) {
            struct flow_entry *entry = flow_entry_at(flow, i - 1);
            if (entry->node != NULL && visitors[entry->node->kind] != NULL) {
                memset(entry->set, 0, flow->words * sizeof *entry->set);
                visitors[entry->node->kind](flow, entry);
            }
        }
    } while (flow->changed);
}
