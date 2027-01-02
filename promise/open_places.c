#include "open_places.h"

#include "flow.h"
#include "objects.h"
#include "text_marks.h"
#include "tree.h"

#include <string.h>

enum { CHOICES_MAX = 24 };

static uint32_t parent_of(uint32_t node)
{
    uint32_t parent = tree_node(node)->parent;
    while (parent != TREE_NONE && tree_node(parent)->kind == TREE_PAREN) {
        parent = tree_node(parent)->parent;
    }
    return parent;
}

static bool dereference(uint32_t node)
{
    return tree_node(node)->kind == TREE_UNARY && tree_node(node)->op == OP_DEREFERENCE;
}

static bool arrow(uint32_t node)
{
    return tree_node(node)->kind == TREE_MEMBER && (tree_node(node)->flags & TREE_ARROW) != 0U;
}

/* The expression around a place that names a part of it, or TREE_NONE. */
static uint32_t larger_place(uint32_t parent)
{
    if (tree_node(parent)->kind == TREE_MEMBER) {
        return arrow(parent) ? TREE_NONE : parent;
    }
    if (tree_node(parent)->kind != TREE_CAST || tree_node(parent)->cast != CAST_DECAY) {
        return TREE_NONE;
    }
    uint32_t user = parent_of(parent);
    bool element = user != TREE_NONE && (tree_node(user)->kind == TREE_SUBSCRIPT || dereference(user));
    return element ? user : TREE_NONE;
}

/* The program reads or writes the place at once, and there the prover checks the pointer itself. */
static bool used_at_once(uint32_t node)
{
    for (;;) {
        uint32_t parent = parent_of(node);
        if (parent == TREE_NONE) {
            return false;
        }
        const tree_node_t *item = tree_node(parent);
        bool stores = (item->kind == TREE_BINARY && item->op == OP_ASSIGN) || item->kind == TREE_COMPOUND_ASSIGN ||
                      (item->kind == TREE_UNARY && item->op == OP_STEP);
        if (stores || (item->kind == TREE_CAST && item->cast == CAST_READ)) {
            return true;
        }
        node = larger_place(parent);
        if (node == TREE_NONE) {
            return false;
        }
    }
}

/* An array with a known number of elements, and the brackets stand behind it. */
static bool counted_array(uint32_t base)
{
    const tree_node_t *item = tree_node(base);
    const char *type = item->kind == TREE_CAST && item->cast == CAST_DECAY ? tree_name(tree_node(tree_part(base, 0U))->text) : "";
    const char *count = strchr(type, '[');
    return count != NULL && count[1] >= '1' && count[1] <= '9' && strchr(type, '(') == NULL;
}

/* `&cells[at]` is `&*(cells + at)` in C, and the prover checks the sum. It does not know where an array inside an object ends. */
static bool mark_step(uint32_t node, const char *check, const char **error)
{
    const tree_node_t *item = tree_node(node);
    uint32_t base = tree_part(node, 0U);
    uint32_t index = tree_part(node, 1U);
    text_change_t open = text_marks_at(node, item->offset, "(*(");
    if (!text_patch_open(&open, error) || !text_marks_sign(node, item->end - 1U, ")))", error) ||
        !text_marks_sign(node, tree_node(base)->end, " + (", error)) {
        return false;
    }
    if (!counted_array(base)) {
        return true;
    }
    text_change_t element = text_marks_at(index, tree_node(index)->offset, check);
    text_frame_t room = {"), sizeof(", ")"};
    text_frame_t size = {", sizeof(", "))"};
    return text_patch_open(&element, error) && text_marks_copy_after(index, node, size, error) &&
           text_marks_copy_after(index, base, room, error);
}

/* The prover looks at a pointer only when something is read through it, and not for `&item->name`. */
static bool mark_held(uint32_t pointer, const char **error)
{
    text_frame_t type = {"((__typeof__(&*(", ")))__gate_held(("};
    text_frame_t size = {"), sizeof(*(", "))))"};
    return text_marks_copy_before(pointer, pointer, type, error) && text_marks_copy_after(pointer, pointer, size, error);
}

