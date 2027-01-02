#include "callers.h"

#include <stdio.h>
#include <string.h>

#define CALLERS_MAX_TAGS 1024U
#define CALLERS_ESCAPE_STACK 4096U
#define CALLERS_ESCAPE_DEPTH 16U

typedef struct {
    char name[PROMISE_SYMBOL_NAME_MAX + 1U];
    bool has_pointer;
    bool mixed_union;
} callers_escape_tag_t;

static callers_escape_tag_t g_escape_tags[CALLERS_MAX_TAGS];
static uint32_t g_escape_tag_count;
static uint32_t g_escape_stack[CALLERS_ESCAPE_STACK];
static char *g_escape_argv[512];
static char g_escape_error[PROMISE_REASON_MAX];
static char g_escape_tag_name[PROMISE_SYMBOL_NAME_MAX + 1U];

static bool escape_fail(const char *message, const char **error)
{
    (void)snprintf(g_escape_error, sizeof g_escape_error, "%s", message);
    *error = g_escape_error;
    return false;
}

static uint32_t escape_top_field(const json_doc_t *doc, const char *key)
{
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    for (uint32_t item = root->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        uint32_t found = json_obj_find(doc, item, key);
        if (found != JSON_NONE) {
            return found;
        }
    }
    return JSON_NONE;
}

