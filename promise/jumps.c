#include "jumps.h"

#include "objects.h"
#include "tree.h"

#include <string.h>

static bool is(uint32_t node, const char *word)
{
    return tree_node(node)->kind == TREE_STATEMENT && strcmp(tree_name(tree_node(node)->word), word) == 0;
}

static bool is_choice(uint32_t node)
{
    return is(node, "CaseStmt") || is(node, "DefaultStmt");
}

static uint32_t last_part(uint32_t node)
{
    uint32_t last = TREE_NONE;
    for (uint32_t part = tree_node(node)->first; part != TREE_NONE; part = tree_node(part)->next) {
        last = part;
    }
    return last;
}

/* A declaration behind a label belongs to the block around the label. */
static bool declares(uint32_t statement)
{
    while (statement != TREE_NONE && (is_choice(statement) || is(statement, "LabelStmt") || is(statement, "AttributedStmt"))) {
        statement = last_part(statement);
    }
    uint32_t part = statement != TREE_NONE && is(statement, "DeclStmt") ? tree_node(statement)->first : TREE_NONE;
    while (part != TREE_NONE && (tree_node(part)->kind != TREE_VARIABLE || (tree_node(part)->flags & (TREE_STATIC | TREE_EXTERN)) != 0U)) {
        part = tree_node(part)->next;
    }
    return part != TREE_NONE;
}

/* A variable whose scope holds the label, and not the place of the jump. */
static bool passes(uint32_t from, uint32_t label)
{
    for (uint32_t inner = label; tree_node(inner)->kind != TREE_FUNCTION && tree_node(inner)->parent != TREE_NONE; inner = tree_node(inner)->parent) {
        uint32_t around = tree_node(inner)->parent;
        for (uint32_t part = tree_node(around)->first; part != TREE_NONE && part != inner; part = tree_node(part)->next) {
            bool known = from > part && from < tree_end(around);
            if (!known && declares(part)) {
                return true;
            }
        }
    }
    return false;
}

static uint32_t switch_of(uint32_t node)
{
    while (node != TREE_NONE && !is(node, "SwitchStmt")) {
        node = tree_node(node)->parent;
    }
    return node;
}

static uint32_t function_of(uint32_t node)
{
    while (node != TREE_NONE && tree_node(node)->kind != TREE_FUNCTION) {
        node = tree_node(node)->parent;
    }
    return node;
}

static uint32_t label_of(uint32_t jump)
{
    uint32_t function = function_of(jump);
    uint32_t end = function == TREE_NONE ? 0U : tree_end(function);
    for (uint32_t node = function; node < end; node++) {
        if (is(node, "LabelStmt") && tree_node(node)->act != TREE_NONE && tree_node(node)->act == tree_node(jump)->act) {
            return node;
        }
    }
    return TREE_NONE;
}

bool jumps_past(uint32_t node)
{
    bool jump = (tree_node(node)->flags & TREE_JUMP) != 0U;
    if (!jump && !is_choice(node)) {
        return false;
    }
    uint32_t from = jump ? node : switch_of(node);
    uint32_t label = jump ? label_of(node) : node;
    return from == TREE_NONE || label == TREE_NONE || passes(from, label);
}