/* The same for an element with a part of its own, and for a row that goes on as a pointer: one behind the last is not enough. */
static bool mark_element(uint32_t node, const char **error)
{
    text_frame_t type = {"(*(__typeof__(&(", ")))__gate_held(&"};
    text_frame_t size = {", sizeof(", ")))"};
    return text_marks_copy_before(node, node, type, error) && text_marks_copy_after(node, node, size, error) &&
           mark_step(node, "__gate_element((", error);
}

static bool address_only(uint32_t node)
{
    uint32_t parent = parent_of(node);
    return parent != TREE_NONE && tree_node(parent)->kind == TREE_UNARY && tree_node(parent)->op == OP_ADDRESS;
}

static bool mark_place(uint32_t node, const char **error)
{
    if (used_at_once(node)) {
        return true;
    }
    if (tree_node(node)->kind == TREE_SUBSCRIPT) {
        return address_only(node) ? mark_step(node, "__gate_behind((", error) : mark_element(node, error);
    }
    uint32_t pointer = tree_part(node, 0U);
    uint32_t parent = parent_of(node);
    bool taken_back = dereference(node) && parent != TREE_NONE && tree_node(parent)->kind == TREE_UNARY;
    bool function = strstr(tree_name(tree_node(pointer)->text), ")(") != NULL;
    return taken_back || function || mark_held(pointer, error);
}

static bool changes_nothing(uint32_t node)
{
    uint32_t end = tree_end(node);
    for (uint32_t inner = node; inner < end; inner++) {
        const tree_node_t *item = tree_node(inner);
        bool changes = item->kind == TREE_CALL || item->kind == TREE_COMPOUND_ASSIGN || item->kind == TREE_UNKNOWN ||
                       (item->kind == TREE_BINARY && item->op == OP_ASSIGN) || (item->kind == TREE_UNARY && item->op == OP_STEP);
        if (changes) {
            return false;
        }
    }
    return true;
}

/* A table of constant functions stays in its place, so that the prover still finds the functions that it holds. */
static bool mark_callee(uint32_t call, const char **error)
{
    uint32_t name = flow_callee_name(call);
    uint32_t callee = tree_part(call, 0U);
    bool direct = name != TREE_NONE && (tree_node(name)->ref == TREE_NONE || tree_node(tree_node(name)->ref)->kind == TREE_FUNCTION);
    if (direct) {
        return true;
    }
    text_change_t close = text_marks_at(callee, tree_node(callee)->end, ")");
    text_frame_t frame = {"(__gate_known((", ") != 0), "};
    if (!changes_nothing(callee)) {
        close.before = "); __gate_known(__gate_go != 0); __gate_go; })";
        frame.before = "({ __typeof__(&*(";
        frame.after = ")) __gate_go = (";
    }
    return text_marks_copy_before(callee, callee, frame, error) && text_patch_close(&close, error);
}

static bool subtracts_pointers(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_BINARY && item->op == OP_ARITHMETIC && item->sign == '-' &&
           tree_node(tree_part(node, 0U))->type == TYPE_POINTER && tree_node(tree_part(node, 1U))->type == TYPE_POINTER;
}

static bool mark_distance(uint32_t node, const char **error)
{
    uint32_t left = tree_part(node, 0U);
    text_change_t open = text_marks_at(node, tree_node(node)->offset, "__gate_distance(");
    text_frame_t size = {", sizeof(*(", ")))"};
    return text_patch_open(&open, error) && text_marks_copy_after(node, left, size, error) &&
           text_marks_sign(node, tree_node(left)->end, ", ", error);
}

static bool assigns_record(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_BINARY && item->op == OP_ASSIGN && item->type == TYPE_RECORD;
}

