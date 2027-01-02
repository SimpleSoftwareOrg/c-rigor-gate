#include "views.h"

#include "flow.h"
#include "library_rules.h"
#include "objects.h"
#include "open_values.h"
#include "overruns.h"
#include "tree.h"
#include "type_facts.h"

#include <string.h>

enum { VIEWS_MAX = 1U << 14, SOURCE = 2, SIZE = 3 };

/* One type that memory is used with. `owner` is the union, or 0 for memory behind a `void *`. */
typedef struct {
    type_facts_t facts;
    uint64_t owner;
    uint32_t node;
    uint32_t function;
    bool enters;
    bool reads_only;
} view_t;

static view_t g_views[VIEWS_MAX];
static uint32_t g_view_count;
static uint32_t g_opaque[VIEWS_MAX];
static uint32_t g_opaque_count;
static bool g_opaque_copy;
static bool g_too_many;
static uint32_t g_function;
static views_report_t g_report;

void views_reset(void)
{
    g_view_count = 0U;
    g_opaque_count = 0U;
    g_opaque_copy = false;
    g_too_many = false;
    overruns_reset();
}

/* One of its kind is enough, or one for each function when every place counts. */
static void add_view(const view_t *view)
{
    for (uint32_t idx = 0U; idx < g_view_count; idx++) {
        const view_t *known = &g_views[idx];
        if (known->facts.key == view->facts.key && known->owner == view->owner && known->enters == view->enters &&
            known->reads_only == view->reads_only && (known->function == view->function || !promise_refusal_visited())) {
            return;
        }
    }
    if (g_view_count >= (uint32_t)VIEWS_MAX) {
        g_too_many = true;
        return;
    }
    g_views[g_view_count++] = *view;
}

static void add_memory(uint32_t node, const type_facts_t *facts, bool enters, bool reads_only)
{
    view_t view = {*facts, 0U, node, g_function, enters, reads_only};
    add_view(&view);
}

static type_facts_t raw_bytes(void)
{
    type_facts_t facts = {0};
    facts.key = 1U;
    return facts;
}

static type_facts_t pointee(uint32_t node)
{
    if (node == TREE_NONE) {
        type_facts_t facts = {0};
        facts.unclear = true;
        return facts;
    }
    return type_facts_pointee(tree_unit_of(node), tree_node(node)->text);
}

static bool converts_place(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t inner = item->kind == TREE_CAST ? tree_part(node, 0U) : TREE_NONE;
    bool other = item->cast == CAST_READ || item->cast == CAST_DECAY || item->cast == CAST_NULL || item->cast == CAST_FROM_INTEGER;
    return inner != TREE_NONE && !other && item->type == TYPE_POINTER && tree_node(inner)->type == TYPE_POINTER && !tree_null_constant(inner);
}

/* The argument without the conversions to `void *` around it. */
static uint32_t peel(uint32_t node)
{
    for (;;) {
        uint32_t inner = tree_skip_parens(node);
        if (inner == TREE_NONE || !converts_place(inner) || !pointee(inner).nothing) {
            return inner;
        }
        node = tree_part(inner, 0U);
    }
}

static library_kind_t called_kind(uint32_t call)
{
    uint32_t callee = flow_callee(call);
    if (callee == TREE_NONE || flow_definition(callee) != TREE_NONE) {
        return LIBRARY_UNKNOWN;
    }
    return library_kind(tree_name(tree_node(callee)->name));
}

static bool takes_memory(library_kind_t kind)
{
    return kind == LIBRARY_COPY || kind == LIBRARY_FILL || kind == LIBRARY_BYTES;
}

/* `memcpy(to, from, size)` looks at its arguments itself. */
static bool argument_of_memory_call(uint32_t node)
{
    uint32_t parent = tree_node(node)->parent;
    while (parent != TREE_NONE && (tree_node(parent)->kind == TREE_PAREN || converts_place(parent))) {
        parent = tree_node(parent)->parent;
    }
    return parent != TREE_NONE && tree_node(parent)->kind == TREE_CALL && takes_memory(called_kind(parent));
}

