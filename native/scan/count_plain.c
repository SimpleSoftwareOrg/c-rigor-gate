#include "count_rooms.h"
#include "pytext.h"
#include "sites.h"

struct plain_scan {
    struct unit_scan *unit;
    const struct node *body;
    struct fact_rows rows;
};

struct plain_fill {
    const struct node *call;
    unsigned count;
};

struct plain_loop {
    const struct plain_fill *fill;
    unsigned array;
    unsigned field;
    bool read;
};

static bool is_loop(const struct node *node)
{
    return node->kind == KIND_FOR || node->kind == KIND_WHILE || node->kind == KIND_DO;
}

static bool mentions(const struct node *node, unsigned count)
{
    bool found = node->kind == KIND_DECLARATION_REFERENCE && node->referenced != NULL && node->referenced->identity == count;
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && mentions(node->inner[i], count);
    }
    return found;
}

static const struct node *named_array(struct node *value)
{
    const struct node *bare = peel_casts(value);
    bool named = bare->kind == KIND_DECLARATION_REFERENCE && bare->referenced != NULL;
    return named || bare->kind == KIND_MEMBER ? bare : NULL;
}

static bool is_same_array(struct node *value, const struct plain_loop *loop)
{
    const struct node *bare = named_array(value);
    if (bare == NULL) {
        return false;
    }
    return bare->kind == KIND_MEMBER ? bare->member == loop->field : bare->referenced->identity == loop->array;
}

static bool reads(const struct node *node, const struct plain_loop *loop)
{
    bool found = node->kind == KIND_SUBSCRIPT && node->inner_count == 2 && node->inner[0] != NULL && is_same_array(node->inner[0], loop);
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && reads(node->inner[i], loop);
    }
    return found;
}

static bool ends_at(const struct node *loop, unsigned count)
{
    size_t place = loop->kind == KIND_FOR ? 2 : loop->kind == KIND_DO ? 1 : 0;
    return place < loop->inner_count && loop->inner[place] != NULL && mentions(loop->inner[place], count);
}

static void find_loops(const struct node *node, struct plain_loop *loop)
{
    loop->read = loop->read || (is_loop(node) && ends_at(node, loop->fill->count) && reads(node, loop));
    for (size_t i = 0; !loop->read && i < node->inner_count; i++) {
        if (node->inner[i] != NULL) {
            find_loops(node->inner[i], loop);
        }
    }
}

static bool holds_records(const struct node *argument)
{
    static const char *const plain[] = {"const ", "char", "void", "int8_t"};
    bool records = text_ends_with(argument->type, text_of("*"));
    for (size_t i = 0; i < sizeof plain / sizeof plain[0]; i++) {
        records = records && !text_contains(argument->type, plain[i]);
    }
    return records;
}

static void add_loop(struct plain_scan *scan, const struct node *call)
{
    struct site site = site_of_point(scan->unit->files, &call->begin.expansion);
    struct row_key key;
    site_key(&key, scan->rows.arena, &site);
    row_key_order_ends(&key);
    fact_rows_add(&scan->rows, &key, site_json(scan->rows.arena, &site));
}

static void judge_call(struct plain_scan *scan, const struct plain_fill *fill)
{
    const struct node *call = fill->call;
    for (size_t i = 1; i + 1 < call->inner_count; i++) {
        const struct node *array = holds_records(call->inner[i]) ? named_array(call->inner[i]) : NULL;
        if (array == NULL || integer_shape_of(&scan->unit->types, node_type(call->inner[i + 1])) == NULL) {
            continue;
        }
        bool field = array->kind == KIND_MEMBER;
        struct plain_loop loop = {fill, field ? NAME_NONE : array->referenced->identity, field ? array->member : NAME_NONE, false};
        find_loops(scan->body, &loop);
        if (loop.read) {
            add_loop(scan, call);
            return;
        }
    }
}

static void look(struct plain_scan *scan, const struct node *node)
{
    bool counts = node->kind == KIND_VARIABLE && node_is(node, NODE_HAS_INITIALIZER) && integer_shape_of(&scan->unit->types, node_type(node)) != NULL;
    if (counts && node_first_child(node) != NULL) {
        struct plain_fill fill = {peel_casts(node_first_child(node)), node->identity};
        if (fill.call->kind == KIND_CALL) {
            judge_call(scan, &fill);
        }
    }
    for (size_t i = 0; node->kind != KIND_INIT_LIST && scan->rows.rows.count == 0 && i < node->inner_count; i++) {
        if (node->inner[i] != NULL) {
            look(scan, node->inner[i]);
        }
    }
}

struct json_value *plain_loop_facts(struct unit_scan *unit, const struct node *body)
{
    struct plain_scan scan = {unit, body, {unit->work.arena, {NULL, 0, 0}}};
    look(&scan, body);
    return fact_rows_unique_json(&scan.rows);
}