/* The value of a struct comes from one of these: the parts of a choice, the last part of a comma. */
typedef struct {
    uint32_t nodes[CHOICES_MAX];
    uint32_t count;
    bool full;
} sources_t;

static void add_source(sources_t *sources, uint32_t node)
{
    if (sources->count >= (uint32_t)CHOICES_MAX) {
        sources->full = true;
        return;
    }
    sources->nodes[sources->count++] = node;
}

static void find_sources(uint32_t value, sources_t *sources)
{
    add_source(sources, value);
    for (uint32_t idx = 0U; idx < sources->count;) {
        uint32_t node = sources->nodes[idx];
        const tree_node_t *item = tree_node(node);
        if (item->kind == TREE_PAREN || item->kind == TREE_CAST) {
            sources->nodes[idx] = tree_part(node, 0U);
        } else if (item->kind == TREE_CONDITIONAL) {
            sources->nodes[idx] = tree_part(node, 1U);
            add_source(sources, tree_part(node, 2U));
        } else if (item->kind == TREE_BINARY && item->op == OP_COMMA) {
            sources->nodes[idx] = tree_part(node, 1U);
        } else {
            idx++;
        }
    }
}

bool open_places_chain(uint32_t assignment)
{
    sources_t sources = {{0U}, 0U, false};
    if (!assigns_record(assignment)) {
        return false;
    }
    find_sources(tree_part(assignment, 1U), &sources);
    for (uint32_t idx = 0U; idx < sources.count; idx++) {
        if (assigns_record(sources.nodes[idx])) {
            return true;
        }
    }
    return sources.full;
}

/* The object has an address: it is not the value that a function returned, nor a part of it. */
static bool has_address(uint32_t node)
{
    while (tree_node(node)->kind == TREE_MEMBER && !arrow(node)) {
        node = tree_skip_parens(tree_part(node, 0U));
    }
    return tree_node(node)->kind == TREE_NAME || tree_node(node)->kind == TREE_SUBSCRIPT || arrow(node) || dereference(node);
}

static bool mark_source(uint32_t node, const char **error)
{
    text_frame_t type = {"(*(__typeof__(&(", ")))__gate_apart(__gate_to, &("};
    text_frame_t size = {"), sizeof(", ")))"};
    return !has_address(node) || (text_marks_copy_before(node, node, type, error) && text_marks_copy_after(node, node, size, error));
}

static bool mark_copy(uint32_t node, const char **error)
{
    uint32_t target = tree_part(node, 0U);
    sources_t sources = {{0U}, 0U, false};
    find_sources(tree_part(node, 1U), &sources);
    bool whole = tree_node(tree_skip_parens(target))->kind == TREE_NAME;
    for (uint32_t idx = 0U; idx < sources.count; idx++) {
        whole = whole && (tree_node(sources.nodes[idx])->kind == TREE_NAME || !has_address(sources.nodes[idx]));
    }
    if (whole) {
        return true;
    }
    text_change_t close = text_marks_at(node, tree_node(node)->end, "; })");
    text_frame_t type = {"({ __typeof__(&(", ")) __gate_to = &("};
    if (!text_marks_copy_before(node, target, type, error) || !text_patch_close(&close, error) ||
        !text_marks_sign(node, tree_node(target)->end, "); *__gate_to = ", error)) {
        return false;
    }
    for (uint32_t idx = 0U; idx < sources.count; idx++) {
        if (!mark_source(sources.nodes[idx], error)) {
            return false;
        }
    }
    return true;
}

bool open_places_mark(uint32_t node, const char **error)
{
    const tree_node_t *item = tree_node(node);
    if (item->kind == TREE_CALL) {
        return mark_callee(node, error);
    }
    if (item->kind == TREE_SUBSCRIPT || arrow(node) || dereference(node)) {
        return mark_place(node, error);
    }
    if (subtracts_pointers(node)) {
        return mark_distance(node, error);
    }
    return !assigns_record(node) || mark_copy(node, error);
}
