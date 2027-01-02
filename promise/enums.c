#include "enums.h"

#include "objects.h"
#include "tree.h"

static uint32_t strip_implicit(uint32_t node)
{
    for (;;) {
        node = tree_skip_parens(node);
        if (node == TREE_NONE || tree_node(node)->kind != TREE_CAST || (tree_node(node)->flags & TREE_IMPLICIT) == 0U ||
            tree_node(node)->cast != CAST_INTEGRAL) {
            return node;
        }
        node = tree_part(node, 0U);
    }
}

static bool choice_of_enum(uint32_t node);

static tree_type_t own_type(uint32_t node)
{
    if (choice_of_enum(node)) {
        return TYPE_ENUM;
    }
    node = strip_implicit(node);
    return node == TREE_NONE ? TYPE_UNKNOWN : (tree_type_t)tree_node(node)->type;
}

/* An enum without negative constants, which the compiler turns into an unsigned int. */
static bool unsigned_enum(uint32_t node)
{
    tree_type_t type = own_type(node);
    uint32_t outer = tree_skip_parens(node);
    return (type == TYPE_ENUM || type == TYPE_UNKNOWN) && outer != TREE_NONE && tree_node(outer)->type != TYPE_INT &&
           tree_node(outer)->type != TYPE_FLOATING;
}

static bool signed_number(uint32_t node)
{
    tree_type_t type = own_type(node);
    return type == TYPE_SMALL || type == TYPE_INT || type == TYPE_ENUM || type == TYPE_UNKNOWN;
}

static bool mixed(uint32_t left, uint32_t right)
{
    return (unsigned_enum(left) && signed_number(right)) || (unsigned_enum(right) && signed_number(left));
}

static bool choice_of_enum(uint32_t node)
{
    node = strip_implicit(node);
    while (node != TREE_NONE && tree_node(node)->kind == TREE_CAST && (tree_node(node)->flags & TREE_IMPLICIT) != 0U) {
        node = tree_skip_parens(tree_part(node, 0U));
    }
    return node != TREE_NONE && tree_node(node)->kind == TREE_CONDITIONAL && tree_node(node)->type == TYPE_UNSIGNED &&
           mixed(tree_part(node, 1U), tree_part(node, 2U));
}

/* A conversion to a type of another width needs the sign, also of `c ? -1 : kind`. A cast to a fixed type of 32 bits in between names it. */
static bool enum_widened(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t value = tree_part(node, 0U);
    bool wider = item->type == TYPE_WIDE || item->type == TYPE_FLOATING || item->type == TYPE_UNKNOWN;
    bool converts = item->cast == CAST_INTEGRAL || item->cast == CAST_OTHER;
    return converts && wider && value != TREE_NONE && (own_type(value) == TYPE_ENUM || unsigned_enum(value));
}

/* `place + kind` and `place[kind]`. The index of a named array is checked against its begin, so there the sign does not count. */
static bool enum_moves_pointer(uint32_t node)
{
    uint32_t left = tree_part(node, 0U);
    uint32_t right = tree_part(node, 1U);
    if (left == TREE_NONE || right == TREE_NONE) {
        return false;
    }
    bool swapped = tree_node(right)->type == TYPE_POINTER;
    uint32_t place = tree_skip_parens(swapped ? right : left);
    uint32_t index = swapped ? left : right;
    bool named = tree_node(node)->kind == TREE_SUBSCRIPT && tree_node(place)->cast == CAST_DECAY;
    return tree_node(place)->type == TYPE_POINTER && !named && own_type(index) == TYPE_ENUM;
}

static bool enum_in_binary(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t first = tree_part(node, 0U);
    if (item->op == OP_SHIFT) {
        return unsigned_enum(first);
    }
    bool number = item->op == OP_ARITHMETIC || item->op == OP_ORDERING;
    return number && (mixed(first, tree_part(node, 1U)) || enum_moves_pointer(node));
}

bool enum_as_number(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    switch (item->kind) {
    case TREE_CAST:
        return enum_widened(node);
    case TREE_UNARY:
        return item->op == OP_ARITHMETIC && unsigned_enum(tree_part(node, 0U));
    case TREE_SUBSCRIPT:
        return enum_moves_pointer(node);
    case TREE_BINARY:
    case TREE_COMPOUND_ASSIGN:
        return enum_in_binary(node);
    default:
        return false;
    }
}

bool enum_unknown(uint32_t node)
{
    bool unknown = tree_node(node)->type == TYPE_UNKNOWN;
    for (uint32_t number = 0U; tree_part(node, number) != TREE_NONE; number++) {
        unknown = unknown || own_type(tree_part(node, number)) == TYPE_UNKNOWN;
    }
    return unknown;
}
