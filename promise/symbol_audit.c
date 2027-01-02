#include "symbol_audit.h"

#include "json.h"
#include "limits.h"
#include "source_defs.h"
#include "sources.h"

#include <stdio.h>
#include <string.h>

static char g_symbol_error[PROMISE_REASON_MAX];
static char g_symbol_stderr[PROMISE_STDERR_LIMIT_BYTES];
static char *g_symbol_argv[200];
static char g_symbol_name[PROMISE_SYMBOL_NAME_MAX + 1U];
static char g_location_file[PROMISE_PATH_MAX];
static char g_location_line[32];

static bool node_bool(const json_doc_t *doc, uint32_t node_id, bool *out)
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

static bool field_bool(const json_doc_t *doc, uint32_t obj_id, const char *key, bool *out)
{
    return node_bool(doc, json_obj_find(doc, obj_id, key), out);
}

static bool optional_flag(const json_doc_t *doc, uint32_t obj_id, const char *key, bool *out)
{
    uint32_t id = json_obj_find(doc, obj_id, key);
    if (id == JSON_NONE) {
        *out = false;
        return true;
    }
    return node_bool(doc, id, out);
}

static bool copy_field_string(const json_doc_t *doc, uint32_t obj_id, const char *key, char *out, size_t cap)
{
    uint32_t id = json_obj_find(doc, obj_id, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static bool copy_entry_key(const json_doc_t *doc, uint32_t entry_id, char *out, size_t cap)
{
    const json_node_t *node = json_get(doc, entry_id);
    if (node == NULL || (size_t)node->key_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->key_off, node->key_len, out, cap);
    return true;
}

static uint32_t find_top_field(const json_doc_t *doc, const char *key)
{
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t found = json_obj_find(doc, elem, key);
        if (found != JSON_NONE) {
            return found;
        }
    }
    return JSON_NONE;
}

static bool symbol_is_weak(const json_doc_t *doc, uint32_t entry, bool *out)
{
    bool weak = false;
    bool weak_symbol = false;
    bool alias = false;
    bool ifunc = false;
    if (!field_bool(doc, entry, "isWeak", &weak) ||
        !optional_flag(doc, entry, "isWeakSymbol", &weak_symbol) ||
        !optional_flag(doc, entry, "isAlias", &alias) ||
        !optional_flag(doc, entry, "isIfunc", &ifunc)) {
        return false;
    }
    *out = weak || weak_symbol || alias || ifunc;
    return true;
}

static bool copy_location(const json_doc_t *doc, uint32_t entry, const char **error)
{
    uint32_t loc_id = json_obj_find(doc, entry, "location");
    const json_node_t *loc = json_get(doc, loc_id);
    if (loc == NULL || loc->kind != JSON_OBJECT ||
        !copy_field_string(doc, loc_id, "file", g_location_file, sizeof g_location_file) ||
        !copy_field_string(doc, loc_id, "line", g_location_line, sizeof g_location_line)) {
        (void)snprintf(g_symbol_error, sizeof g_symbol_error,
                       "prover symbol table entry has no location: %.200s", g_symbol_name);
        *error = g_symbol_error;
        return false;
    }
    return true;
}

static bool symbol_type_is_function(const json_doc_t *doc, uint32_t entry, bool *out)
{
    uint32_t type_id = json_obj_find(doc, entry, "type");
    const json_node_t *type = json_get(doc, type_id);
    if (type == NULL || type->kind != JSON_OBJECT) {
        return false;
    }
    uint32_t id = json_obj_find(doc, type_id, "id");
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING) {
        return false;
    }
    *out = json_str_equals(doc, id, "code");
    return true;
}

static bool damaged_entry(const char **error)
{
    (void)snprintf(g_symbol_error, sizeof g_symbol_error, "prover symbol table entry is damaged: %.200s",
                   g_symbol_name);
    *error = g_symbol_error;
    return false;
}

static bool prover_own_symbol(void)
{
    return strncmp(g_symbol_name, "__CPROVER_", 10U) == 0;
}

static bool parse_symbol_entry(const json_doc_t *doc, uint32_t entry, bool is_source, uint32_t unit,
                               const char **error)
{
    if (!copy_entry_key(doc, entry, g_symbol_name, sizeof g_symbol_name)) {
        const json_node_t *key = json_get(doc, entry);
        if (key != NULL && key->key_len >= sizeof g_symbol_name) {
            *error = "prover symbol name exceeds the limit of 4096 bytes";
        } else {
            *error = "prover symbol table entry has no valid name";
        }
        return false;
    }
    bool weak = false;
    if (!symbol_is_weak(doc, entry, &weak)) {
        return damaged_entry(error);
    }
    if (weak) {
        (void)snprintf(g_symbol_error, sizeof g_symbol_error, "weak, alias or ifunc symbol in source: %.200s",
                       g_symbol_name);
        *error = g_symbol_error;
        return false;
    }
    bool is_type = false;
    bool is_parameter = false;
    bool is_file_local = false;
    if (!field_bool(doc, entry, "isType", &is_type) ||
        !field_bool(doc, entry, "isParameter", &is_parameter) ||
        !field_bool(doc, entry, "isFileLocal", &is_file_local)) {
        return damaged_entry(error);
    }
    if (is_type || is_parameter || is_file_local) {
        return true;
    }
    uint32_t value_id = json_obj_find(doc, entry, "value");
    const json_node_t *value = json_get(doc, value_id);
    if (value == NULL || value->kind != JSON_OBJECT) {
        return damaged_entry(error);
    }
    uint32_t id_id = json_obj_find(doc, value_id, "id");
    const json_node_t *id_node = json_get(doc, id_id);
    if (id_node == NULL || id_node->kind != JSON_STRING) {
        return damaged_entry(error);
    }
    if (json_str_equals(doc, id_id, "nil")) {
        return true;
    }
    if (prover_own_symbol()) {
        return true;
    }
    if (!copy_location(doc, entry, error)) {
        return false;
    }
    bool is_function = false;
    if (!symbol_type_is_function(doc, entry, &is_function)) {
        return damaged_entry(error);
    }
    promise_def_site_t site = {g_symbol_name, g_location_file, g_location_line, is_source, is_function};
    return promise_defs_record(&site, unit, error);
}