static bool escape_copy_node(const json_doc_t *doc, uint32_t node_id, char *out, size_t cap)
{
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static bool escape_type_is(const json_doc_t *doc, uint32_t type_id, const char *name)
{
    return json_str_equals(doc, json_obj_find(doc, type_id, "id"), name);
}

static bool escape_id_is(const json_doc_t *doc, uint32_t node, const char *name)
{
    return escape_type_is(doc, node, name);
}

static bool escape_id_starts_with(const json_doc_t *doc, uint32_t node, const char *prefix)
{
    return json_str_starts_with(doc, json_obj_find(doc, node, "id"), prefix);
}

static bool escape_type_starts_with(const json_doc_t *doc, uint32_t node, const char *prefix)
{
    return escape_id_starts_with(doc, node, prefix);
}

static uint32_t escape_first_sub_type(const json_doc_t *doc, uint32_t type_id)
{
    uint32_t sub_id = json_obj_find(doc, type_id, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    return sub->first_child;
}

static uint32_t escape_sub_elem(const json_doc_t *doc, uint32_t object, uint32_t index)
{
    uint32_t sub_id = json_obj_find(doc, object, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    uint32_t current = 0U;
    for (uint32_t elem = sub->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        if (current == index) {
            return elem;
        }
        current++;
    }
    return JSON_NONE;
}

static bool escape_tag_name(const json_doc_t *doc, uint32_t type_id, char *out, size_t cap)
{
    uint32_t named = json_obj_find(doc, type_id, "namedSub");
    uint32_t ident = json_obj_find(doc, named, "identifier");
    return escape_copy_node(doc, json_obj_find(doc, ident, "id"), out, cap);
}

static uint32_t escape_components(const json_doc_t *doc, uint32_t type_id)
{
    uint32_t named = json_obj_find(doc, type_id, "namedSub");
    uint32_t components = json_obj_find(doc, named, "components");
    uint32_t sub_id = json_obj_find(doc, components, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    return sub_id;
}

static bool escape_component_type(const json_doc_t *doc, uint32_t sub_id, uint32_t component, uint32_t *type_out)
{
    if (sub_id == JSON_NONE) {
        return false;
    }
    uint32_t named = json_obj_find(doc, component, "namedSub");
    *type_out = json_obj_find(doc, named, "type");
    return *type_out != JSON_NONE;
}

static uint32_t escape_symbol_tag_type(const json_doc_t *doc, uint32_t table_id, uint32_t type_id)
{
    if (!escape_tag_name(doc, type_id, g_escape_tag_name, sizeof g_escape_tag_name)) {
        return JSON_NONE;
    }
    uint32_t entry = json_obj_find(doc, table_id, g_escape_tag_name);
    return json_obj_find(doc, entry, "type");
}

static bool escape_sym_type_has_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t type_id,
                                        uint32_t depth);

static bool escape_sym_components_have_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t sub_id,
                                               uint32_t depth)
{
    if (sub_id == JSON_NONE) {
        return false;
    }
    const json_node_t *sub = json_get(doc, sub_id);
    for (uint32_t comp = sub->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
        uint32_t member = JSON_NONE;
        if (escape_component_type(doc, sub_id, comp, &member) &&
            escape_sym_type_has_pointer(doc, table_id, member, depth + 1U)) {
            return true;
        }
    }
    return false;
}

static bool escape_sym_type_has_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t type_id,
                                        uint32_t depth)
{
    if (type_id == JSON_NONE) {
        return false;
    }
    if (depth > CALLERS_ESCAPE_DEPTH) {
        return true;
    }
    if (escape_type_is(doc, type_id, "pointer")) {
        return true;
    }
    if (escape_type_is(doc, type_id, "array")) {
        return escape_sym_type_has_pointer(doc, table_id, escape_first_sub_type(doc, type_id), depth + 1U);
    }
    if (escape_type_is(doc, type_id, "struct") || escape_type_is(doc, type_id, "union")) {
        return escape_sym_components_have_pointer(doc, table_id, escape_components(doc, type_id), depth);
    }
    if (escape_type_is(doc, type_id, "struct_tag") || escape_type_is(doc, type_id, "union_tag")) {
        uint32_t next = escape_symbol_tag_type(doc, table_id, type_id);
        return next == JSON_NONE || escape_sym_type_has_pointer(doc, table_id, next, depth + 1U);
    }
    return false;
}

static bool escape_sym_union_mixed(const json_doc_t *doc, uint32_t table_id, uint32_t type_id)
{
    uint32_t sub_id = escape_components(doc, type_id);
    if (sub_id == JSON_NONE) {
        return false;
    }
    bool has_pointer = false;
    bool has_plain = false;
    const json_node_t *sub = json_get(doc, sub_id);
    for (uint32_t comp = sub->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
        uint32_t member = JSON_NONE;
        if (!escape_component_type(doc, sub_id, comp, &member)) {
            continue;
        }
        if (escape_sym_type_has_pointer(doc, table_id, member, 0U)) {
            has_pointer = true;
        } else {
            has_plain = true;
        }
        if (has_pointer && has_plain) {
            return true;
        }
    }
    return false;
}

static bool escape_store_tag(const json_doc_t *doc, uint32_t table_id, uint32_t entry, const char **error)
{
    uint32_t type_id = json_obj_find(doc, entry, "type");
    bool is_union = escape_type_is(doc, type_id, "union");
    if (!is_union && !escape_type_is(doc, type_id, "struct")) {
        return true;
    }
    if (g_escape_tag_count >= CALLERS_MAX_TAGS) {
        return escape_fail("too many type tags in symbol table", error);
    }
    const json_node_t *node = json_get(doc, entry);
    callers_escape_tag_t *tag = &g_escape_tags[g_escape_tag_count];
    if (node == NULL) {
        return escape_fail("damaged type tag in symbol table", error);
    }
    if ((size_t)node->key_len >= sizeof tag->name) {
        return true;
    }
    (void)json_copy_string(doc, node->key_off, node->key_len, tag->name, sizeof tag->name);
    tag->has_pointer = escape_sym_type_has_pointer(doc, table_id, type_id, 0U);
    tag->mixed_union = is_union && escape_sym_union_mixed(doc, table_id, type_id);
    g_escape_tag_count++;
    return true;
}

static bool escape_store_tags(const json_doc_t *doc, uint32_t table_id, const char **error)
{
    const json_node_t *table = json_get(doc, table_id);
    if (table == NULL || table->kind != JSON_OBJECT) {
        return escape_fail("prover output missing symbolTable", error);
    }
    g_escape_tag_count = 0U;
    for (uint32_t entry = table->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!escape_store_tag(doc, table_id, entry, error)) {
            return false;
        }
    }
    return true;
}

