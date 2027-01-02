#include "flow.h"

#include "objects.h"

#include <string.h>

enum { FUNCTIONS_MAX = 1U << 16, DEFINED_MAX = 1U << 13, ROUNDS_MAX = 200 };

typedef struct {
    uint32_t definition;
    bool user;
    bool pure;
    uint32_t summary;
} function_t;

static function_t g_functions[FUNCTIONS_MAX];
static uint32_t g_function_count;
static effects_t g_summaries[DEFINED_MAX];
static uint32_t g_summary_count;
static flow_report_t g_report;

static void walk(uint32_t node, effects_t *out);

static void report(uint32_t node, bool unknown)
{
    if (g_report != NULL) {
        g_report(node, unknown);
    }
}

static void join(effects_t *out, const effects_t *more)
{
    effect_join(&out->reads, &more->reads);
    effect_join(&out->writes, &more->writes);
}

static void touch(effects_t *out, uint32_t object, bool called)
{
    effect_item_t item = effect_plain(object);
    item.called = called;
    effect_add(&out->reads, item);
    effect_add(&out->writes, item);
}

static void walk_all(uint32_t node, effects_t *out)
{
    for (uint32_t child = tree_node(node)->first; child != TREE_NONE; child = tree_node(child)->next) {
        if (tree_node(child)->kind != TREE_IGNORED) {
            walk(child, out);
        }
    }
}

/* C leaves the order of these parts open. */
static void walk_unordered(uint32_t node, effects_t *out)
{
    effects_t before = {0};
    for (uint32_t child = tree_node(node)->first; child != TREE_NONE; child = tree_node(child)->next) {
        if (tree_node(child)->kind == TREE_IGNORED) {
            continue;
        }
        effects_t part = {0};
        walk(child, &part);
        if (effects_conflict(&before, &part)) {
            report(node, false);
        }
        join(&before, &part);
    }
    join(out, &before);
}

/* The store itself comes last for the prover and for the compiler. */
static void walk_assignment(uint32_t node, effects_t *out)
{
    uint32_t target = tree_part(node, 0U);
    effects_t left = {0};
    effects_t right = {0};
    effects_t store = {0};
    walk(target, &left);
    walk(tree_part(node, 1U), &right);
    objects_of_place(target, &store.writes);
    if (tree_node(node)->kind == TREE_COMPOUND_ASSIGN) {
        effect_join(&left.reads, &store.writes);
    }
    if (effects_conflict(&left, &right)) {
        report(node, false);
    }
    join(out, &left);
    join(out, &right);
    join(out, &store);
}

static void walk_cast(uint32_t node, effects_t *out)
{
    uint32_t inner = tree_part(node, 0U);
    if (inner == TREE_NONE) {
        return;
    }
    walk(inner, out);
    if (tree_node(node)->cast == CAST_READ && !objects_fresh(inner)) {
        objects_of_place(inner, &out->reads);
    }
}

static void walk_step(uint32_t node, effects_t *out)
{
    walk_all(node, out);
    if (tree_node(node)->op == OP_STEP) {
        objects_of_place(tree_part(node, 0U), &out->reads);
        objects_of_place(tree_part(node, 0U), &out->writes);
    }
}

uint32_t flow_callee_name(uint32_t node)
{
    node = tree_skip_parens(tree_part(node, 0U));
    while (node != TREE_NONE && (tree_node(node)->kind == TREE_CAST || tree_node(node)->kind == TREE_PAREN)) {
        node = tree_part(node, 0U);
    }
    return node == TREE_NONE || tree_node(node)->kind != TREE_NAME ? TREE_NONE : node;
}

uint32_t flow_callee(uint32_t node)
{
    uint32_t name = flow_callee_name(node);
    uint32_t declaration = name == TREE_NONE ? TREE_NONE : tree_node(name)->ref;
    return declaration != TREE_NONE && tree_node(declaration)->kind == TREE_FUNCTION ? declaration : TREE_NONE;
}

static uint32_t called_function(uint32_t node)
{
    uint32_t declaration = flow_callee(node);
    return declaration == TREE_NONE ? TREE_NONE : tree_node(declaration)->ref;
}

static void add_argument(effect_set_t *out, effect_item_t item, uint32_t argument)
{
    effect_set_t targets = {0};
    objects_of_pointer(argument, &targets);
    uint32_t number = item.object - (uint32_t)OBJECT_PARAMETER;
    bool own_member = item.via != TREE_NONE && object_steady_parameter(item.via) == number;
    for (uint32_t idx = 0U; idx < targets.count; idx++) {
        effect_item_t target = targets.items[idx];
        if (!own_member) {
            target = effect_plain(target.object);
        } else if (target.member == TREE_NONE && target.via != TREE_NONE) {
            target.member = item.member;
            target.via = item.member == TREE_NONE ? TREE_NONE : target.via;
        }
        target.called = true;
        effect_add(out, target);
    }
}