/* What uses the value of an expression: not the parentheses, the choices and the commas that only hand it on. */
static uint32_t user_of(uint32_t *node)
{
    uint32_t parent = tree_node(*node)->parent;
    while (parent != TREE_NONE) {
        const tree_node_t *item = tree_node(parent);
        bool chosen = item->kind == TREE_CONDITIONAL && tree_part(parent, 0U) != *node;
        bool last = item->kind == TREE_BINARY && item->op == OP_COMMA && tree_part(parent, 1U) == *node;
        if (item->kind != TREE_PAREN && !chosen && !last) {
            break;
        }
        *node = parent;
        parent = item->parent;
    }
    return parent;
}

/* The value goes on as a pointer to const, or is only compared. */
static bool stays_const(uint32_t node)
{
    uint32_t parent = user_of(&node);
    if (parent == TREE_NONE) {
        return false;
    }
    const tree_node_t *item = tree_node(parent);
    if (converts_place(parent)) {
        return pointee(parent).constant;
    }
    bool compared = item->kind == TREE_BINARY && (item->op == OP_EQUALITY || item->op == OP_ORDERING || item->op == OP_LOGICAL ||
                                                  (item->op == OP_ARITHMETIC && item->type != TYPE_POINTER));
    bool asked = (item->kind == TREE_UNARY && item->op == OP_NOT) || (item->kind == TREE_CAST && item->type != TYPE_POINTER);
    return compared || asked || item->kind == TREE_STATEMENT || item->kind == TREE_CONDITIONAL || item->kind == TREE_BLOCK;
}

/* Bytes that mean the same for the prover and the compiler when they are read as numbers. */
static bool readable(const type_facts_t *facts)
{
    return !facts->address && !facts->unclear && !facts->function && !facts->gaps;
}

/* `from` seen as `into`, which only reads: a bool has a byte that both know, and only a write could give it another one. */
static bool only_looks(const type_facts_t *from, const type_facts_t *into, bool reads_only)
{
    return reads_only && readable(from) && readable(into) && !into->truth && !into->strict;
}

static void check_conversion(uint32_t node)
{
    uint32_t inner = tree_part(node, 0U);
    type_facts_t from = pointee(inner);
    type_facts_t into = pointee(node);
    if (from.constant && !into.constant && !stays_const(node)) {
        g_report(node, REFUSE_CONST, NULL);
        return;
    }
    if (from.key == into.key || (into.nothing && argument_of_memory_call(node))) {
        return;
    }
    overruns_join(from.key, into.key);
    if (into.nothing) {
        add_memory(node, &from, true, false);
    } else if (from.nothing) {
        add_memory(node, &into, false, into.constant);
    } else if (type_facts_clash(&from, &into) && !type_facts_only_adds_const(tree_node(inner)->text, tree_node(node)->text) &&
               !only_looks(&from, &into, into.constant)) {
        g_report(node, REFUSE_VIEW, NULL);
    }
}

/* The size of a copy or a fill stays inside the member that the pointer names. A pointer of another origin may lead into a member. */
static bool bound_object(uint32_t call, uint32_t object, const type_facts_t *facts, const char **error)
{
    uint32_t member = overruns_member(object);
    if (member == TREE_NONE) {
        overruns_move(facts->key);
        return true;
    }
    uint32_t whole = tree_part(object, 0U);
    return open_values_inside(tree_part(call, SIZE), tree_node(whole)->offset, tree_node(whole)->end, error);
}

static bool mark_whole(uint32_t call, uint32_t object, const char **error)
{
    uint32_t size = tree_part(call, SIZE);
    return open_values_whole(size, tree_node(object)->offset, tree_node(object)->end, error);
}

