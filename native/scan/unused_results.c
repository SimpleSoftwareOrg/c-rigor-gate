#include "unused_results.h"

#include "expressions.h"
#include "fact_rows.h"
#include "macro_numbers.h"
#include "node_stack.h"
#include "product_functions.h"
#include "sites.h"

struct result_scan {
    struct unit_scan *unit;
    const struct unit_file *source;
    struct text_set glue;
    struct id_map product;
    struct fact_rows unmarked;
    struct fact_rows discarded;
};

static void add_named(struct fact_rows *facts, const struct site *site, struct text name)
{
    struct json_value *fact = site_json(facts->arena, site);
    struct row_key key;
    json_put_literal(facts->arena, fact, "name", json_string(facts->arena, name));
    site_key(&key, facts->arena, site);
    row_key_text(&key, name);
    row_key_order_ends(&key);
    fact_rows_add(facts, &key, fact);
}

static bool returns_void(struct c_types *types, struct text function)
{
    struct text written;
    if (!function_result(function, &written)) {
        return false;
    }
    struct type_tokens result = c_type_tokens(types, written);
    return result.known && result.count == 1 && text_is(names_spelling(types->names, result.items[0]), "void");
}

static bool is_marked(const struct node *function)
{
    for (size_t i = 0; i < function->inner_count; i++) {
        if (function->inner[i] != NULL && function->inner[i]->kind == KIND_WARN_UNUSED_RESULT_ATTRIBUTE) {
            return true;
        }
    }
    return false;
}

static void note_function(struct result_scan *scan, const struct node *function)
{
    const struct point *place = &function->location.expansion;
    if (!is_written_by_product(scan->unit->files, &scan->glue, function)) {
        return;
    }
    id_map_add(scan->unmarked.arena, &scan->product, function->identity, 0);
    if (place->file != scan->source && !is_marked(function) && !is_written_by_gate(function) &&
        !returns_void(&scan->unit->types, function->type)) {
        struct site site = site_of_point(scan->unit->files, place);
        add_named(&scan->unmarked, &site, function->name);
    }
}

static void note_dropped_call(struct result_scan *scan, const struct node *cast, const struct node *call)
{
    struct node *callee = node_first_child(call);
    const struct node *function = callee == NULL ? NULL : function_reference(peel(callee));
    if (function != NULL && id_map_has(&scan->product, function->identity) && !text_is(node_type(call), "void")) {
        struct site site = site_of(scan->unit->files, cast);
        add_named(&scan->discarded, &site, function->name);
    }
}

static struct node *last_child(const struct node *node)
{
    return node->inner_count == 0 ? NULL : node->inner[node->inner_count - 1];
}

static bool keeps_only_last(const struct node *node)
{
    static const char *const logical[] = {"&&", "||"};
    bool blocks = node->kind == KIND_STATEMENT_EXPRESSION || node->kind == KIND_COMPOUND || node->kind == KIND_BINARY_CONDITIONAL;
    return blocks || node_operator_is(node, logical, 2);
}

static bool reads_operands(const struct node *node)
{
    static const char *const assignment[] = {"="};
    bool assigns = node->kind == KIND_COMPOUND_ASSIGN || (node->kind == KIND_BINARY && node_operator_is(node, assignment, 1));
    return assigns || node->kind == KIND_CALL || node->kind == KIND_TYPE_TRAIT;
}

static void push_dropped(struct arena *arena, struct list *stack, const struct node *node)
{
    if (keeps_only_last(node)) {
        node_push(arena, stack, last_child(node));
    } else if (node->kind == KIND_CONDITIONAL && node->inner_count == 3) {
        node_push(arena, stack, node->inner[2]);
        node_push(arena, stack, node->inner[1]);
    } else if (!reads_operands(node)) {
        node_push_children(arena, stack, node);
    }
}

static void note_void_cast(struct result_scan *scan, const struct node *cast)
{
    struct list stack = {NULL, 0, 0};
    node_push_children(scan->discarded.arena, &stack, cast);
    while (stack.count > 0) {
        const struct node *node = node_pop(&stack);
        if (node->kind == KIND_CALL) {
            note_dropped_call(scan, cast, node);
        }
        push_dropped(scan->discarded.arena, &stack, node);
    }
}

static void note_node(struct result_scan *scan, const struct node *node)
{
    if (node->kind == KIND_FUNCTION) {
        note_function(scan, node);
    } else if (node->kind == KIND_EXPLICIT_CAST && node->cast == CAST_TO_VOID && point_in_product(&node->begin.spelling)) {
        note_void_cast(scan, node);
    }
}

struct result_facts unused_result_facts(struct unit_scan *unit, const struct unit_file *source, const struct list *glue)
{
    struct arena *arena = unit->work.arena;
    struct result_scan scan = {unit, source, {NULL, 0}, {{NULL, 0, 0}, NULL, 0}, {arena, {NULL, 0, 0}}, {arena, {NULL, 0, 0}}};
    if (glue != NULL) {
        text_set_build(arena, glue->items, glue->count, &scan.glue);
    }
    struct list stack = {NULL, 0, 0};
    node_push(arena, &stack, unit->ast.root);
    while (stack.count > 0) {
        const struct node *node = node_pop(&stack);
        note_node(&scan, node);
        node_push_children(arena, &stack, node);
    }
    return (struct result_facts){fact_rows_unique_json(&scan.unmarked), fact_rows_unique_json(&scan.discarded)};
}
