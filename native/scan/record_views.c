#include "record_views.h"

#include "callee_source.h"
#include "expressions.h"
#include "pytext.h"
#include "record_functions.h"
#include "text_set.h"

#include <string.h>

struct views {
    struct unit_scan *scan;
    struct list opened;
    struct list outside_names;
};

static void open_record(struct views *views, unsigned record)
{
    struct unit_scan *scan = views->scan;
    if (record_may_hold_functions(scan, record)) {
        list_add_text(scan->work.arena, &views->opened, names_spelling(scan->files->names, record));
    }
}

static struct type_tokens tokens_of(struct c_types *types, const struct node *node)
{
    struct type_tokens tokens = c_type_tokens(types, node_type(node));
    return tokens.known || node->desugared_type.length == 0 ? tokens : c_type_tokens(types, node->desugared_type);
}

static void open_mentioned(struct views *views, const struct type_tokens *tokens)
{
    struct c_types *types = &views->scan->types;
    const unsigned *words = types->vocabulary.words;
    if (!tokens->known) {
        list_add_text(types->work.arena, &views->opened, text_of("?"));
    }
    for (size_t i = 0; i + 1 < tokens->count; i++) {
        bool record = tokens->items[i] == words[WORD_STRUCT] || tokens->items[i] == words[WORD_UNION];
        if (record) {
            open_record(views, c_type_record_name(types, tokens->items[i], tokens->items[i + 1]));
        }
    }
}

static void open_type_of(struct views *views, const struct node *node)
{
    struct type_tokens tokens = tokens_of(&views->scan->types, node);
    open_mentioned(views, &tokens);
}

static bool keeps_the_view(const struct node *node)
{
    bool same = node->cast == CAST_LVALUE_TO_RVALUE || node->cast == CAST_ARRAY_TO_POINTER || node->cast == CAST_FUNCTION_TO_POINTER;
    bool nothing = node->cast == CAST_NULL_TO_POINTER || node->cast == CAST_BUILTIN_TO_POINTER || node->cast == CAST_TO_VOID;
    return same || nothing;
}

static void note_cast(struct views *views, const struct node *node)
{
    const struct node *source = node_only_child(node);
    if (source == NULL || keeps_the_view(node) || is_null_constant(source)) {
        return;
    }
    struct type_tokens before = tokens_of(&views->scan->types, source);
    struct type_tokens after = tokens_of(&views->scan->types, node);
    if (!before.known || !type_tokens_equal(&before, &after)) {
        open_mentioned(views, &before);
        open_mentioned(views, &after);
    }
}

static void mark_used(struct node *node)
{
    struct node *value = node == NULL ? NULL : peel(node);
    if (value != NULL) {
        value->flags |= NODE_USED;
    }
}

static void mark_operands(const struct node *node)
{
    static const char *const compares[] = {"==", "!=", "&&", "||"};
    static const char *const assigns[] = {"="};
    static const char *const negates[] = {"!"};
    bool compared = node->kind == KIND_BINARY && node_operator_is(node, compares, sizeof compares / sizeof compares[0]);
    bool negated = node->kind == KIND_UNARY && node_operator_is(node, negates, 1);
    size_t count = compared || negated ? node->inner_count : 0;
    count = node->kind == KIND_CALL || (node->kind == KIND_BINARY && node_operator_is(node, assigns, 1)) ? 1 : count;
    for (size_t i = 0; i < count && i < node->inner_count; i++) {
        mark_used(node->inner[i]);
    }
}

static struct node *value_as_written(struct node *value)
{
    static const char *const operators[] = {"&"};
    while (value != NULL) {
        bool same = value->kind == KIND_PARENTHESES || (value->kind == KIND_IMPLICIT_CAST && value->cast == CAST_FUNCTION_TO_POINTER);
        if (!same && !(value->kind == KIND_UNARY && node_operator_is(value, operators, 1))) {
            return value;
        }
        value = node_only_child(value);
    }
    return NULL;
}

