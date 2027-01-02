#include "kept_references.h"

#include "callee_source.h"
#include "expressions.h"
#include "pytext.h"

static void own_record(struct unit_scan *scan, const struct node *record, const char *before, struct text name)
{
    if (name.length > 0 && record_is_own(record)) {
        id_map_add(scan->work.arena, &scan->own_records, names_add_joined(scan->files->names, before, name), 0);
    }
}

static void note_type(struct unit_scan *scan, const struct node *node, const struct node *previous)
{
    if (node->kind == KIND_RECORD && node_is(node, NODE_COMPLETE)) {
        own_record(scan, node, node_is(node, NODE_UNION) ? "union " : "struct ", node->name);
    }
    const struct node *record = node->kind == KIND_TYPEDEF ? record_of_typedef(scan->ast.root, node, previous) : NULL;
    if (record != NULL) {
        own_record(scan, record, "", node->name);
    }
}

void kept_open(struct unit_scan *scan)
{
    const struct node *root = scan->ast.root;
    const struct node *previous = NULL;
    for (size_t i = 0; root != NULL && i < root->inner_count; i++) {
        const struct node *child = root->inner[i];
        if (child != NULL) {
            note_type(scan, child, previous);
        }
        previous = child != NULL && child->kind == KIND_RECORD ? child : NULL;
    }
}

static bool is_own_table(const struct unit_scan *scan, const struct node *list)
{
    static const char *const words[] = {"const ", "volatile "};
    struct text type = list->type;
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        type = text_starts_with(type, text_of(words[i])) ? text_from(type, text_of(words[i]).length) : type;
    }
    return id_map_has(&scan->own_records, names_find(scan->files->names, type));
}

static void mark(struct node *node, unsigned flag)
{
    struct node *value = node == NULL ? NULL : peel(node);
    if (value != NULL) {
        value->flags |= flag;
    }
}

static void mark_all(const struct node *node, unsigned flag)
{
    for (size_t i = 0; i < node->inner_count; i++) {
        mark(node->inner[i], flag);
    }
}

void kept_note(struct unit_scan *scan, struct node *node)
{
    static const char *const compares[] = {"==", "!=", "&&", "||"};
    static const char *const assigns[] = {"="};
    static const char *const negates[] = {"!"};
    if (node->kind == KIND_INIT_LIST && is_own_table(scan, node)) {
        mark_all(node, NODE_KEPT);
    } else if (node->kind == KIND_CALL) {
        mark(node_first_child(node), NODE_USED);
    } else if (node->kind == KIND_BINARY && node_operator_is(node, compares, sizeof compares / sizeof compares[0])) {
        mark_all(node, NODE_USED);
    } else if (node->kind == KIND_BINARY && node_operator_is(node, assigns, 1)) {
        mark(node_first_child(node), NODE_USED);
    } else if (node->kind == KIND_UNARY && node_operator_is(node, negates, 1)) {
        mark_all(node, NODE_USED);
    }
}

bool kept_is_handed_on(struct unit_scan *scan, const struct node *node)
{
    bool value = node->kind == KIND_MEMBER && !node_is(node, NODE_USED);
    return value && (is_pointer_typed(node) || c_type_function(&scan->types, node_type(node), true)->kind == JSON_STRING);
}
