#include "settled_value.h"

struct settling {
    unsigned identity;
    const struct node *value;
    bool changes;
};

const struct node *written_value(const struct node *node)
{
    static const char *const steps[] = {"++", "--", "&"};
    bool assigns = node->kind == KIND_COMPOUND_ASSIGN || (node->kind == KIND_BINARY && text_is(node->operator, "="));
    bool steps_or_lends = node->kind == KIND_UNARY && node_operator_is(node, steps, sizeof steps / sizeof steps[0]);
    return assigns || steps_or_lends ? node_first_child(node) : NULL;
}

static const struct node *plain(const struct node *node)
{
    while (node != NULL && (node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST)) {
        node = node_only_child(node);
    }
    return node;
}

static bool refers_to(const struct node *node, unsigned identity)
{
    return node != NULL && node->kind == KIND_DECLARATION_REFERENCE && node->referenced != NULL && node->referenced->identity == identity;
}

static void settle(struct settling *settling, const struct node *node)
{
    if (node->kind == KIND_VARIABLE && node->identity == settling->identity && node_is(node, NODE_HAS_INITIALIZER)) {
        settling->value = node_first_child(node);
    }
    settling->changes = settling->changes || refers_to(plain(written_value(node)), settling->identity);
    for (size_t i = 0; !settling->changes && i < node->inner_count; i++) {
        if (node->inner[i] != NULL) {
            settle(settling, node->inner[i]);
        }
    }
}

static bool mentions(const struct node *node, unsigned identity)
{
    bool found = refers_to(node, identity);
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && mentions(node->inner[i], identity);
    }
    return found;
}

const struct node *settled_value(const struct node *body, const struct node *node)
{
    if (node->kind != KIND_DECLARATION_REFERENCE || node->referenced == NULL) {
        return NULL;
    }
    struct settling settling = {node->referenced->identity, NULL, false};
    settle(&settling, body);
    bool settled = settling.value != NULL && !settling.changes && !mentions(settling.value, settling.identity);
    return settled ? settling.value : NULL;
}
