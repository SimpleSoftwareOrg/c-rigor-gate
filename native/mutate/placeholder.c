#include "placeholder.h"

static const struct ast_node *first_use_in(const struct ast_node *node, struct text identity, const struct ast_node **parent)
{
    for (size_t i = 0; i < node->child_count; i++) {
        const struct ast_node *child = &node->children[i];
        const struct json_value *declared = ast_member(child->json, "referencedDecl");
        const struct json_value *name = declared == NULL ? NULL : ast_member(declared, "id");
        if (ast_is(child, "DeclRefExpr") && name != NULL && name->kind == JSON_STRING && text_equal(name->string, identity)) {
            *parent = node;
            return child;
        }
        const struct ast_node *deeper = first_use_in(child, identity, parent);
        if (deeper != NULL) {
            return deeper;
        }
    }
    return NULL;
}

bool is_placeholder(const struct ast_node *body, const struct ast_node *declaration, const struct ast_node *value)
{
    const struct json_value *identity = ast_member(declaration->json, "id");
    const struct ast_node *parent = NULL;
    bool nothing = ast_is(value, "IntegerLiteral") && json_is_string(ast_member(value->json, "value"), "0");
    if (!nothing || !ast_is(declaration, "VarDecl") || identity == NULL || identity->kind != JSON_STRING || body == NULL) {
        return false;
    }
    bool used = first_use_in(body, identity->string, &parent) != NULL;
    return used && ast_is(parent, "UnaryOperator") && json_is_string(ast_member(parent->json, "opcode"), "&");
}
