#include "callers.h"

#include "guard.h"
#include "json.h"
#include "source_models.h"

#include <stdio.h>
#include <string.h>

static char *g_symbol_argv[512];
static char g_symbol_stderr[PROMISE_STDERR_LIMIT_BYTES];
static char g_symbol_error[PROMISE_REASON_MAX];
static char g_symbol_name[PROMISE_SYMBOL_NAME_MAX + 1U];
static char g_symbol_file[PROMISE_PATH_MAX];
static char g_object_file[PROMISE_PATH_MAX];
static char g_tag_name[PROMISE_SYMBOL_NAME_MAX + 1U];
static char *g_combined_paths[CALLERS_MAX_PROMISE_FILES + CALLERS_MAX_SOURCES];
static char g_seen_names[4096][PROMISE_SYMBOL_NAME_MAX + 1U];
static uint32_t g_seen_count;
static uint32_t g_original_counts[CALLERS_MAX_PROMISES];

promise_call_status_t callers_cbmc_call(const promise_opts_t *opts, char *const argv[], bool allow_any_exit,
                                        int *out_exit, size_t *out_len, const char **error)
{
    g_symbol_stderr[0] = '\0';
    return promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, out_exit, out_len, allow_any_exit, error,
                                 g_symbol_stderr, sizeof g_symbol_stderr);
}

static bool symbol_fail(const char *message, const char **error)
{
    (void)snprintf(g_symbol_error, sizeof g_symbol_error, "%s", message);
    *error = g_symbol_error;
    return false;
}

static bool symbol_fail_name(const char *message, const char *name, const char **error)
{
    (void)snprintf(g_symbol_error, sizeof g_symbol_error, "%s: %.100s", message, name);
    *error = g_symbol_error;
    return false;
}

static uint32_t top_field(const json_doc_t *doc, const char *key)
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