static bool mark_opaque(uint32_t call, bool copy)
{
    g_opaque_copy = g_opaque_copy || copy;
    if (g_opaque_count >= (uint32_t)VIEWS_MAX) {
        g_too_many = true;
        return true;
    }
    g_opaque[g_opaque_count++] = call;
    return true;
}

static bool check_copy(uint32_t call, const char **error)
{
    uint32_t to = peel(tree_part(call, 1U));
    uint32_t from = peel(tree_part(call, SOURCE));
    type_facts_t into = pointee(to);
    type_facts_t source = pointee(from);
    if (!bound_object(call, to, &into, error) || !bound_object(call, from, &source, error)) {
        return false;
    }
    if (into.nothing && source.nothing) {
        return mark_opaque(call, true);
    }
    if (into.nothing || source.nothing) {
        add_memory(call, into.nothing ? &source : &into, into.nothing, false);
        return mark_opaque(call, false);
    }
    into.gaps = false;
    if (type_facts_clash(&into, &source)) {
        g_report(call, REFUSE_VIEW, NULL);
        return true;
    }
    return !into.address || mark_whole(call, to, error);
}

static bool zero(uint32_t node)
{
    node = tree_skip_parens(node);
    while (node != TREE_NONE && tree_node(node)->kind == TREE_CAST) {
        node = tree_skip_parens(tree_part(node, 0U));
    }
    return node != TREE_NONE && tree_node(node)->kind == TREE_LITERAL && strcmp(tree_name(tree_node(node)->name), "0") == 0;
}

static bool check_fill(uint32_t call, const char **error)
{
    uint32_t to = peel(tree_part(call, 1U));
    type_facts_t into = pointee(to);
    bool clears = zero(tree_part(call, SOURCE));
    if (!bound_object(call, to, &into, error)) {
        return false;
    }
    if (into.nothing) {
        type_facts_t bytes = raw_bytes();
        if (!clears) {
            add_memory(call, &bytes, false, false);
        }
        return mark_opaque(call, false);
    }
    if (!clears && (into.address || into.truth || into.unclear)) {
        g_report(call, REFUSE_VIEW, NULL);
        return true;
    }
    return !into.address || mark_whole(call, to, error);
}

static bool check_bytes(uint32_t call, const char **error)
{
    for (uint32_t number = 1U; number <= (uint32_t)SOURCE; number++) {
        uint32_t object = peel(tree_part(call, number));
        type_facts_t from = pointee(object);
        if (!bound_object(call, object, &from, error)) {
            return false;
        }
        type_facts_t bytes = raw_bytes();
        if (from.nothing) {
            add_memory(call, &bytes, false, true);
        } else if (!readable(&from)) {
            g_report(call, REFUSE_VIEW, NULL);
        }
    }
    return true;
}

/* The functions for texts walk along every pointer that they get. */
static void walk_texts(uint32_t call)
{
    for (uint32_t number = 1U; tree_part(call, number) != TREE_NONE; number++) {
        uint32_t argument = tree_part(call, number);
        if (tree_node(argument)->type == TYPE_POINTER) {
            overruns_move(pointee(argument).key);
        }
    }
}

static void check_place_in_text(uint32_t call)
{
    uint32_t text = tree_skip_parens(tree_part(call, 1U));
    uint32_t inner = text != TREE_NONE && converts_place(text) ? tree_skip_parens(tree_part(text, 0U)) : text;
    bool constant = pointee(inner).constant;
    bool literal = inner != TREE_NONE && tree_node(inner)->kind == TREE_CAST && tree_node(inner)->cast == CAST_DECAY &&
                   (tree_node(tree_skip_parens(tree_part(inner, 0U)))->flags & TREE_STRING) != 0U;
    if ((constant || literal) && !stays_const(call)) {
        g_report(call, REFUSE_CONST, tree_name(tree_node(flow_callee(call))->name));
    }
}

