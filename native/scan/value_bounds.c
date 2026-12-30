#include "value_bounds.h"

#include "settled_value.h"

#include <limits.h>

static const struct bound anything = {true, ULLONG_MAX};

struct operands {
    const struct node *left;
    const struct node *right;
    struct bound first;
    struct bound second;
    struct bound type;
};

static unsigned long long ones(unsigned long long value)
{
    unsigned long long filled = value;
    for (unsigned shift = 1; shift < sizeof value * CHAR_BIT; shift *= 2) {
        filled |= filled >> shift;
    }
    return filled;
}

static struct bound type_bound(struct bounds *bounds, const struct node *node)
{
    struct text type = node_type(node);
    const struct integer_shape *shape = integer_shape_of(bounds->types, type);
    struct bound bound = {false, 0};
    if (shape == NULL) {
        return anything;
    }
    if (text_is(text_of(shape->spelling), "enum") && enum_most(bounds->numbers, type, &bound.most)) {
        bound.most = ones(bound.most);
        return bound;
    }
    bound.negative = shape->is_signed;
    bound.most = integer_shape_most(shape);
    return bound;
}

static bool fits(const struct bound *bound, const struct bound *type)
{
    return !bound->negative && bound->most <= type->most;
}

static unsigned long long smaller(unsigned long long left, unsigned long long right)
{
    return left < right ? left : right;
}

static struct bound at_most(unsigned long long most)
{
    struct bound bound = {false, most};
    return bound;
}

static struct bound masked(const struct operands *operands)
{
    if (operands->first.negative || operands->second.negative) {
        const struct bound *known = operands->first.negative ? &operands->second : &operands->first;
        return known->negative ? operands->type : *known;
    }
    return at_most(smaller(operands->first.most, operands->second.most));
}

static struct bound summed(const struct operands *operands)
{
    unsigned long long left = operands->first.most;
    unsigned long long right = operands->second.most;
    return left <= ULLONG_MAX - right ? at_most(left + right) : anything;
}

static struct bound multiplied(const struct operands *operands)
{
    unsigned long long left = operands->first.most;
    unsigned long long right = operands->second.most;
    return right == 0 || left <= ULLONG_MAX / right ? at_most(left * right) : anything;
}

static bool is_ordered(struct bounds *bounds, const struct operands *operands)
{
    const struct premise *premises = bounds->premises.items;
    unsigned long long least = 0;
    unsigned long long taken = 0;
    bool numbers = number_of(bounds->numbers, operands->right, &taken);
    for (size_t i = 0; i < bounds->premises.count; i++) {
        bool above = numbers && number_of(bounds->numbers, premises[i].small, &least) && least >= taken;
        if (is_same_value(bounds->types, premises[i].large, operands->left) &&
            (above || is_same_value(bounds->types, premises[i].small, operands->right))) {
            return true;
        }
    }
    return false;
}

static struct bound reduced(struct bounds *bounds, const struct operands *operands)
{
    unsigned long long taken = 0;
    if (!is_ordered(bounds, operands)) {
        return operands->type;
    }
    bool known = number_of(bounds->numbers, operands->right, &taken) && taken <= operands->first.most;
    return at_most(operands->first.most - (known ? taken : 0));
}

static struct bound divided(struct bounds *bounds, const struct operands *operands)
{
    unsigned long long divisor = 0;
    bool known = number_of(bounds->numbers, operands->right, &divisor) && divisor > 0;
    return at_most(known ? operands->first.most / divisor : operands->first.most);
}

static struct bound shifted(struct bounds *bounds, const struct operands *operands, bool larger)
{
    unsigned long long places = operands->second.most;
    bool inside = places < sizeof places * CHAR_BIT;
    if (larger) {
        return inside && operands->first.most <= ULLONG_MAX >> places ? at_most(operands->first.most << places) : anything;
    }
    bool known = inside && number_of(bounds->numbers, operands->right, &places);
    return at_most(known ? operands->first.most >> places : operands->first.most);
}

static struct bound calculated(struct bounds *bounds, struct text operator, const struct operands *operands)
{
    if (text_is(operator, "+")) {
        return summed(operands);
    }
    if (text_is(operator, "*")) {
        return multiplied(operands);
    }
    if (text_is(operator, "/")) {
        return divided(bounds, operands);
    }
    if (text_is(operator, "%")) {
        return at_most(smaller(operands->first.most, operands->second.most > 0 ? operands->second.most - 1 : 0));
    }
    if (text_is(operator, "|") || text_is(operator, "^")) {
        return at_most(ones(operands->first.most | operands->second.most));
    }
    if (text_is(operator, "<<") || text_is(operator, ">>")) {
        return shifted(bounds, operands, text_is(operator, "<<"));
    }
    return operands->type;
}