static bool json_bool_value(const json_doc_t *doc, uint32_t node_id, bool *out)
{
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL || node->kind != JSON_BOOL) {
        return false;
    }
    if (node->val_len == 4U && memcmp(doc->text + node->val_off, "true", 4U) == 0) {
        *out = true;
        return true;
    }
    if (node->val_len == 5U && memcmp(doc->text + node->val_off, "false", 5U) == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool field_bool_req(const json_doc_t *doc, uint32_t object, const char *key, bool *out)
{
    return json_bool_value(doc, json_obj_find(doc, object, key), out);
}

static bool field_bool_opt(const json_doc_t *doc, uint32_t object, const char *key, bool *out)
{
    uint32_t id = json_obj_find(doc, object, key);
    if (id == JSON_NONE) {
        *out = false;
        return true;
    }
    return json_bool_value(doc, id, out);
}

static bool copy_field_string(const json_doc_t *doc, uint32_t object, const char *key, char *out, size_t cap)
{
    uint32_t id = json_obj_find(doc, object, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static bool copy_entry_key(const json_doc_t *doc, uint32_t entry, char *out, size_t cap)
{
    const json_node_t *node = json_get(doc, entry);
    if (node == NULL || (size_t)node->key_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->key_off, node->key_len, out, cap);
    return true;
}

static bool entry_key_missing(const json_doc_t *doc, uint32_t entry)
{
    const json_node_t *node = json_get(doc, entry);
    return node == NULL || node->key_len == 0U;
}

static bool type_name_is(const json_doc_t *doc, uint32_t type_id, const char *name)
{
    return json_str_equals(doc, json_obj_find(doc, type_id, "id"), name);
}

static bool type_named_const(const json_doc_t *doc, uint32_t type_id)
{
    uint32_t named = json_obj_find(doc, type_id, "namedSub");
    const json_node_t *node = json_get(doc, named);
    return node != NULL && node->kind == JSON_OBJECT && json_obj_find(doc, named, "#constant") != JSON_NONE;
}

static uint32_t first_sub_type(const json_doc_t *doc, uint32_t type_id)
{
    uint32_t sub_id = json_obj_find(doc, type_id, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    return sub->first_child;
}

static bool type_is_const(const json_doc_t *doc, uint32_t type_id, uint32_t depth)
{
    if (type_id == JSON_NONE || depth > 16U) {
        return false;
    }
    if (type_named_const(doc, type_id)) {
        return true;
    }
    if (!type_name_is(doc, type_id, "array")) {
        return false;
    }
    return type_is_const(doc, first_sub_type(doc, type_id), depth + 1U);
}

static uint32_t tag_type_of(const json_doc_t *doc, uint32_t table_id, uint32_t type_id)
{
    uint32_t named = json_obj_find(doc, type_id, "namedSub");
    uint32_t identifier = json_obj_find(doc, named, "identifier");
    uint32_t id_node = json_obj_find(doc, identifier, "id");
    const json_node_t *node = json_get(doc, id_node);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= sizeof g_tag_name) {
        return JSON_NONE;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, g_tag_name, sizeof g_tag_name);
    uint32_t entry = json_obj_find(doc, table_id, g_tag_name);
    return json_obj_find(doc, entry, "type");
}

static bool components_have_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t named, uint32_t depth);

static bool type_has_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t type_id, uint32_t depth)
{
    if (type_id == JSON_NONE || depth > 16U) {
        return depth > 16U;
    }
    if (type_name_is(doc, type_id, "pointer")) {
        return true;
    }
    if (type_name_is(doc, type_id, "array")) {
        return type_has_pointer(doc, table_id, first_sub_type(doc, type_id), depth + 1U);
    }
    if (type_name_is(doc, type_id, "struct") || type_name_is(doc, type_id, "union")) {
        return components_have_pointer(doc, table_id, json_obj_find(doc, type_id, "namedSub"), depth);
    }
    if (type_name_is(doc, type_id, "struct_tag") || type_name_is(doc, type_id, "union_tag")) {
        return type_has_pointer(doc, table_id, tag_type_of(doc, table_id, type_id), depth + 1U);
    }
    return false;
}

static bool components_have_pointer(const json_doc_t *doc, uint32_t table_id, uint32_t named, uint32_t depth)
{
    uint32_t components = json_obj_find(doc, named, "components");
    uint32_t sub_id = json_obj_find(doc, components, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return false;
    }
    for (uint32_t comp = sub->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
        uint32_t comp_named = json_obj_find(doc, comp, "namedSub");
        uint32_t member = json_obj_find(doc, comp_named, "type");
        if (type_has_pointer(doc, table_id, member, depth + 1U)) {
            return true;
        }
    }
    return false;
}

static bool object_name_ok(const char *name)
{
    if (name[0] == '\0' || (name[0] >= '0' && name[0] <= '9')) {
        return false;
    }
    for (size_t index = 0U; name[index] != '\0'; index++) {
        char chr = name[index];
        bool ok = (chr >= 'a' && chr <= 'z') || (chr >= 'A' && chr <= 'Z') ||
                  (chr >= '0' && chr <= '9') || chr == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool entry_object_name(const json_doc_t *doc, uint32_t entry, char *out, size_t cap)
{
    if (!copy_field_string(doc, entry, "baseName", out, cap)) {
        return copy_entry_key(doc, entry, out, cap);
    }
    return true;
}

static bool entry_has_function_location(const json_doc_t *doc, uint32_t entry)
{
    uint32_t location_id = json_obj_find(doc, entry, "location");
    const json_node_t *location = json_get(doc, location_id);
    if (location == NULL || location->kind != JSON_OBJECT) {
        return false;
    }
    const json_node_t *function = json_get(doc, json_obj_find(doc, location_id, "function"));
    return function != NULL && function->kind == JSON_STRING && function->val_len > 0U;
}

static bool entry_is_prover_own(const json_doc_t *doc, uint32_t entry, const char *name)
{
    uint32_t location = json_obj_find(doc, entry, "location");
    if (strncmp(name, "__CPROVER_", 10U) == 0) {
        return true;
    }
    return copy_field_string(doc, location, "file", g_object_file, sizeof g_object_file) && g_object_file[0] == '<';
}

static bool add_havoc_object(uint32_t file_id, const char *name, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->havoc_object_count; index++) {
        const callers_havoc_object_t *item = &context->havoc_objects[index];
        if (item->file_id == file_id && strcmp(item->name, name) == 0) {
            return true;
        }
    }
    if (context->havoc_object_count >= CALLERS_MAX_HAVOC_OBJECTS) {
        return symbol_fail("too many mutable static objects", error);
    }
    callers_havoc_object_t *item = &context->havoc_objects[context->havoc_object_count++];
    item->file_id = file_id;
    (void)snprintf(item->name, sizeof item->name, "%s", name);
    return true;
}

/* What the prover adds for a program with a `main`. No name of C can hold this sign. */
static bool is_start_object(const char *name)
{
    return strcmp(name, "argc'") == 0 || strcmp(name, "argv'") == 0 || strcmp(name, "envp'") == 0;
}

static bool object_entry_skip(const json_doc_t *doc, uint32_t entry, char *name, size_t cap, uint32_t *type_id)
{
    bool static_life = false;
    bool is_type = false;
    bool is_param = false;
    if (!field_bool_opt(doc, entry, "isStaticLifetime", &static_life) ||
        !field_bool_opt(doc, entry, "isType", &is_type) ||
        !field_bool_opt(doc, entry, "isParameter", &is_param)) {
        return false;
    }
    if (!static_life || is_type || is_param || !entry_object_name(doc, entry, name, cap)) {
        return false;
    }
    if (entry_is_prover_own(doc, entry, name) || is_start_object(name)) {
        return false;
    }
    *type_id = json_obj_find(doc, entry, "type");
    return true;
}

static bool collect_object(const json_doc_t *doc, uint32_t table_id, uint32_t entry, uint32_t file_id,
                           const char **error)
{
    static char name[PROMISE_SYMBOL_NAME_MAX + 1U];
    uint32_t type_id = JSON_NONE;
    if (!object_entry_skip(doc, entry, name, sizeof name, &type_id)) {
        return true;
    }
    if (type_is_const(doc, type_id, 0U)) {
        return true;
    }
    callers_context_t *context = callers_context();
    if (entry_has_function_location(doc, entry) || type_has_pointer(doc, table_id, type_id, 0U) ||
        !object_name_ok(name)) {
        context->state_hazard = true;
        return true;
    }
    return add_havoc_object(file_id, name, error);
}

static bool collect_table_objects(const json_doc_t *doc, uint32_t table_id, uint32_t file_id, const char **error)
{
    const json_node_t *table = json_get(doc, table_id);
    if (table == NULL || table->kind != JSON_OBJECT) {
        return symbol_fail("prover output missing symbolTable", error);
    }
    for (uint32_t entry = table->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!collect_object(doc, table_id, entry, file_id, error)) {
            return false;
        }
    }
    return true;
}

static bool object_recorded(uint32_t file_id, const char *name, bool global)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->havoc_object_count; index++) {
        const callers_havoc_object_t *item = &context->havoc_objects[index];
        if ((global || item->file_id == file_id) && strcmp(item->name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool verify_object(const json_doc_t *doc, uint32_t table_id, uint32_t entry, uint32_t file_id, bool global,
                          const char **error)
{
    static char name[PROMISE_SYMBOL_NAME_MAX + 1U];
    uint32_t type_id = JSON_NONE;
    if (!object_entry_skip(doc, entry, name, sizeof name, &type_id) || type_is_const(doc, type_id, 0U)) {
        return true;
    }
    callers_context_t *context = callers_context();
    if (entry_has_function_location(doc, entry) || type_has_pointer(doc, table_id, type_id, 0U) ||
        !object_name_ok(name)) {
        context->state_hazard = true;
        return true;
    }
    if (!object_recorded(file_id, name, global)) {
        return symbol_fail_name("mutable static object is not set by a function and does not lead to state", name,
                                error);
    }
    return true;
}

static bool verify_table_objects(const json_doc_t *doc, uint32_t table_id, uint32_t file_id, bool global,
                                 const char **error)
{
    const json_node_t *table = json_get(doc, table_id);
    if (table == NULL || table->kind != JSON_OBJECT) {
        return symbol_fail("prover output missing symbolTable", error);
    }
    for (uint32_t entry = table->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!verify_object(doc, table_id, entry, file_id, global, error)) {
            return false;
        }
    }
    return true;
}

static bool symbol_type_code(const json_doc_t *doc, uint32_t entry, bool *is_code, bool *ok)
{
    uint32_t type_id = json_obj_find(doc, entry, "type");
    const json_node_t *type = json_get(doc, type_id);
    *ok = false;
    if (type == NULL || type->kind != JSON_OBJECT) {
        return false;
    }
    uint32_t id_id = json_obj_find(doc, type_id, "id");
    *is_code = id_id != JSON_NONE && json_str_equals(doc, id_id, "code");
    *ok = true;
    return true;
}

static bool entry_location(const json_doc_t *doc, uint32_t entry, bool *has_file)
{
    uint32_t location_id = json_obj_find(doc, entry, "location");
    const json_node_t *location = json_get(doc, location_id);
    *has_file = false;
    g_symbol_file[0] = '\0';
    if (location == NULL || location->kind != JSON_OBJECT) {
        return true;
    }
    if (copy_field_string(doc, location_id, "file", g_symbol_file, sizeof g_symbol_file)) {
        *has_file = true;
    }
    return true;
}

static bool entry_has_definition(const json_doc_t *doc, uint32_t entry)
{
    uint32_t value_id = json_obj_find(doc, entry, "value");
    const json_node_t *value = json_get(doc, value_id);
    if (value == NULL || value->kind != JSON_OBJECT) {
        return false;
    }
    uint32_t id_id = json_obj_find(doc, value_id, "id");
    return id_id != JSON_NONE && !json_str_equals(doc, id_id, "nil");
}

static bool symbol_flag_bad(const json_doc_t *doc, uint32_t entry, bool *bad)
{
    bool weak = false;
    bool weak_symbol = false;
    bool alias = false;
    bool ifunc = false;
    if (!field_bool_opt(doc, entry, "isWeakSymbol", &weak_symbol) ||
        !field_bool_opt(doc, entry, "isAlias", &alias) || !field_bool_opt(doc, entry, "isIfunc", &ifunc)) {
        return false;
    }
    uint32_t weak_id = json_obj_find(doc, entry, "isWeak");
    if (weak_id != JSON_NONE && !json_bool_value(doc, weak_id, &weak)) {
        return false;
    }
    *bad = weak || weak_symbol || alias || ifunc;
    return true;
}

static bool forbidden_source_name(const char *name, bool is_function)
{
    if (strncmp(name, "ctest_", 6U) == 0 ||
        strncmp(name, "__CPROVER_", 10U) == 0 || strncmp(name, "__builtin_", 10U) == 0 ||
        strncmp(name, "__sync_", 7U) == 0 || strncmp(name, "__atomic_", 9U) == 0 ||
        strncmp(name, "__c11_", 6U) == 0) {
        return true;
    }
    return is_function && promise_is_modeled_function(name);
}

static bool note_external_definition(const char **error)
{
    for (uint32_t index = 0U; index < g_seen_count; index++) {
        if (strcmp(g_seen_names[index], g_symbol_name) == 0) {
            return symbol_fail_name("external definition appears in two files", g_symbol_name, error);
        }
    }
    if (g_seen_count >= 4096U) {
        return symbol_fail("too many definitions in sources", error);
    }
    (void)snprintf(g_seen_names[g_seen_count++], sizeof g_seen_names[0], "%s", g_symbol_name);
    return true;
}

static bool inspect_entry_finish(const json_doc_t *doc, uint32_t entry, bool source_mode, const char **error)
{
    bool is_type = false;
    bool is_parameter = false;
    bool is_file_local = false;
    bool is_code = false;
    bool type_ok = false;
    bool has_file = false;
    if (!field_bool_req(doc, entry, "isType", &is_type) ||
        !field_bool_req(doc, entry, "isParameter", &is_parameter) ||
        !field_bool_req(doc, entry, "isFileLocal", &is_file_local)) {
        return symbol_fail_name("damaged prover symbol table entry", g_symbol_name, error);
    }
    (void)symbol_type_code(doc, entry, &is_code, &type_ok);
    (void)entry_location(doc, entry, &has_file);
    bool is_start = strcmp(g_symbol_name, "__CPROVER__start") == 0 && !has_file;
    bool prover_own = is_start || (strncmp(g_symbol_name, "__CPROVER_", 10U) == 0 &&
                                   strncmp(g_symbol_file, "<built", 6U) == 0);
    if (!entry_has_definition(doc, entry) || is_type || is_parameter || prover_own) {
        return true;
    }
    if (!type_ok) {
        return symbol_fail_name("damaged prover symbol table entry", g_symbol_name, error);
    }
    if (source_mode && forbidden_source_name(g_symbol_name, is_code)) {
        return symbol_fail_name("source defines forbidden name", g_symbol_name, error);
    }
    if (source_mode && !is_file_local && has_file && !prover_own) {
        return note_external_definition(error);
    }
    return true;
}

/* In a module the words of every such construct are read (callers_construct.c), and its users are undecided. */
static bool is_binding_elsewhere(bool source_mode)
{
    return source_mode && callers_promise_named(g_symbol_name) < 0;
}

static bool inspect_entry(const json_doc_t *doc, uint32_t entry, bool source_mode, const char **error)
{
    if (!copy_entry_key(doc, entry, g_symbol_name, sizeof g_symbol_name)) {
        if (entry_key_missing(doc, entry)) {
            return symbol_fail("prover symbol table entry has no name", error);
        }
        bool is_type = false;
        bool is_param = false;
        if (field_bool_opt(doc, entry, "isType", &is_type) && field_bool_opt(doc, entry, "isParameter", &is_param) &&
            (is_type || is_param)) {
            return true;
        }
        return symbol_fail("prover symbol name exceeds the limit of 4096 bytes", error);
    }
    bool weak_bad = false;
    if (!symbol_flag_bad(doc, entry, &weak_bad)) {
        return symbol_fail_name("damaged prover symbol table entry", g_symbol_name, error);
    }
    if (weak_bad && !is_binding_elsewhere(source_mode)) {
        return symbol_fail_name("weak, alias or ifunc symbol in source", g_symbol_name, error);
    }
    return inspect_entry_finish(doc, entry, source_mode, error);
}

static bool scan_table(const json_doc_t *doc, uint32_t table_id, bool source_mode, const char **error)
{
    const json_node_t *table = json_get(doc, table_id);
    if (table == NULL || table->kind != JSON_OBJECT) {
        return symbol_fail("prover output missing symbolTable", error);
    }
    for (uint32_t entry = table->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!inspect_entry(doc, entry, source_mode, error)) {
            return false;
        }
    }
    return true;
}

static bool run_symbol_table(const promise_opts_t *opts, char *const paths[], uint32_t path_count,
                             const char *failure, json_doc_t *doc, const char **error)
{
    int argc = 0;
    g_symbol_argv[argc++] = (char *)opts->cbmc_path;
    g_symbol_argv[argc++] = (char *)"--c17";
    g_symbol_argv[argc++] = (char *)"--arch";
    g_symbol_argv[argc++] = (char *)opts->arch;
    g_symbol_argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    g_symbol_argv[argc++] = (char *)"--show-symbol-table";
    g_symbol_argv[argc++] = (char *)"--json-ui";
    for (uint32_t index = 0U; index < path_count; index++) {
        g_symbol_argv[argc++] = paths[index];
    }
    g_symbol_argv[argc] = NULL;
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_symbol_argv, true, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    if (!json_parse(promise_stdout_buf(), out_len, doc)) {
        return symbol_fail(json_last_error(), error);
    }
    if (!promise_cbmc_check_messages(doc, error)) {
        json_free(doc);
        return false;
    }
    if (exit_code != 0) {
        json_free(doc);
        return symbol_fail(failure, error);
    }
    return true;
}

static bool inspect_path_symbols(const promise_opts_t *opts, const char *path, bool source_mode, uint32_t file_id,
                                 const char **error)
{
    char *paths[1];
    json_doc_t doc;
    paths[0] = (char *)path;
    if (!run_symbol_table(opts, paths, 1U, "prover failed to inspect source symbols", &doc, error)) {
        return false;
    }
    uint32_t table_id = top_field(&doc, "symbolTable");
    bool ok = scan_table(&doc, table_id, source_mode, error);
    if (ok) {
        ok = collect_table_objects(&doc, table_id, file_id, error);
    }
    json_free(&doc);
    return ok;
}

static bool post_entry_definition(const json_doc_t *doc, uint32_t entry, const char **error)
{
    callers_context_t *context = callers_context();
    bool is_type = false;
    bool is_parameter = false;
    bool is_file_local = false;
    if (!field_bool_req(doc, entry, "isType", &is_type) ||
        !field_bool_req(doc, entry, "isParameter", &is_parameter) ||
        !field_bool_req(doc, entry, "isFileLocal", &is_file_local)) {
        return symbol_fail_name("damaged prover symbol table entry", g_symbol_name, error);
    }
    if (is_type || is_parameter || is_file_local) {
        return true;
    }
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (strcmp(g_symbol_name, promise->name) == 0) {
            return symbol_fail_name("source still defines promised function", g_symbol_name, error);
        }
        if (strcmp(g_symbol_name, promise->original_name) == 0) {
            g_original_counts[index]++;
        }
    }
    return true;
}