static void note_list(struct node *list)
{
    for (size_t i = 0; i < list->inner_count; i++) {
        struct node *value = value_as_written(list->inner[i]);
        if (value != NULL) {
            value->keeper = list;
        }
    }
}

static bool is_prototype(struct text type)
{
    return !text_contains(type, "...") && !text_contains(type, "()");
}

static void note_arguments(struct views *views, const struct node *call)
{
    const struct node *callee = node_first_child(call);
    bool checked = callee != NULL && is_prototype(callee->type) && is_prototype(callee->desugared_type);
    for (size_t i = 1; !checked && i < call->inner_count; i++) {
        if (call->inner[i] != NULL) {
            open_type_of(views, call->inner[i]);
        }
    }
}

static void note_member(struct views *views, const struct node *node)
{
    const struct type_facts *facts = c_type_shape(&views->scan->types, names_add(views->scan->files->names, node_type(node)));
    bool function = facts->shape == SHAPE_FUNCTION || facts->shape == SHAPE_UNKNOWN;
    if (function && !node_is(node, NODE_USED) && node_first_child(node) != NULL) {
        open_type_of(views, node_first_child(node));
    }
}

static void note_unknown(struct views *views, const struct node *node)
{
    for (size_t i = 0; i < node->inner_count; i++) {
        if (node->inner[i] != NULL && node_is(node->inner[i], NODE_EXPRESSION)) {
            open_type_of(views, node->inner[i]);
        }
    }
}

static void note_union(struct views *views, const struct node *record)
{
    for (size_t i = 0; i < record->inner_count; i++) {
        if (record->inner[i] != NULL && record->inner[i]->kind == KIND_FIELD) {
            open_type_of(views, record->inner[i]);
        }
    }
}

static void note_alias(struct views *views, const struct node *node)
{
    struct unit_scan *scan = views->scan;
    const struct node *root = scan->ast.root;
    if (node_is(node, NODE_HAS_ALIAS)) {
        for (size_t i = 0; i < root->inner_count; i++) {
            const struct node *child = root->inner[i];
            if (child != NULL && child->kind == KIND_FUNCTION && text_equal(child->name, node->linked_name)) {
                list_add_text(scan->work.arena, &views->outside_names, function_key(&scan->keys, child));
            }
        }
    }
}

static void note_declared(struct views *views, const struct node *node)
{
    if (node->kind == KIND_RECORD && node_is(node, NODE_UNION)) {
        note_union(views, node);
    } else if (node->kind == KIND_ALIAS_ATTRIBUTE) {
        note_alias(views, node);
    }
}

static void note(struct views *views, struct node *node)
{
    mark_operands(node);
    if (node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST) {
        note_cast(views, node);
    } else if (node->kind == KIND_INIT_LIST) {
        note_list(node);
    } else if (node->kind == KIND_CALL) {
        note_arguments(views, node);
    } else if (node->kind == KIND_MEMBER) {
        note_member(views, node);
    } else if (node->kind == KIND_VARIADIC_ARGUMENT) {
        open_type_of(views, node);
    } else if (node->kind == KIND_OTHER) {
        note_unknown(views, node);
    } else {
        note_declared(views, node);
    }
}

static void walk(struct views *views, struct node *node)
{
    bool counted = node->kind == KIND_TYPE_TRAIT || node->kind == KIND_OFFSET_OF;
    note(views, node);
    for (size_t i = 0; !counted && i < node->inner_count; i++) {
        if (node->inner[i] != NULL) {
            walk(views, node->inner[i]);
        }
    }
}

static void own_record(struct unit_scan *scan, const struct node *record, struct text name)
{
    if (name.length > 0 && record_is_own(record) && !node_is(record, NODE_UNION)) {
        id_map_add(scan->work.arena, &scan->own_records, names_add_joined(scan->files->names, "struct ", name), 0);
    }
}

