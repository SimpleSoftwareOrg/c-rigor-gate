#include "fixed_floats.h"

#include "objects.h"
#include "tree.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { DEPTH_MAX = 64 };

typedef struct {
    bool known;
    double number;
} value_t;

static value_t value_of(uint32_t node, uint32_t depth);

static value_t literal_value(uint32_t node)
{
    value_t value = {false, 0.0};
    const char *text = tree_node(node)->name == TREE_NONE ? "" : tree_name(tree_node(node)->name);
    char *end = NULL;
    value.number = strtod(text, &end);
    value.known = end != text && *end == '\0';
    return value;
}

static value_t binary_value(uint32_t node, uint32_t depth)
{
    value_t left = value_of(tree_part(node, 0U), depth);
    value_t right = value_of(tree_part(node, 1U), depth);
    value_t value = {left.known && right.known, 0.0};
    switch (tree_node(node)->sign) {
    case '+': value.number = left.number + right.number; break;
    case '-': value.number = left.number - right.number; break;
    case '*': value.number = left.number * right.number; break;
    case '/': value.number = left.number / right.number; break;
    default: value.known = false; break;
    }
    return value;
}

static value_t value_of(uint32_t node, uint32_t depth)
{
    value_t value = {false, 0.0};
    node = tree_skip_parens(node);
    if (node == TREE_NONE || depth > (uint32_t)DEPTH_MAX) {
        return value;
    }
    const tree_node_t *item = tree_node(node);
    if (item->kind == TREE_LITERAL) {
        value = literal_value(node);
    } else if (item->kind == TREE_BINARY && item->type == TYPE_FLOATING) {
        value = binary_value(node, depth + 1U);
    } else if (item->kind == TREE_UNARY && item->sign == '-') {
        value = value_of(tree_part(node, 0U), depth + 1U);
        value.number = -value.number;
    } else if (item->kind == TREE_CAST && item->type == TYPE_FLOATING) {
        value = value_of(tree_part(node, 0U), depth + 1U);
    }
    if (item->type == TYPE_FLOATING && strcmp(tree_name(item->text), "float") == 0) {
        value.number = (double)(float)value.number;
    }
    return value;
}

void fixed_floats_check(uint32_t variable, views_report_t report)
{
    uint32_t end = tree_end(variable);
    for (uint32_t node = variable + 1U; node < end; node++) {
        const tree_node_t *item = tree_node(node);
        if (item->kind != TREE_BINARY || item->type != TYPE_FLOATING) {
            continue;
        }
        value_t value = value_of(node, 0U);
        if (!value.known || !isfinite(value.number)) {
            report(node, REFUSE_FIXED_FLOAT, NULL);
            return;
        }
    }
}