static bool post_entry_file(const json_doc_t *doc, uint32_t entry, const char **error)
{
    if (!copy_entry_key(doc, entry, g_symbol_name, sizeof g_symbol_name)) {
        if (entry_key_missing(doc, entry)) {
            return symbol_fail("prover symbol table entry has no name", error);
        }
        bool is_type = false;
        bool is_param = false;
        bool is_file_local = false;
        if (field_bool_opt(doc, entry, "isType", &is_type) &&
            field_bool_opt(doc, entry, "isParameter", &is_param) &&
            field_bool_opt(doc, entry, "isFileLocal", &is_file_local) &&
            (is_type || is_param || is_file_local)) {
            return true;
        }
        return symbol_fail("prover symbol name exceeds the limit of 4096 bytes", error);
    }
    if (!entry_has_definition(doc, entry)) {
        return true;
    }
    bool has_file = false;
    (void)entry_location(doc, entry, &has_file);
    if (has_file && strncmp(g_symbol_file, "<built", 6U) == 0) {
        return true;
    }
    if (strncmp(g_symbol_name, "__CPROVER_", 10U) == 0) {
        return true;
    }
    return post_entry_definition(doc, entry, error);
}

static bool post_scan_file(const json_doc_t *doc, uint32_t table_id, const char **error)
{
    const json_node_t *table = json_get(doc, table_id);
    if (table == NULL || table->kind != JSON_OBJECT) {
        return symbol_fail("prover output missing symbolTable", error);
    }
    for (uint32_t entry = table->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!post_entry_file(doc, entry, error)) {
            return false;
        }
    }
    return true;
}