static void find_own_records(struct unit_scan *scan, const struct node *parent)
{
    const struct node *previous = NULL;
    for (size_t i = 0; i < parent->inner_count; i++) {
        const struct node *child = parent->inner[i];
        if (child != NULL && child->kind == KIND_RECORD && node_is(child, NODE_COMPLETE)) {
            own_record(scan, child, child->name);
            find_own_records(scan, child);
        }
        const struct node *record = child != NULL && child->kind == KIND_TYPEDEF ? record_of_typedef(scan->ast.root, child, previous) : NULL;
        if (record != NULL) {
            own_record(scan, record, child->name);
        }
        previous = child != NULL && child->kind == KIND_RECORD ? child : NULL;
    }
}

static void put_names(struct arena *arena, struct json_value *facts, const char *key, const struct list *names)
{
    struct json_value *array = json_new(arena, JSON_ARRAY);
    struct text_set set;
    text_set_build(arena, names->items, names->count, &set);
    for (size_t i = 0; i < set.count; i++) {
        json_append(arena, array, json_string(arena, set.items[i]));
    }
    if (array->count > 0) {
        json_put_literal(arena, facts, key, array);
    }
}

static struct id_map names_declared_outside(struct unit_scan *scan)
{
    struct id_map names = {{NULL, 0, 0}, NULL, 0};
    const struct node *root = scan->ast.root;
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *child = root->inner[i];
        if (child != NULL && child->kind == KIND_FUNCTION && child->name.length > 0 && !record_is_own(child)) {
            id_map_add(scan->work.arena, &names, names_add(scan->files->names, child->name), 0);
        }
    }
    return names;
}

static void add_declared_outside(struct views *views)
{
    struct unit_scan *scan = views->scan;
    const struct id_map names = names_declared_outside(scan);
    const struct node *root = scan->ast.root;
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *child = root->inner[i];
        bool defined = child != NULL && child->kind == KIND_FUNCTION && child->name.length > 0 && node_body(child) != NULL;
        if (defined && record_is_own(child) && id_map_has(&names, names_add(scan->files->names, child->name))) {
            list_add_text(scan->work.arena, &views->outside_names, function_key(&scan->keys, child));
        }
    }
}

struct json_value *record_view_facts(struct unit_scan *scan)
{
    struct arena *arena = scan->work.arena;
    struct views views = {scan, {NULL, 0, 0}, {NULL, 0, 0}};
    const struct node *root = scan->ast.root;
    find_own_records(scan, root);
    for (size_t i = 0; i < root->inner_count; i++) {
        if (root->inner[i] != NULL && !node_is(root->inner[i], NODE_IMPLICIT) && !is_system_spot(&root->inner[i]->location)) {
            walk(&views, root->inner[i]);
        }
    }
    add_declared_outside(&views);
    struct json_value *facts = json_new(arena, JSON_OBJECT);
    struct json_value *holds = records_held(scan);
    put_names(arena, facts, "opened_records", &views.opened);
    put_names(arena, facts, "called_outside", &views.outside_names);
    if (holds->count > 0) {
        json_put_literal(arena, facts, "held_records", holds);
    }
    return facts;
}

struct json_value *kept_records(struct unit_scan *scan, const struct node *reference)
{
    struct json_value *records = json_new(scan->work.arena, JSON_ARRAY);
    if (node_is(reference, NODE_THREAD_ENTRY)) {
        json_append(scan->work.arena, records, json_literal(scan->work.arena, "pthread_create"));
        return records;
    }
    for (const struct node *list = reference->keeper; list != NULL; list = list->keeper) {
        const struct type_facts *facts = c_type_shape(&scan->types, names_add(scan->files->names, node_type(list)));
        bool own = facts->shape == SHAPE_RECORD && id_map_has(&scan->own_records, facts->shape_name);
        if (own) {
            json_append(scan->work.arena, records, json_string(scan->work.arena, names_spelling(scan->files->names, facts->shape_name)));
        } else if (facts->shape != SHAPE_FUNCTION) {
            return json_new(scan->work.arena, JSON_ARRAY);
        }
    }
    return records;
}
