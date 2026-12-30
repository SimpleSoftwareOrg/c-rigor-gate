#include "premises.h"

static bool is_wider(struct c_types *types, const struct node *cast, const struct node *source)
{
    const struct integer_shape *into = integer_shape_of(types, node_type(cast));
    const struct integer_shape *from = integer_shape_of(types, node_type(source));
    return into != NULL && from != NULL && into->bits >= from->bits && into->is_signed == from->is_signed;
}

const struct node *bare_value(struct c_types *types, const struct node *node)
{
    for (;;) {
        const struct node *inner = node_only_child(node);
        bool plain = node->kind == KIND_PARENTHESES || (node->kind == KIND_IMPLICIT_CAST && node->cast != CAST_INTEGER);
        bool cast = (node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST) && node->cast == CAST_INTEGER;
        if (inner == NULL || !(plain || (cast && is_wider(types, node, inner)))) {
            return node;
        }
        node = inner;
    }
}

static bool has_same_parts(struct c_types *types, const struct node *left, const struct node *right)
{
    bool same = left->inner_count == right->inner_count && left->inner_count > 0;
    for (size_t i = 0; same && i < left->inner_count; i++) {
        same = left->inner[i] != NULL && right->inner[i] != NULL && is_same_value(types, left->inner[i], right->inner[i]);
    }
    return same;
}

static bool is_same_operator(const struct node *left, const struct node *right)
{
    static const char *const effects[] = {"=", "++", "--", "&&", "||", ","};
    return text_equal(left->operator, right->operator) && !node_operator_is(left, effects, sizeof effects / sizeof effects[0]);
}

static bool is_same_declaration(const struct node *left, const struct node *right)
{
    return left->referenced != NULL && right->referenced != NULL && left->referenced->identity == right->referenced->identity;
}

static bool is_same_kind(struct c_types *types, const struct node *left, const struct node *right)
{
    switch (left->kind) {
    case KIND_INTEGER_LITERAL:
    case KIND_CHARACTER_LITERAL:
        return text_equal(left->value, right->value);
    case KIND_DECLARATION_REFERENCE:
        return is_same_declaration(left, right);
    case KIND_MEMBER:
        return left->member == right->member && has_same_parts(types, left, right);
    case KIND_SUBSCRIPT:
        return has_same_parts(types, left, right);
    case KIND_UNARY:
    case KIND_BINARY:
        return is_same_operator(left, right) && has_same_parts(types, left, right);
    default:
        return false;
    }
}

static bool is_integer_cast(const struct node *node)
{
    return (node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST) && node->cast == CAST_INTEGER;
}

static bool is_same_cast(struct c_types *types, const struct node *left, const struct node *right)
{
    const struct integer_shape *first = integer_shape_of(types, node_type(left));
    const struct integer_shape *second = integer_shape_of(types, node_type(right));
    bool same_shape = first != NULL && second != NULL && first->bits == second->bits && first->is_signed == second->is_signed;
    return same_shape && has_same_parts(types, left, right);
}

bool is_same_value(struct c_types *types, const struct node *left, const struct node *right)
{
    const struct node *first = bare_value(types, left);
    const struct node *second = bare_value(types, right);
    if (is_integer_cast(first) && is_integer_cast(second)) {
        return is_same_cast(types, first, second);
    }
    return first->kind == second->kind && is_same_kind(types, first, second);
}