static bool was_renamed(const callers_promise_t *promise)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (!def->is_static && strcmp(def->name, promise->name) == 0) {
            return true;
        }
    }
    return false;
}

bool callers_symbols_precheck(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_opts_t *opts = context->proof_opts;
    g_seen_count = 0U;
    context->state_hazard = false;
    context->binding_hazard = false;
    context->has_fault = false;
    context->havoc_object_count = 0U;
    for (uint32_t index = 0U; index < context->source_count; index++) {
        if (!inspect_path_symbols(opts, context->sources[index].input_path, true, index, error)) {
            return false;
        }
    }
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (!inspect_path_symbols(opts, context->promise_files[index].input_path, true,
                                  context->source_count + index, error)) {
            return false;
        }
    }
    return true;
}

static bool postcheck_source_file(const promise_opts_t *opts, const char *path, uint32_t file_id,
                                  const char **error)
{
    char *paths[1];
    json_doc_t doc;
    paths[0] = (char *)path;
    if (!run_symbol_table(opts, paths, 1U, "prover failed to inspect rewritten source symbols", &doc, error)) {
        return false;
    }
    uint32_t table_id = top_field(&doc, "symbolTable");
    bool ok = post_scan_file(&doc, table_id, error);
    if (ok) {
        ok = verify_table_objects(&doc, table_id, file_id, false, error);
    }
    json_free(&doc);
    return ok;
}

