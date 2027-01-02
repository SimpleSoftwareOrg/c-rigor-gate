/* What a binding asks of the functions of a promise, read from the syntax tree.
 * `requires` only asks. The check of a caller begins behind its own `requires`, and a product never runs one: if it changed anything or stopped
 * the program, the check would go on with what the program does not have. When it reads data that can change, a call and the function that it
 * enters may ask about two different values.
 * `run` gives each value without a step between whole and floating numbers: -0.0 and 0.0 are equal, and only one of them comes from a whole number. */
#include "callers.h"

#include "flow.h"
#include "objects.h"
#include "tree.h"

#include <stdio.h>
#include <string.h>

enum { REACHED_MAX = 256 };

static char g_part_name[PROMISE_NAME_MAX + 16U];
static uint32_t g_reached[REACHED_MAX];
static uint32_t g_reached_count;

static uint32_t part_of(const callers_promise_t *promise, const char *part)
{
    (void)snprintf(g_part_name, sizeof g_part_name, "%s_%s", promise->name, part);
    for (uint32_t node = tree_node(tree_unit(promise->file_index)->first)->first; node != TREE_NONE; node = tree_node(node)->next) {
        const tree_node_t *item = tree_node(node);
        if (item->kind == TREE_FUNCTION && (item->flags & TREE_BODY) != 0U && strcmp(tree_name(item->name), g_part_name) == 0) {
            return node;
        }
    }
    return TREE_NONE;
}

/* False when the list is full. */
static bool reach(uint32_t definition)
{
    for (uint32_t index = 0U; index < g_reached_count; index++) {
        if (g_reached[index] == definition) {
            return true;
        }
    }
    if (g_reached_count >= (uint32_t)REACHED_MAX) {
        return false;
    }
    g_reached[g_reached_count++] = definition;
    return true;
}

static bool is_changeable(const tree_node_t *declaration)
{
    bool lasts = (declaration->flags & (TREE_FILE_SCOPE | TREE_STATIC | TREE_EXTERN)) != 0U;
    return declaration->kind == TREE_VARIABLE && lasts && (declaration->flags & TREE_CONST) == 0U;
}

/* Whether a function names data that can change, or `g_reached` has no place for a function that it names. */
static bool names_state(uint32_t definition)
{
    uint32_t end = tree_end(definition);
    for (uint32_t node = definition; node < end; node++) {
        uint32_t declaration = tree_node(node)->kind == TREE_NAME ? tree_node(node)->ref : TREE_NONE;
        if (declaration == TREE_NONE) {
            continue;
        }
        uint32_t body = tree_node(declaration)->kind == TREE_FUNCTION ? flow_definition(declaration) : TREE_NONE;
        if (is_changeable(tree_node(declaration)) || (body != TREE_NONE && !reach(body))) {
            return true;
        }
    }
    return false;
}

static bool depends_on_state(uint32_t asked)
{
    g_reached_count = 0U;
    (void)reach(asked);
    for (uint32_t index = 0U; index < g_reached_count; index++) {
        if (names_state(g_reached[index])) {
            return true;
        }
    }
    return flow_reads_outside(asked);
}

static bool mixes_numbers(uint32_t cast)
{
    uint32_t inner = tree_part(cast, 0U);
    uint8_t to = tree_node(cast)->type;
    uint8_t from = inner == TREE_NONE ? (uint8_t)TYPE_UNKNOWN : tree_node(inner)->type;
    return to == TYPE_UNKNOWN || from == TYPE_UNKNOWN || (to == TYPE_FLOATING) != (from == TYPE_FLOATING);
}

static bool gives_values_whole(uint32_t run)
{
    uint32_t end = tree_end(run);
    uint32_t call = run;
    while (call < end && tree_node(call)->kind != TREE_CALL) {
        call++;
    }
    uint32_t behind = call < end ? tree_end(call) : call;
    for (uint32_t node = call; node < behind; node++) {
        if (tree_node(node)->kind == TREE_CAST && mixes_numbers(node)) {
            return false;
        }
    }
    return call < end;
}

void callers_requires_judge(void)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        callers_promise_t *promise = &context->promises[index];
        uint32_t asked = part_of(promise, "requires");
        uint32_t run = part_of(promise, "run");
        bool fits = asked != TREE_NONE && run != TREE_NONE && !flow_changes_outside(asked) && gives_values_whole(run);
        promise->reads_state = promise->binding.valid && fits && depends_on_state(asked);
        promise->binding.valid = promise->binding.valid && fits && !promise->reads_state;
    }
}
