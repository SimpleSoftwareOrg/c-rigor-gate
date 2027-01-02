#include "lifetimes.h"

#include "objects.h"
#include "tree.h"
#include "type_facts.h"

bool lifetimes_jump(uint32_t first, uint32_t end)
{
    for (uint32_t node = first; node < end; node++) {
        if ((tree_node(node)->flags & TREE_JUMP) != 0U) {
            return true;
        }
    }
    return false;
}

/* `pair = (struct pair){1, 2}` copies the value and forgets the object. */
static bool only_copied(uint32_t literal)
{
    uint32_t parent = tree_node(literal)->parent;
    while (parent != TREE_NONE && tree_node(parent)->kind == TREE_PAREN) {
        parent = tree_node(parent)->parent;
    }
    return parent != TREE_NONE && tree_node(parent)->kind == TREE_CAST && tree_node(parent)->cast == CAST_READ;
}

/* The body of a loop is a block of its own: an object in it begins again each time. */
static bool in_loop_head(uint32_t node)
{
    for (uint32_t parent = tree_node(node)->parent; parent != TREE_NONE; parent = tree_node(parent)->parent) {
        const tree_node_t *loop = tree_node(parent);
        if ((loop->flags & TREE_LOOP) != 0U) {
            bool first = loop->first == node;
            bool last = tree_node(node)->next == TREE_NONE;
            bool body = loop->sign == 'd' ? first : last;
            return !body && !(first && loop->sign == 'f');
        }
        if (loop->kind == TREE_BLOCK || loop->kind == TREE_FUNCTION) {
            return false;
        }
        node = parent;
    }
    return false;
}

bool lifetimes_literal(uint32_t node, bool jumps)
{
    return tree_node(node)->kind == TREE_COMPOUND_LITERAL && !only_copied(node) && (jumps || in_loop_head(node));
}

static bool inside_function(uint32_t node)
{
    while (node != TREE_NONE && tree_node(node)->kind != TREE_FUNCTION) {
        node = tree_node(node)->parent;
    }
    return node != TREE_NONE;
}

bool lifetimes_lasting_literal(uint32_t node)
{
    return tree_node(node)->kind == TREE_COMPOUND_LITERAL && !inside_function(node) && !type_facts_object(node).constant;
}

static bool lasts(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_VARIABLE && ((item->flags & (TREE_FILE_SCOPE | TREE_STATIC | TREE_EXTERN)) != 0U);
}

uint32_t lifetimes_frozen(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t object = item->kind == TREE_NAME && item->ref != TREE_NONE ? item->ref : node;
    if (!lasts(object)) {
        return TREE_NONE;
    }
    type_facts_t facts = type_facts_object(object);
    return !facts.constant && (facts.frozen || facts.unclear) ? object : TREE_NONE;
}