static bool postcheck_promise_file(const promise_opts_t *opts, const char *path, uint32_t file_id,
                                   const char **error)
{
    char *paths[1];
    json_doc_t doc;
    paths[0] = (char *)path;
    if (!run_symbol_table(opts, paths, 1U, "prover failed to inspect promise harness symbols", &doc, error)) {
        return false;
    }
    bool ok = verify_table_objects(&doc, top_field(&doc, "symbolTable"), file_id, false, error);
    json_free(&doc);
    return ok;
}

static bool postcheck_combined(const promise_opts_t *opts, const char **error)
{
    callers_context_t *context = callers_context();
    uint32_t count = 0U;
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (context->promise_files[index].temp_path[0] != '\0') {
            g_combined_paths[count++] = context->promise_files[index].temp_path;
        }
    }
    for (uint32_t index = 0U; index < context->source_count; index++) {
        if (context->sources[index].temp_path[0] != '\0') {
            g_combined_paths[count++] = context->sources[index].temp_path;
        }
    }
    json_doc_t doc;
    if (!run_symbol_table(opts, g_combined_paths, count, "prover failed to inspect built texts", &doc, error)) {
        return false;
    }
    bool ok = verify_table_objects(&doc, top_field(&doc, "symbolTable"), 0U, true, error);
    json_free(&doc);
    return ok;
}

bool callers_symbols_postcheck(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_opts_t *opts = context->proof_opts;
    memset(g_original_counts, 0, sizeof g_original_counts);
    for (uint32_t index = 0U; index < context->source_count; index++) {
        if (!postcheck_source_file(opts, context->sources[index].temp_path, index, error)) {
            return false;
        }
    }
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (!postcheck_promise_file(opts, context->promise_files[index].temp_path, context->source_count + index,
                                    error)) {
            return false;
        }
    }
    if (!postcheck_combined(opts, error)) {
        return false;
    }
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        bool renamed = was_renamed(promise);
        if (renamed && g_original_counts[index] != 1U) {
            return symbol_fail_name("renamed original function is not defined once", promise->original_name, error);
        }
        if (!renamed && g_original_counts[index] != 0U) {
            return symbol_fail_name("unexpected renamed function definition", promise->original_name, error);
        }
    }
    return true;
}