bool callers_escape_prepare(const promise_opts_t *opts, const char **error)
{
    int argc = 0;
    g_escape_argv[argc++] = (char *)opts->cbmc_path;
    g_escape_argv[argc++] = (char *)"--c17";
    g_escape_argv[argc++] = (char *)"--arch";
    g_escape_argv[argc++] = (char *)opts->arch;
    g_escape_argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    g_escape_argv[argc++] = (char *)"--show-symbol-table";
    g_escape_argv[argc++] = (char *)"--json-ui";
    argc = callers_inputs_append(g_escape_argv, argc);
    g_escape_argv[argc] = NULL;
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_escape_argv, true, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        return escape_fail(json_last_error(), error);
    }
    if (!promise_cbmc_check_messages(&doc, error)) {
        json_free(&doc);
        return false;
    }
    if (exit_code != 0) {
        json_free(&doc);
        return escape_fail("prover failed to inspect types", error);
    }
    bool ok = escape_store_tags(&doc, escape_top_field(&doc, "symbolTable"), error);
    json_free(&doc);
    return ok;
}

static const callers_escape_tag_t *escape_find_tag(const char *name)
{
    for (uint32_t index = 0U; index < g_escape_tag_count; index++) {
        if (strcmp(g_escape_tags[index].name, name) == 0) {
            return &g_escape_tags[index];
        }
    }
    return NULL;
}

static bool escape_type_has_pointer(const json_doc_t *doc, uint32_t type_id, uint32_t depth);

static bool escape_components_have_pointer(const json_doc_t *doc, uint32_t sub_id, uint32_t depth)
{
    if (sub_id == JSON_NONE) {
        return false;
    }
    const json_node_t *sub = json_get(doc, sub_id);
    for (uint32_t comp = sub->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
        uint32_t member = JSON_NONE;
        if (escape_component_type(doc, sub_id, comp, &member) &&
            escape_type_has_pointer(doc, member, depth + 1U)) {
            return true;
        }
    }
    return false;
}

static bool escape_type_has_pointer(const json_doc_t *doc, uint32_t type_id, uint32_t depth)
{
    if (type_id == JSON_NONE) {
        return false;
    }
    if (depth > CALLERS_ESCAPE_DEPTH) {
        return true;
    }
    if (escape_type_is(doc, type_id, "pointer")) {
        return true;
    }
    if (escape_type_is(doc, type_id, "array")) {
        return escape_type_has_pointer(doc, escape_first_sub_type(doc, type_id), depth + 1U);
    }
    if (escape_type_is(doc, type_id, "struct") || escape_type_is(doc, type_id, "union")) {
        return escape_components_have_pointer(doc, escape_components(doc, type_id), depth);
    }
    if (escape_type_is(doc, type_id, "struct_tag") || escape_type_is(doc, type_id, "union_tag")) {
        if (!escape_tag_name(doc, type_id, g_escape_tag_name, sizeof g_escape_tag_name)) {
            return true;
        }
        const callers_escape_tag_t *found = escape_find_tag(g_escape_tag_name);
        return found == NULL || found->has_pointer;
    }
    return false;
}

static bool escape_type_mixed_union(const json_doc_t *doc, uint32_t type_id)
{
    if (escape_type_is(doc, type_id, "union_tag")) {
        if (!escape_tag_name(doc, type_id, g_escape_tag_name, sizeof g_escape_tag_name)) {
            return true;
        }
        const callers_escape_tag_t *found = escape_find_tag(g_escape_tag_name);
        return found == NULL || found->mixed_union;
    }
    if (!escape_type_is(doc, type_id, "union")) {
        return false;
    }
    uint32_t sub_id = escape_components(doc, type_id);
    if (sub_id == JSON_NONE) {
        return false;
    }
    bool has_pointer = false;
    bool has_plain = false;
    const json_node_t *sub = json_get(doc, sub_id);
    for (uint32_t comp = sub->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
        uint32_t member = JSON_NONE;
        if (!escape_component_type(doc, sub_id, comp, &member)) {
            continue;
        }
        if (escape_type_has_pointer(doc, member, 0U)) {
            has_pointer = true;
        } else {
            has_plain = true;
        }
        if (has_pointer && has_plain) {
            return true;
        }
    }
    return false;
}