static bool is_question(const struct node *node)
{
    static const char *const operators[] = {"<", ">", "<=", ">=", "==", "!=", "&&", "||", "!"};
    return node_operator_is(node, operators, sizeof operators / sizeof operators[0]);
}

static struct bound binary_bound(struct bounds *bounds, const struct node *node)
{
    struct operands operands = {node->inner[0], node->inner[1], bound_of(bounds, node->inner[0]), bound_of(bounds, node->inner[1]),
                                type_bound(bounds, node)};
    if (text_is(node->operator, "&")) {
        return masked(&operands);
    }
    if (text_is(node->operator, "-") && !operands.first.negative) {
        return reduced(bounds, &operands);
    }
    if (text_is(node->operator, ",")) {
        return operands.second;
    }
    bool known = !operands.first.negative && !operands.second.negative;
    return known ? calculated(bounds, node->operator, &operands) : operands.type;
}

static struct bound arm_bound(struct bounds *bounds, const struct node *choice, bool holds)
{
    size_t count = bounds->premises.count;
    struct truth truth = {choice->inner[0], holds, false};
    premises_of_condition(bounds->types->work.arena, truth, &bounds->premises);
    struct bound bound = bound_of(bounds, choice->inner[holds ? 1 : 2]);
    bounds->premises.count = count;
    return bound;
}

static struct bound choice_bound(struct bounds *bounds, const struct node *node)
{
    struct bound chosen = arm_bound(bounds, node, true);
    struct bound other = arm_bound(bounds, node, false);
    chosen.negative = chosen.negative || other.negative;
    chosen.most = other.most > chosen.most ? other.most : chosen.most;
    return chosen;
}

static struct bound side_bound(struct bounds *bounds, const struct node *side)
{
    struct bounds alone = {bounds->types, bounds->numbers, bounds->body, {NULL, 0, 0}};
    return bound_of(&alone, side);
}

static struct bound settled_bound(struct bounds *bounds, const struct node *node)
{
    const struct node *value = settled_value(bounds->body, node);
    return value == NULL ? anything : side_bound(bounds, value);
}

static struct bound part_bound(struct bounds *bounds, const struct node *node)
{
    switch (node->kind) {
    case KIND_PARENTHESES:
    case KIND_IMPLICIT_CAST:
    case KIND_EXPLICIT_CAST:
        return node_first_child(node) == NULL ? anything : bound_of(bounds, node_first_child(node));
    case KIND_DECLARATION_REFERENCE:
        return settled_bound(bounds, node);
    case KIND_BINARY:
        return binary_bound(bounds, node);
    case KIND_CONDITIONAL:
        return choice_bound(bounds, node);
    case KIND_TYPE_TRAIT:
        return at_most(INT32_MAX);
    default:
        return anything;
    }
}

static struct bound built_bound(struct bounds *bounds, const struct node *node)
{
    unsigned long long number = 1;
    bool known = is_question(node) || number_of(bounds->numbers, node, &number);
    return known ? at_most(number) : part_bound(bounds, node);
}

static void tighten(struct bounds *bounds, const struct premise *premise, struct bound *bound)
{
    struct bound upper = side_bound(bounds, premise->large);
    const struct integer_shape *compared = integer_shape_of(bounds->types, node_type(premise->small));
    upper.most -= premise->strict && upper.most > 0 ? 1 : 0;
    if (compared != NULL && !compared->is_signed && upper.most <= bound->most) {
        bound->negative = false;
    }
    bound->most = smaller(bound->most, upper.most);
}

struct bound bound_of(struct bounds *bounds, const struct node *node)
{
    struct bound type = type_bound(bounds, node);
    struct bound bound = built_bound(bounds, node);
    const struct premise *premises = bounds->premises.items;
    bound = fits(&bound, &type) ? bound : type;
    for (size_t i = 0; i < bounds->premises.count; i++) {
        if (is_same_value(bounds->types, premises[i].small, node)) {
            tighten(bounds, &premises[i], &bound);
        }
        if (bound.negative && is_same_value(bounds->types, premises[i].large, node)) {
            bound.negative = side_bound(bounds, premises[i].small).negative;
        }
    }
    return bound;
}