static bool check_call(uint32_t call, const char **error)
{
    uint32_t callee = tree_part(call, 0U);
    library_kind_t kind = called_kind(call);
    uint32_t name = flow_callee_name(call);
    bool built_in = name != TREE_NONE && strncmp(tree_name(tree_node(name)->name), "__builtin_", 10U) == 0;
    if (!built_in && strstr(tree_name(tree_node(callee)->text), "()") != NULL) {
        g_report(call, REFUSE_PROTOTYPE, NULL);
        return true;
    }
    if (kind == LIBRARY_PLACE) {
        check_place_in_text(call);
    }
    if (kind == LIBRARY_BYTES) {
        return check_bytes(call, error);
    }
    if (kind == LIBRARY_COPY) {
        return check_copy(call, error);
    }
    if (kind == LIBRARY_FILL) {
        return check_fill(call, error);
    }
    if (kind != LIBRARY_UNKNOWN) {
        walk_texts(call);
    }
    return true;
}

static bool step_or_place(const tree_node_t *item)
{
    bool steps = item->kind == TREE_BINARY && item->op == OP_ARITHMETIC && item->type == TYPE_POINTER;
    return steps || item->kind == TREE_SUBSCRIPT || (item->kind == TREE_UNARY && (item->op == OP_DEREFERENCE || item->op == OP_ADDRESS));
}

/* `"abc"[index]`, `*("abc" + 1)` and `&"abc"[1]`: what the text leads to is read, or goes on as a pointer to const. */
static bool text_is_read(uint32_t node)
{
    bool place = false;
    for (;;) {
        uint32_t parent = user_of(&node);
        if (parent == TREE_NONE || (!place && stays_const(node))) {
            return parent != TREE_NONE;
        }
        const tree_node_t *item = tree_node(parent);
        if (!step_or_place(item)) {
            return place && item->kind == TREE_CAST && item->cast == CAST_READ;
        }
        place = item->kind == TREE_SUBSCRIPT || (item->kind == TREE_UNARY && item->op == OP_DEREFERENCE);
        node = parent;
    }
}

/* `char *text = "abc"`: the literal is const for the compiler, although its type does not say so. */
static void check_literal(uint32_t node)
{
    uint32_t inner = tree_skip_parens(tree_part(node, 0U));
    bool text = tree_node(node)->cast == CAST_DECAY && inner != TREE_NONE && (tree_node(inner)->flags & TREE_STRING) != 0U;
    if (text && !text_is_read(node)) {
        g_report(node, REFUSE_CONST, NULL);
    }
}

static void add_member(uint32_t node)
{
    uint32_t field = tree_node(node)->ref;
    if (field == TREE_NONE || tree_node(field)->kind != TREE_FIELD) {
        return;
    }
    uint32_t owner = tree_node(field)->parent;
    if (tree_node(owner)->kind != TREE_RECORD || (tree_node(owner)->flags & TREE_UNION) == 0U) {
        return;
    }
    uint32_t unit = tree_unit_of(field);
    view_t view = {type_facts_of(unit, tree_node(field)->text), type_facts_record(unit, owner).key, node, g_function, true, false};
    add_view(&view);
}

static void check_cast(uint32_t node)
{
    uint8_t cast = tree_node(node)->cast;
    if (cast == CAST_TO_INTEGER || cast == CAST_FROM_INTEGER) {
        g_report(node, REFUSE_ADDRESS, NULL);
    } else if (converts_place(node)) {
        check_conversion(node);
    } else {
        check_literal(node);
    }
}

/* The element of a named array is checked by itself, and an index of 0 does not move. */
static void check_move(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t base = tree_skip_parens(tree_part(node, 0U));
    if (item->kind == TREE_SUBSCRIPT) {
        bool named = base == TREE_NONE || tree_node(base)->cast == CAST_DECAY || zero(tree_part(node, 1U));
        if (!named) {
            overruns_move(pointee(base).key);
        }
        return;
    }
    bool moves = item->kind == TREE_COMPOUND_ASSIGN || (item->kind == TREE_BINARY && item->op == OP_ARITHMETIC) ||
                 (item->kind == TREE_UNARY && item->op == OP_STEP);
    if (moves && item->type == TYPE_POINTER) {
        overruns_move(pointee(node).key);
    }
}