static uint32_t escape_expr_type(const json_doc_t *doc, uint32_t expr)
{
    uint32_t named = json_obj_find(doc, expr, "namedSub");
    return json_obj_find(doc, named, "type");
}

static bool escape_truth_type(const json_doc_t *doc, uint32_t type_id)
{
    return escape_type_is(doc, type_id, "bool") || escape_type_is(doc, type_id, "c_bool");
}

static bool escape_cast_hazard(const json_doc_t *doc, uint32_t node)
{
    if (!escape_id_is(doc, node, "typecast")) {
        return false;
    }
    uint32_t target = escape_expr_type(doc, node);
    uint32_t source_expr = escape_sub_elem(doc, node, 0U);
    uint32_t source = source_expr == JSON_NONE ? JSON_NONE : escape_expr_type(doc, source_expr);
    if (!escape_type_is(doc, source, "pointer")) {
        return false;
    }
    if (!escape_type_is(doc, target, "pointer")) {
        return !escape_truth_type(doc, target) && !escape_type_is(doc, target, "empty");
    }
    bool from_holds = escape_type_has_pointer(doc, escape_first_sub_type(doc, source), 0U);
    bool to_holds = escape_type_has_pointer(doc, escape_first_sub_type(doc, target), 0U);
    return (from_holds && !to_holds) || (!from_holds && to_holds && callers_context()->havoc_object_count > 0U);
}

static bool escape_union_hazard(const json_doc_t *doc, uint32_t node)
{
    bool byte_access = escape_type_starts_with(doc, node, "byte_extract") ||
                       escape_type_starts_with(doc, node, "byte_update");
    if (!byte_access && !escape_id_is(doc, node, "member")) {
        return false;
    }
    uint32_t base = escape_sub_elem(doc, node, 0U);
    if (base == JSON_NONE) {
        return false;
    }
    return escape_type_mixed_union(doc, escape_expr_type(doc, base));
}

static bool escape_prover_symbol(const json_doc_t *doc, uint32_t node)
{
    if (!escape_id_is(doc, node, "symbol")) {
        return false;
    }
    uint32_t named = json_obj_find(doc, node, "namedSub");
    uint32_t ident = json_obj_find(doc, named, "identifier");
    return json_str_starts_with(doc, json_obj_find(doc, ident, "id"), "__CPROVER_");
}

static bool escape_push_children(const json_doc_t *doc, uint32_t node, uint32_t *top, const char **error)
{
    const json_node_t *entry = json_get(doc, node);
    if (entry == NULL) {
        return true;
    }
    for (uint32_t child = entry->first_child; child != JSON_NONE; child = json_get(doc, child)->next_sibling) {
        if (*top >= CALLERS_ESCAPE_STACK) {
            return escape_fail("escape expression stack is full", error);
        }
        g_escape_stack[(*top)++] = child;
    }
    return true;
}

bool callers_escape_instruction(const json_doc_t *doc, uint32_t instruction, bool *hazard, const char **error)
{
    uint32_t top = 1U;
    bool found_hazard = false;
    bool prover_added = false;
    g_escape_stack[0] = instruction;
    while (top > 0U) {
        uint32_t node = g_escape_stack[--top];
        if (escape_prover_symbol(doc, node)) {
            prover_added = true;
        }
        if (escape_cast_hazard(doc, node) || escape_union_hazard(doc, node)) {
            found_hazard = true;
        }
        if (!escape_push_children(doc, node, &top, error)) {
            return false;
        }
    }
    *hazard = found_hazard && !prover_added;
    return true;
}