static bool scan_symbol_table(const json_doc_t *doc, uint32_t symtab_id, bool is_source, uint32_t unit,
                              const char **error)
{
    const json_node_t *symtab = json_get(doc, symtab_id);
    if (symtab == NULL || symtab->kind != JSON_OBJECT) {
        *error = "prover output missing symbolTable";
        return false;
    }
    for (uint32_t entry = symtab->first_child; entry != JSON_NONE; entry = json_get(doc, entry)->next_sibling) {
        if (!parse_symbol_entry(doc, entry, is_source, unit, error)) {
            return false;
        }
    }
    return true;
}

static void build_args(const promise_opts_t *opts, const char *single_path)
{
    int argc = 0;
    g_symbol_argv[argc++] = (char *)opts->cbmc_path;
    g_symbol_argv[argc++] = (char *)"--c17";
    g_symbol_argv[argc++] = (char *)"--arch";
    g_symbol_argv[argc++] = (char *)opts->arch;
    g_symbol_argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    g_symbol_argv[argc++] = (char *)"--show-symbol-table";
    g_symbol_argv[argc++] = (char *)"--json-ui";
    if (single_path != NULL) {
        g_symbol_argv[argc++] = (char *)single_path;
    } else {
        argc = promise_inputs_append(g_symbol_argv, argc, opts->input_path);
    }
    g_symbol_argv[argc] = NULL;
}

static bool run_symbol_call(const promise_opts_t *opts, const char **error, size_t *out_len, int *exit_code)
{
    g_symbol_stderr[0] = '\0';
    promise_call_status_t status = promise_cbmc_run_args(opts->cbmc_path, g_symbol_argv, opts->cbmc_env, exit_code,
                                                         out_len, true, error, g_symbol_stderr, sizeof g_symbol_stderr);
    return status == PROMISE_CALL_OK;
}

static bool parse_symbol_doc(size_t out_len, json_doc_t *doc, const char **error)
{
    if (!json_parse(promise_stdout_buf(), out_len, doc)) {
        *error = json_last_error();
        return false;
    }
    return promise_cbmc_check_messages(doc, error);
}

static bool inspect_combined(const promise_opts_t *opts, const char **error)
{
    size_t out_len = 0U;
    int exit_code = -1;
    build_args(opts, NULL);
    if (!run_symbol_call(opts, error, &out_len, &exit_code)) {
        return false;
    }
    json_doc_t doc;
    if (!parse_symbol_doc(out_len, &doc, error)) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect source symbols";
        return false;
    }
    uint32_t symtab_id = find_top_field(&doc, "symbolTable");
    const json_node_t *symtab = json_get(&doc, symtab_id);
    if (symtab == NULL || symtab->kind != JSON_OBJECT) {
        *error = "prover output missing symbolTable";
        return false;
    }
    return true;
}

static bool inspect_file(const promise_opts_t *opts, const char *path, bool is_source, uint32_t unit,
                         const char **error)
{
    size_t out_len = 0U;
    int exit_code = -1;
    build_args(opts, path);
    if (!run_symbol_call(opts, error, &out_len, &exit_code)) {
        return false;
    }
    json_doc_t doc;
    if (!parse_symbol_doc(out_len, &doc, error)) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect source symbols";
        return false;
    }
    uint32_t symtab_id = find_top_field(&doc, "symbolTable");
    return scan_symbol_table(&doc, symtab_id, is_source, unit, error);
}

static void copy_stderr_tail(char *err_out, size_t err_cap)
{
    if (err_out != NULL && err_cap > 0U) {
        (void)snprintf(err_out, err_cap, "%s", g_symbol_stderr);
    }
}

bool promise_audit_symbols(const promise_opts_t *opts, const char **error, char *err_out, size_t err_cap)
{
    promise_defs_reset();
    uint32_t unit = 0U;
    if (!inspect_file(opts, opts->input_path, false, unit++, error)) {
        copy_stderr_tail(err_out, err_cap);
        return false;
    }
    const promise_source_list_t *sources = promise_sources_active();
    for (uint32_t idx = 0U; idx < sources->count; idx++) {
        if (!inspect_file(opts, sources->items[idx].file_path, true, unit++, error)) {
            copy_stderr_tail(err_out, err_cap);
            return false;
        }
    }
    if (!inspect_combined(opts, error)) {
        copy_stderr_tail(err_out, err_cap);
        return false;
    }
    return true;
}