/* `pair.cells[1]`, `*&pair.first` and an argument of `memcpy` use the member at once. */
static void check_member_address(uint32_t node)
{
    uint32_t member = overruns_member(node);
    if (member == TREE_NONE || argument_of_memory_call(node)) {
        return;
    }
    uint32_t parent = tree_node(node)->parent;
    while (parent != TREE_NONE && tree_node(parent)->kind == TREE_PAREN) {
        parent = tree_node(parent)->parent;
    }
    bool used = parent != TREE_NONE && (tree_node(parent)->kind == TREE_SUBSCRIPT ||
                                        (tree_node(parent)->kind == TREE_UNARY && tree_node(parent)->op == OP_DEREFERENCE));
    if (!used) {
        overruns_hand_out(node, member);
    }
}

bool views_check(uint32_t first, uint32_t end, views_report_t report, const char **error)
{
    g_function = first;
    g_report = report;
    for (uint32_t node = first; node < end; node++) {
        const tree_node_t *item = tree_node(node);
        check_move(node);
        check_member_address(node);
        if (item->kind == TREE_CAST) {
            check_cast(node);
        } else if (item->kind == TREE_MEMBER || item->kind == TREE_INIT_LIST) {
            add_member(node);
        } else if (item->kind == TREE_CALL && !check_call(node, error)) {
            return false;
        }
    }
    return true;
}

static bool pair_clashes(const view_t *left, const view_t *right)
{
    if (left->owner != right->owner || !type_facts_clash(&left->facts, &right->facts)) {
        return false;
    }
    if (left->owner != 0U) {
        return true;
    }
    return left->enters && (!right->enters || g_opaque_copy) && !only_looks(&left->facts, &right->facts, right->reads_only);
}

static bool finish_opaque(const char **error)
{
    bool address = false;
    for (uint32_t idx = 0U; idx < g_view_count; idx++) {
        address = address || (g_views[idx].owner == 0U && g_views[idx].facts.address);
    }
    for (uint32_t idx = 0U; address && idx < g_opaque_count; idx++) {
        if (!open_values_whole(tree_part(g_opaque[idx], SIZE), 0U, 0U, error)) {
            return false;
        }
    }
    return true;
}

/* The one that leaves as another type than an earlier one entered. */
static bool report_first(views_report_t report)
{
    for (uint32_t left = 0U; left < g_view_count; left++) {
        for (uint32_t right = 0U; right < g_view_count; right++) {
            if (left != right && pair_clashes(&g_views[left], &g_views[right])) {
                report(g_views[right].node, g_views[left].owner == 0U ? REFUSE_VIEW : REFUSE_UNION, NULL);
                return true;
            }
        }
    }
    return false;
}

static bool clashes_with_any(uint32_t view)
{
    for (uint32_t other = 0U; other < g_view_count; other++) {
        if (other != view && (pair_clashes(&g_views[view], &g_views[other]) || pair_clashes(&g_views[other], &g_views[view]))) {
            return true;
        }
    }
    return false;
}

/* Both sides of every pair. */
static void report_every(views_report_t report)
{
    for (uint32_t view = 0U; view < g_view_count; view++) {
        if (clashes_with_any(view)) {
            report(g_views[view].node, g_views[view].owner == 0U ? REFUSE_VIEW : REFUSE_UNION, NULL);
        }
    }
}

bool views_finish(views_report_t report, const char **error)
{
    if (g_too_many) {
        *error = "too many types of memory for the checks of memory";
        return false;
    }
    if (promise_refusal_visited()) {
        report_every(report);
    } else if (report_first(report)) {
        return true;
    }
    return overruns_finish(report, error) && finish_opaque(error);
}
