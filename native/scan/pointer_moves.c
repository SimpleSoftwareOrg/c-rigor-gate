#include "pointer_flow.h"

#include "expressions.h"
#include "sites.h"

struct move {
    struct pointer_flow *flow;
    struct fact_rows *rows;
    struct site site;
    const struct flow_entry *value;
};

static struct site placed_site(const struct pointer_flow *flow, const struct node *node)
{
    const struct point *point = &node->begin.expansion;
    bool placed = node->begin.present && point->file != NULL && point->line != NO_LINE;
    return site_of_point(flow->scan->files, placed ? point : &flow->function->location.expansion);
}

static struct text origin_word(struct pointer_flow *flow, size_t index, bool through)
{
    static const char *const words[] = {"static", "unknown", "parameter ", "local ", "result "};
    const struct pointer_origin *origin = flow_origin(flow, index);
    struct buffer word;
    if (origin->kind == ORIGIN_STATIC || origin->kind == ORIGIN_UNKNOWN) {
        return text_of(words[origin->kind]);
    }
    buffer_start(&word, flow->arena);
    buffer_add_string(&word, through ? "through " : "");
    buffer_add_string(&word, words[origin->kind]);
    buffer_add_unsigned(&word, origin->number);
    if (origin->kind == ORIGIN_LOCAL) {
        buffer_add_byte(&word, ' ');
        buffer_add_text(&word, origin->name);
    }
    return buffer_text(&word);
}

static void add_move(const struct move *move, struct text from, struct text into)
{
    struct arena *arena = move->flow->arena;
    struct json_value *fact = site_json(arena, &move->site);
    struct row_key key;
    json_put_literal(arena, fact, "from", json_string(arena, from));
    json_put_literal(arena, fact, "into", json_string(arena, into));
    site_key(&key, arena, &move->site);
    row_key_text(&key, into);
    row_key_text(&key, from);
    row_key_order_ends(&key);
    fact_rows_add(move->rows, &key, fact);
}

static bool may_dangle(const struct pointer_flow *flow, size_t index, bool locals)
{
    enum origin_kind kind = flow_origin(flow, index)->kind;
    return kind == ORIGIN_PARAMETER || kind == ORIGIN_RESULT || (locals && kind == ORIGIN_LOCAL);
}

static bool value_may_dangle(const struct pointer_flow *flow, const struct flow_entry *value, bool locals)
{
    for (size_t i = 0; i < flow->origins.count; i++) {
        if (may_dangle(flow, i, locals) && flow_has(value, i, false)) {
            return true;
        }
    }
    return false;
}

static void move_into(const struct move *move, struct text into)
{
    for (size_t i = 0; i < move->flow->origins.count; i++) {
        if (may_dangle(move->flow, i, false) && flow_has(move->value, i, false)) {
            add_move(move, origin_word(move->flow, i, false), into);
        }
    }
}

static void note_store(const struct move *move, const struct flow_entry *place)
{
    struct pointer_flow *flow = move->flow;
    if (flow_is_empty(flow, place)) {
        move_into(move, text_of("unknown"));
    }
    for (size_t i = 0; i < flow->origins.count; i++) {
        bool local = flow_origin(flow, i)->kind == ORIGIN_LOCAL;
        if (!local && flow_has(place, i, false)) {
            move_into(move, origin_word(flow, i, false));
        }
        if (flow_has(place, i, true)) {
            move_into(move, origin_word(flow, i, true));
        }
    }
}

static void note_every(const struct move *move, struct text into, bool locals)
{
    struct pointer_flow *flow = move->flow;
    for (size_t i = 0; i < flow->origins.count; i++) {
        bool local = flow_origin(flow, i)->kind == ORIGIN_LOCAL;
        if ((locals || !local) && flow_has(move->value, i, false)) {
            add_move(move, origin_word(flow, i, false), into);
        }
        if (flow_has(move->value, i, true)) {
            add_move(move, locals || !local ? origin_word(flow, i, true) : text_of("unknown"), into);
        }
    }
}

static struct text argument_word(struct pointer_flow *flow, const struct flow_entry *call, size_t position)
{
    struct buffer word;
    buffer_start(&word, flow->arena);
    buffer_add_string(&word, "argument ");
    buffer_add_unsigned(&word, flow_origin(flow, call->origin)->number);
    buffer_add_byte(&word, ' ');
    buffer_add_unsigned(&word, position);
    return buffer_text(&word);
}