static bool is_argument(uint32_t object)
{
    return object >= (uint32_t)OBJECT_PARAMETER && object < (uint32_t)OBJECT_VARIABLE;
}

/* The effects of a function with a body, seen from one call of it. */
static void add_called(uint32_t node, const effect_set_t *inner, effect_set_t *out)
{
    for (uint32_t idx = 0U; idx < inner->count; idx++) {
        effect_item_t item = inner->items[idx];
        item.called = true;
        if (!is_argument(item.object)) {
            effect_add(out, item);
            continue;
        }
        uint32_t argument = tree_part(node, item.object - (uint32_t)OBJECT_PARAMETER + 1U);
        if (argument == TREE_NONE) {
            effect_add(out, effect_plain(OBJECT_EVERY));
        } else {
            add_argument(out, item, argument);
        }
    }
}

/* A function of the C library: it changes what its pointers to non-const lead to, and, unless it is `quiet`, hidden state. */
static void add_library(uint32_t node, bool quiet, effects_t *out)
{
    uint32_t argument = TREE_NONE;
    for (uint32_t number = 1U; (argument = tree_part(node, number)) != TREE_NONE; number++) {
        if (tree_node(argument)->type != TYPE_POINTER) {
            continue;
        }
        effect_item_t item = effect_plain(OBJECT_PARAMETER);
        add_argument(&out->reads, item, argument);
        if ((tree_node(argument)->flags & TREE_POINTEE_CONST) == 0U) {
            add_argument(&out->writes, item, argument);
        }
    }
    if (!quiet) {
        touch(out, OBJECT_LIBRARY, true);
    }
}

static bool takes_function(uint32_t node)
{
    uint32_t argument = TREE_NONE;
    for (uint32_t number = 1U; (argument = tree_part(node, number)) != TREE_NONE; number++) {
        uint32_t inner = tree_skip_parens(argument);
        while (inner != TREE_NONE && tree_node(inner)->kind == TREE_CAST) {
            inner = tree_skip_parens(tree_part(inner, 0U));
        }
        if (inner != TREE_NONE && tree_node(inner)->type == TYPE_FUNCTION) {
            return true;
        }
    }
    return false;
}

static bool is_builtin(uint32_t function)
{
    const char *name = tree_name(tree_node(g_functions[function].definition)->name);
    return strncmp(name, "__builtin_", 10U) == 0;
}

static void walk_call(uint32_t node, effects_t *out)
{
    walk_unordered(node, out);
    uint32_t index = called_function(node);
    const function_t *function = index == TREE_NONE ? NULL : &g_functions[index];
    if (function != NULL && function->summary != TREE_NONE) {
        add_called(node, &g_summaries[function->summary].reads, &out->reads);
        add_called(node, &g_summaries[function->summary].writes, &out->writes);
    } else if (function != NULL && !function->user && !takes_function(node)) {
        add_library(node, function->pure || is_builtin(index), out);
    } else {
        touch(out, OBJECT_WORLD, true);
    }
}

static void walk_binary(uint32_t node, effects_t *out)
{
    uint8_t operation = tree_node(node)->op;
    if (operation == OP_ASSIGN) {
        walk_assignment(node, out);
    } else if (operation == OP_LOGICAL || operation == OP_COMMA) {
        walk_all(node, out);
    } else {
        walk_unordered(node, out);
    }
}

static void walk(uint32_t node, effects_t *out)
{
    switch ((tree_kind_t)tree_node(node)->kind) {
    case TREE_BINARY:
        walk_binary(node, out);
        break;
    case TREE_COMPOUND_ASSIGN:
        walk_assignment(node, out);
        break;
    case TREE_CALL:
        walk_call(node, out);
        break;
    case TREE_SUBSCRIPT:
    case TREE_INIT_LIST:
        walk_unordered(node, out);
        break;
    case TREE_CAST:
        walk_cast(node, out);
        break;
    case TREE_UNARY:
        walk_step(node, out);
        break;
    case TREE_NAME:
    case TREE_LITERAL:
    case TREE_IGNORED:
    case TREE_RECORD:
    case TREE_TYPE_NAME:
    case TREE_FIELD:
    case TREE_FUNCTION:
    case TREE_PARAMETER:
        break;
    case TREE_UNKNOWN:
        report(node, true);
        touch(out, OBJECT_EVERY, false);
        break;
    default:
        walk_all(node, out);
        break;
    }
}

void flow_effects(uint32_t node, effects_t *out, flow_report_t report_to)
{
    g_report = report_to;
    walk(node, out);
    g_report = NULL;
}

