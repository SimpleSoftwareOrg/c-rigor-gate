#include "case_labels.h"

struct labels {
    struct generator *generator;
    const struct function_scope *function;
    bool has_default;
};

static struct span place_of(const struct ast_node *node)
{
    return node->span.known ? node->span : node->shown;
}

static void drop(const struct labels *labels, const struct ast_node *node)
{
    const struct source *source = &labels->generator->source;
    struct span statement = place_of(node);
    struct span value = place_of(&node->children[node->child_count - 2]);
    if (!statement.known || !value.known || !source_has(source, statement.begin, text_of("case"))) {
        return;
    }
    size_t colon = source_skip_blank(source, value.end, statement.end);
    if (source_has(source, colon, text_of(":"))) {
        struct span label = {true, statement.begin, colon + 1};
        generator_add(labels->generator, labels->function, (struct change){MUTATION_CASE_LABEL, label, text_of("rigor_dropped_label:")});
    }
}

static bool has_default(const struct ast_node *node)
{
    for (size_t i = 0; i < node->child_count; i++) {
        const struct ast_node *child = &node->children[i];
        if (ast_is(child, "DefaultStmt") || (!ast_is(child, "SwitchStmt") && has_default(child))) {
            return true;
        }
    }
    return false;
}

static bool goes_where_unlabelled_go(const struct labels *labels, const struct ast_node *node)
{
    while ((ast_is(node, "CaseStmt") || ast_is(node, "CompoundStmt")) && node->child_count > 0) {
        node = &node->children[ast_is(node, "CaseStmt") ? node->child_count - 1 : 0];
    }
    return ast_is(node, "DefaultStmt") || (ast_is(node, "BreakStmt") && !labels->has_default);
}

static bool child_stands_at_default(const struct ast_node *node, size_t child, bool node_does)
{
    bool same_place = ast_is(node, "CaseStmt") || (ast_is(node, "CompoundStmt") && child == 0);
    return ast_is(node, "DefaultStmt") || (node_does && same_place);
}

static void visit(const struct labels *labels, const struct ast_node *node, bool at_default)
{
    for (size_t i = 0; i < node->child_count; i++) {
        const struct ast_node *child = &node->children[i];
        if (ast_is(child, "SwitchStmt")) {
            continue;
        }
        bool child_at_default = child_stands_at_default(node, i, at_default);
        bool label = ast_is(child, "CaseStmt") && child->child_count > 1;
        if (label && !child_at_default && !goes_where_unlabelled_go(labels, child)) {
            drop(labels, child);
        }
        visit(labels, child, child_at_default);
    }
}

void case_labels_of(struct generator *generator, const struct function_scope *function, const struct ast_node *node)
{
    if (ast_is(node, "SwitchStmt")) {
        struct labels labels = {generator, function, has_default(node)};
        visit(&labels, node, false);
    }
}