static bool call_matters(const struct pointer_flow *flow, const struct flow_entry *call)
{
    bool matters = flow_carries(call->node);
    for (size_t i = 1; i < call->node->inner_count; i++) {
        matters = matters || value_may_dangle(flow, flow_child(flow, call, i), true);
    }
    return matters;
}

static void note_node(struct move *move, const struct flow_entry *entry)
{
    struct pointer_flow *flow = move->flow;
    const struct node *node = entry->node;
    if (flow_assigns(node) && node->inner_count == 2) {
        move->value = flow_child(flow, entry, 1);
        note_store(move, flow_child(flow, entry, 0));
    } else if (node->kind == KIND_RETURN && node->inner_count > 0) {
        move->value = flow_child(flow, entry, 0);
        note_every(move, text_of("return"), false);
    } else if (node->kind == KIND_CALL && call_matters(flow, entry)) {
        for (size_t i = 1; i < node->inner_count; i++) {
            move->value = flow_child(flow, entry, i);
            note_every(move, argument_word(flow, entry, i - 1), true);
        }
    } else if (node->kind == KIND_OTHER) {
        for (size_t i = 0; i < node->inner_count; i++) {
            move->value = flow_child(flow, entry, i);
            move_into(move, text_of("unknown"));
        }
    }
}

struct json_value *pointer_moves_json(struct pointer_flow *flow)
{
    struct fact_rows rows = {flow->arena, {NULL, 0, 0}};
    for (size_t i = 0; i < flow->entries.count; i++) {
        const struct flow_entry *entry = flow_entry_at(flow, i);
        if (entry->node != NULL) {
            struct move move = {flow, &rows, placed_site(flow, entry->node), NULL};
            note_node(&move, entry);
        }
    }
    return fact_rows_unique_json(&rows);
}

static struct json_value *call_json(struct pointer_flow *flow, const struct flow_entry *call, struct row_key *key)
{
    struct unit_scan *scan = flow->scan;
    struct node *callee = node_first_child(call->node);
    const struct node *function = function_reference(peel(callee));
    struct site site = placed_site(flow, call->node);
    struct text target = function == NULL ? text_of("") : function_key(&scan->keys, function);
    struct buffer number;
    buffer_start(&number, flow->arena);
    buffer_add_unsigned(&number, flow_origin(flow, call->origin)->number);
    struct json_value *fact = site_json(flow->arena, &site);
    json_put_literal(flow->arena, fact, "call", json_string(flow->arena, buffer_text(&number)));
    json_put_literal(flow->arena, fact, "to", json_string(flow->arena, target));
    json_put_literal(flow->arena, fact, "type", c_type_function(&scan->types, node_type(callee), true));
    site_key(key, flow->arena, &site);
    row_key_text(key, target);
    row_key_text(key, buffer_text(&number));
    row_key_order_ends(key);
    return fact;
}

struct json_value *pointer_calls_json(struct pointer_flow *flow)
{
    struct fact_rows rows = {flow->arena, {NULL, 0, 0}};
    for (size_t i = 0; i < flow->entries.count; i++) {
        const struct flow_entry *entry = flow_entry_at(flow, i);
        bool call = entry->node != NULL && entry->node->kind == KIND_CALL && node_first_child(entry->node) != NULL;
        if (call && call_matters(flow, entry)) {
            struct row_key key;
            struct json_value *fact = call_json(flow, entry, &key);
            fact_rows_add(&rows, &key, fact);
        }
    }
    return fact_rows_json(&rows);
}

void pointer_flow_facts(struct unit_scan *scan, const struct node *function, struct json_value *fact)
{
    struct pointer_flow flow;
    pointer_flow_open(&flow, scan, function);
    pointer_flow_run(&flow);
    struct json_value *moves = pointer_moves_json(&flow);
    struct json_value *calls = pointer_calls_json(&flow);
    if (moves->count > 0) {
        json_put_literal(scan->work.arena, fact, "pointer_moves", moves);
    }
    if (calls->count > 0) {
        json_put_literal(scan->work.arena, fact, "pointer_calls", calls);
    }
}