static bool link_function(uint32_t node, uint32_t unit, const char **error)
{
    tree_node_t *declaration = tree_node(node);
    uint32_t *own = linkage_slot(declaration->name, unit, true);
    bool internal = (declaration->flags & TREE_STATIC) != 0U || (own != NULL && *own != TREE_NONE);
    uint32_t *slot = internal ? own : linkage_slot(declaration->name, TREE_NONE, true);
    if (slot == NULL || (*slot == TREE_NONE && g_function_count >= (uint32_t)FUNCTIONS_MAX)) {
        *error = "too many functions for the order check";
        return false;
    }
    if (*slot == TREE_NONE) {
        *slot = g_function_count++;
        function_t fresh = {node, false, false, TREE_NONE};
        g_functions[*slot] = fresh;
    }
    function_t *function = &g_functions[*slot];
    function->user = function->user || (declaration->flags & TREE_USER) != 0U;
    function->pure = function->pure || (declaration->flags & TREE_PURE) != 0U;
    declaration->ref = *slot;
    if ((declaration->flags & TREE_BODY) == 0U || function->summary != TREE_NONE) {
        return true;
    }
    if (g_summary_count >= (uint32_t)DEFINED_MAX) {
        *error = "too many functions with a body for the order check";
        return false;
    }
    function->definition = node;
    function->summary = g_summary_count;
    memset(&g_summaries[g_summary_count++], 0, sizeof g_summaries[0]);
    return true;
}

static bool link_functions(const char **error)
{
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        uint32_t end = tree_unit_end(unit);
        for (uint32_t node = tree_unit(unit)->first; node < end; node++) {
            if (tree_node(node)->kind == TREE_FUNCTION && !link_function(node, unit, error)) {
                return false;
            }
        }
    }
    return true;
}

static uint32_t kept_via(uint32_t via)
{
    return via != TREE_NONE && object_automatic(via) && object_steady_parameter(via) == PARAMETERS_MAX ? TREE_NONE : via;
}

/* What of the effects of a body a caller can see. */
static bool keep_outside(effect_set_t *out, const effect_set_t *inner)
{
    effect_set_t before = *out;
    for (uint32_t idx = 0U; idx < inner->count; idx++) {
        effect_item_t item = inner->items[idx];
        if (object_automatic(item.object)) {
            continue;
        }
        item.called = false;
        item.via = kept_via(item.via);
        item.member = item.via == TREE_NONE ? TREE_NONE : item.member;
        effect_add(out, item);
    }
    return before.count != out->count || (out->count > 0U && before.items[0].object != out->items[0].object);
}

static bool summarise(const function_t *function)
{
    effects_t body = {0};
    walk_all(function->definition, &body);
    effects_t *summary = &g_summaries[function->summary];
    bool more = keep_outside(&summary->reads, &body.reads);
    return keep_outside(&summary->writes, &body.writes) || more;
}

bool flow_collect(const char **error)
{
    g_function_count = 0U;
    g_summary_count = 0U;
    g_report = NULL;
    if (!link_functions(error)) {
        return false;
    }
    for (uint32_t round = 0U; round < (uint32_t)ROUNDS_MAX; round++) {
        bool more = false;
        for (uint32_t index = 0U; index < g_function_count; index++) {
            more = (g_functions[index].summary != TREE_NONE && summarise(&g_functions[index])) || more;
        }
        if (!more) {
            return true;
        }
    }
    *error = "the calls of the program are too entangled for the order check";
    return false;
}

static uint32_t summary_of(uint32_t definition)
{
    const tree_node_t *node = tree_node(definition);
    return node->kind != TREE_FUNCTION || node->ref == TREE_NONE ? TREE_NONE : g_functions[node->ref].summary;
}

bool flow_changes_outside(uint32_t definition)
{
    uint32_t summary = summary_of(definition);
    return summary == TREE_NONE || g_summaries[summary].writes.count > 0U;
}

bool flow_reads_outside(uint32_t definition)
{
    uint32_t summary = summary_of(definition);
    if (summary == TREE_NONE) {
        return true;
    }
    const effect_set_t *reads = &g_summaries[summary].reads;
    for (uint32_t index = 0U; index < reads->count; index++) {
        if (!is_argument(reads->items[index].object)) {
            return true;
        }
    }
    return false;
}

uint32_t flow_definition(uint32_t declaration)
{
    const tree_node_t *node = tree_node(declaration);
    if (node->kind != TREE_FUNCTION || node->ref == TREE_NONE || g_functions[node->ref].summary == TREE_NONE) {
        return TREE_NONE;
    }
    return g_functions[node->ref].definition;
}
