#include "bit_work.h"

#include "settled_value.h"

static const struct node *stripped(const struct node *node)
{
    while (node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST) {
        const struct node *inner = node_only_child(node);
        if (inner == NULL) {
            return node;
        }
        node = inner;
    }
    return node;
}

static bool is_zero(struct bounds *bounds, const struct node *node)
{
    unsigned long long number = 0;
    return number_of(bounds->numbers, node, &number) && number == 0;
}

static bool mixes(struct bounds *bounds, const struct node *node, const char *const *operators, size_t count)
{
    const struct node *bare = stripped(node);
    return bare->kind == KIND_BINARY && node_operator_is(bare, operators, count) && !is_zero(bounds, bare->inner[0]) && !is_zero(bounds, bare->inner[1]);
}

bool is_bit_work(struct bounds *bounds, const struct node *value)
{
    static const char *const bits[] = {"<<", ">>", "|", "^"};
    static const char *const sums[] = {"+", "*"};
    static const char *const parts[] = {"<<", "^"};
    const struct node *settled = settled_value(bounds->body, stripped(value));
    const struct node *bare = stripped(settled == NULL ? value : settled);
    if (mixes(bounds, bare, bits, sizeof bits / sizeof bits[0])) {
        return true;
    }
    return mixes(bounds, bare, sums, sizeof sums / sizeof sums[0]) &&
           (mixes(bounds, bare->inner[0], parts, sizeof parts / sizeof parts[0]) || mixes(bounds, bare->inner[1], parts, sizeof parts / sizeof parts[0]));
}

static bool shifts_down(struct bounds *bounds, const struct node *node, const struct node *value)
{
    static const char *const shifts[] = {">>", ">>="};
    bool shift = (node->kind == KIND_BINARY || node->kind == KIND_COMPOUND_ASSIGN) && node_operator_is(node, shifts, 2);
    return shift && !is_zero(bounds, node->inner[1]) && is_same_value(bounds->types, node->inner[0], value);
}

static bool is_read_below(struct bounds *bounds, const struct node *node, const struct node *value)
{
    bool found = shifts_down(bounds, node, value);
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && is_read_below(bounds, node->inner[i], value);
    }
    return found;
}

bool is_rest_read(struct bounds *bounds, const struct node *value)
{
    return is_read_below(bounds, bounds->body, value);
}
