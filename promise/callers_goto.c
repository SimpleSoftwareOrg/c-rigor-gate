#include "callers.h"

#include "guard.h"
#include "json.h"
#include "library_rules.h"
#include "refusal.h"

#include <stdio.h>
#include <string.h>

#define GOTO_FUNCTIONS_MAX 8192U

static char *g_goto_argv[512];
static char g_goto_names[GOTO_FUNCTIONS_MAX][PROMISE_PROP_MAX];
static uint32_t g_goto_nodes[GOTO_FUNCTIONS_MAX];
static bool g_goto_seen[GOTO_FUNCTIONS_MAX];
static uint32_t g_goto_queue[GOTO_FUNCTIONS_MAX];
static char g_goto_error[PROMISE_REASON_MAX];
static char g_goto_file[PROMISE_PATH_MAX];
static char g_goto_callee[PROMISE_PROP_MAX];
static char g_goto_instruction[64];
static char g_goto_category[64];
static char g_goto_call_file[PROMISE_PATH_MAX];
static char g_goto_call_function[PROMISE_NAME_MAX];
static char g_goto_call_line[32];
static char g_goto_discover_file[PROMISE_PATH_MAX];
static char g_goto_library[PROMISE_PROP_MAX + 32U];
static callers_outside_t g_goto_outside;

static bool goto_fail(const char *message, const char **error)
{
    (void)snprintf(g_goto_error, sizeof g_goto_error, "%s", message);
    *error = g_goto_error;
    return false;
}

static uint32_t goto_top_field(const json_doc_t *doc, const char *key)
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

static bool goto_node_bool(const json_doc_t *doc, uint32_t object, const char *key, bool *out)
{
    uint32_t id = json_obj_find(doc, object, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_BOOL) {
        return false;
    }
    *out = node->val_len == 4U && memcmp(doc->text + node->val_off, "true", 4U) == 0;
    return true;
}

static bool goto_copy_string(const json_doc_t *doc, uint32_t object, const char *key, char *out, size_t cap)
{
    uint32_t id = json_obj_find(doc, object, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static uint32_t goto_sub_elem(const json_doc_t *doc, uint32_t object, uint32_t index)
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

typedef enum {
    GOTO_NAME_FOUND = 0,
    GOTO_NAME_NONE,
    GOTO_NAME_UNREADABLE
} goto_name_t;

static goto_name_t goto_name_for_node(const json_doc_t *doc, uint32_t node, char *out, size_t cap)
{
    if (node == JSON_NONE) {
        return GOTO_NAME_UNREADABLE;
    }
    if (!json_str_equals(doc, json_obj_find(doc, node, "id"), "symbol")) {
        return GOTO_NAME_NONE;
    }
    uint32_t named = json_obj_find(doc, node, "namedSub");
    uint32_t entry = json_obj_find(doc, named, "identifier");
    uint32_t identifier = json_obj_find(doc, entry, "id");
    const json_node_t *text = json_get(doc, identifier);
    if (text == NULL || text->kind != JSON_STRING || (size_t)text->val_len >= cap) {
        return GOTO_NAME_UNREADABLE;
    }
    (void)json_copy_string(doc, text->val_off, text->val_len, out, cap);
    return GOTO_NAME_FOUND;
}

static bool goto_allowed_builtin(const char *name)
{
    static const char *const names[] = {
        "__builtin_offsetof", "__builtin_expect", "__builtin_add_overflow", "__builtin_sub_overflow",
        "__builtin_mul_overflow", "__builtin_trap"
    };
    for (size_t index = 0U; index < sizeof names / sizeof names[0]; index++) {
        if (strcmp(name, names[index]) == 0) {
            return true;
        }
    }
    return false;
}

static bool goto_restricted_builtin(const char *name)
{
    static const char *const prefixes[] = {"__builtin_", "__sync_", "__atomic_", "__c11_", "__CPROVER_"};
    for (size_t index = 0U; index < sizeof prefixes / sizeof prefixes[0]; index++) {
        size_t length = strlen(prefixes[index]);
        if (strncmp(name, prefixes[index], length) == 0) {
            return true;
        }
    }
    return false;
}

static const char *goto_cannot_follow(const char *name)
{
    if (strcmp(name, "abort") == 0 || strcmp(name, "exit") == 0 || strcmp(name, "_Exit") == 0 ||
        strcmp(name, "malloc") == 0) {
        return name;
    }
    if (strcmp(name, "__assert_fail") == 0) {
        return "assert";
    }
    return NULL;
}

static void note_called_promise(const char *name)
{
    int promise = callers_promise_named(name);
    if (promise >= 0 && !callers_context()->promises[promise].binding.valid) {
        callers_note_unbound(&callers_context()->promises[promise]);
    }
}

static bool is_promised_name(const char *name)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (strcmp(promise->name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool goto_parse_line(const char *text, uint32_t *out)
{
    if (text[0] == '\0') {
        return false;
    }
    uint32_t value = 0U;
    for (size_t index = 0U; text[index] != '\0'; index++) {
        if (text[index] < '0' || text[index] > '9' || value > 429496729U) {
            return false;
        }
        value = value * 10U + (uint32_t)(text[index] - '0');
    }
    *out = value;
    return true;
}

static bool goto_caller_location(const json_doc_t *doc, uint32_t ins, uint32_t *line)
{
    callers_context_t *context = callers_context();
    uint32_t location = json_obj_find(doc, ins, "sourceLocation");
    if (!goto_copy_string(doc, location, "file", g_goto_call_file, sizeof g_goto_call_file) ||
        !goto_copy_string(doc, location, "function", g_goto_call_function, sizeof g_goto_call_function) ||
        !goto_copy_string(doc, location, "line", g_goto_call_line, sizeof g_goto_call_line)) {
        return false;
    }
    return strcmp(g_goto_call_function, context->caller.program_name) == 0 && goto_parse_line(g_goto_call_line, line);
}

static bool goto_enqueue(uint32_t count, const char *name, uint32_t *tail)
{
    for (uint32_t index = 0U; index < count; index++) {
        if (strcmp(g_goto_names[index], name) != 0) {
            continue;
        }
        if (!g_goto_seen[index]) {
            g_goto_seen[index] = true;
            g_goto_queue[(*tail)++] = index;
        }
        return true;
    }
    return false;
}

typedef struct {
    bool has_construct;
    bool has_no_body;
    char no_body_name[PROMISE_NAME_MAX];
} goto_state_t;

static bool goto_call_instruction(const json_doc_t *doc, uint32_t ins, bool from_harness, goto_state_t *state,
                                  uint32_t count, uint32_t *tail, const char **error)
{
    uint32_t code = json_obj_find(doc, ins, "code");
    uint32_t callee = goto_sub_elem(doc, code, 1U);
    char *name = g_goto_callee;
    goto_name_t named = goto_name_for_node(doc, callee, name, PROMISE_PROP_MAX);
    if (named == GOTO_NAME_UNREADABLE) {
        return goto_fail("a call in the prover's program has no readable name", error);
    }
    if (named == GOTO_NAME_NONE) {
        state->has_construct = true;
        return true;
    }
    if (!from_harness) {
        note_called_promise(name);
    }
    uint32_t line = 0U;
    if (!from_harness && is_promised_name(name) && goto_caller_location(doc, ins, &line)) {
        if (!callers_add_construct_call(name, g_goto_call_file, line, error)) {
            return false;
        }
    }
    const char *stop = goto_cannot_follow(name);
    if (!from_harness && stop != NULL) {
        state->has_construct = true;
    }
    if (!from_harness && goto_restricted_builtin(name) && !goto_allowed_builtin(name)) {
        state->has_construct = true;
    }
    if (!goto_enqueue(count, name, tail)) {
        return goto_fail("the prover's program calls a function that it does not list", error);
    }
    return true;
}

static void goto_assert_state(const json_doc_t *doc, uint32_t location, goto_state_t *state)
{
    g_goto_category[0] = '\0';
    uint32_t prop = json_obj_find(doc, location, "propertyClass");
    const json_node_t *prop_node = json_get(doc, prop);
    if (prop_node != NULL && prop_node->kind == JSON_STRING && (size_t)prop_node->val_len < sizeof g_goto_category) {
        (void)json_copy_string(doc, prop_node->val_off, prop_node->val_len, g_goto_category, sizeof g_goto_category);
    }
    if (strcmp(g_goto_category, "assertion") == 0) {
        state->has_construct = true;
    }
}

static bool goto_inspect_instruction(const json_doc_t *doc, uint32_t ins, bool from_harness, goto_state_t *state,
                                     uint32_t count, uint32_t *tail, const char **error)
{
    if (!goto_copy_string(doc, ins, "instructionId", g_goto_instruction, sizeof g_goto_instruction)) {
        return goto_fail("prover goto instruction is damaged", error);
    }
    uint32_t location = json_obj_find(doc, ins, "sourceLocation");
    if (!from_harness) {
        bool hazard = false;
        if (!callers_escape_instruction(doc, ins, &hazard, error)) {
            return false;
        }
        if (hazard) {
            callers_context()->state_hazard = true;
        }
    }
    if (strcmp(g_goto_instruction, "ASSERT") == 0 && !from_harness) {
        goto_assert_state(doc, location, state);
    }
    if (strcmp(g_goto_instruction, "FUNCTION_CALL") == 0) {
        return goto_call_instruction(doc, ins, from_harness, state, count, tail, error);
    }
    return true;
}

/* The prover brings this body, and nobody compared it with the C library. */
static void refuse_library(const char *name, goto_state_t *state)
{
    state->has_construct = true;
    promise_refuse(REFUSE_LIBRARY, NULL, "the prover", 0U, name);
}

static bool goto_inspect_function(const json_doc_t *doc, uint32_t index, goto_state_t *state, uint32_t count,
                                  uint32_t *tail, const char **error)
{
    uint32_t node = g_goto_nodes[index];
    bool internal = false;
    bool body = false;
    if (!goto_node_bool(doc, node, "isInternal", &internal) || !goto_node_bool(doc, node, "isBodyAvailable", &body)) {
        return goto_fail("prover goto function entry is damaged", error);
    }
    const char *name = g_goto_names[index];
    if (!body && !internal && strncmp(name, "__CPROVER_", 10U) != 0 && !goto_allowed_builtin(name)) {
        state->has_no_body = true;
        (void)snprintf(state->no_body_name, sizeof state->no_body_name, "%s", name);
    }
    uint32_t instructions_id = json_obj_find(doc, node, "instructions");
    const json_node_t *instructions = json_get(doc, instructions_id);
    if (instructions == NULL || instructions->kind != JSON_ARRAY) {
        return !body || goto_fail("prover goto function entry is damaged", error);
    }
    (void)snprintf(g_goto_library, sizeof g_goto_library, "<builtin-library-%s>", name);
    for (uint32_t ins = instructions->first_child; ins != JSON_NONE; ins = json_get(doc, ins)->next_sibling) {
        uint32_t location = json_obj_find(doc, ins, "sourceLocation");
        g_goto_file[0] = '\0';
        (void)goto_copy_string(doc, location, "file", g_goto_file, sizeof g_goto_file);
        if (strcmp(g_goto_file, g_goto_library) == 0 && library_kind(name) == LIBRARY_UNKNOWN) {
            refuse_library(name, state);
        }
        bool from_harness = strcmp(g_goto_file, PROMISE_HARNESS_FILE) == 0;
        if (!goto_inspect_instruction(doc, ins, from_harness, state, count, tail, error)) {
            return false;
        }
    }
    return true;
}

static bool goto_run_program(const promise_opts_t *opts, json_doc_t *doc, const char **error)
{
    int argc = 0;
    g_goto_argv[argc++] = (char *)opts->cbmc_path;
    g_goto_argv[argc++] = (char *)"--c17";
    g_goto_argv[argc++] = (char *)"--arch";
    g_goto_argv[argc++] = (char *)opts->arch;
    g_goto_argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    g_goto_argv[argc++] = (char *)"--drop-unused-functions";
    g_goto_argv[argc++] = (char *)"--function";
    g_goto_argv[argc++] = (char *)"ctest_callers_entry";
    g_goto_argv[argc++] = (char *)"--show-goto-functions";
    g_goto_argv[argc++] = (char *)"--json-ui";
    argc = callers_inputs_append(g_goto_argv, argc);
    g_goto_argv[argc] = NULL;
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_goto_argv, true, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    if (!json_parse(promise_stdout_buf(), out_len, doc)) {
        return goto_fail(json_last_error(), error);
    }
    if (!promise_cbmc_check_messages(doc, error)) {
        return false;
    }
    if (exit_code != 0) {
        return goto_fail("prover failed to inspect goto functions", error);
    }
    return true;
}

static bool goto_functions_array(const json_doc_t *doc, const char **error, uint32_t *out_count)
{
    uint32_t functions_id = goto_top_field(doc, "functions");
    const json_node_t *functions = json_get(doc, functions_id);
    if (functions == NULL || functions->kind != JSON_ARRAY) {
        return goto_fail("prover output missing functions array", error);
    }
    uint32_t count = 0U;
    for (uint32_t node = functions->first_child; node != JSON_NONE; node = json_get(doc, node)->next_sibling) {
        if (count >= GOTO_FUNCTIONS_MAX) {
            return goto_fail("too many functions in goto program", error);
        }
        if (!goto_copy_string(doc, node, "name", g_goto_names[count], PROMISE_PROP_MAX)) {
            return goto_fail("a function in the prover's program has no readable name", error);
        }
        g_goto_nodes[count] = node;
        g_goto_seen[count] = false;
        count++;
    }
    *out_count = count;
    return true;
}

static bool goto_walk(const json_doc_t *doc, uint32_t count, goto_state_t *state, const char **error)
{
    uint32_t head = 0U;
    uint32_t tail = 0U;
    if (!goto_enqueue(count, "ctest_callers_entry", &tail)) {
        return goto_fail("caller entry function missing from goto program", error);
    }
    while (head < tail) {
        uint32_t index = g_goto_queue[head++];
        if (!goto_inspect_function(doc, index, state, count, &tail, error)) {
            return false;
        }
    }
    return true;
}

bool callers_goto_audit(bool *has_construct, bool *has_no_body, char *no_body_name, size_t no_body_cap,
                        const char **error)
{
    callers_context_t *context = callers_context();
    const promise_opts_t *opts = context->proof_opts;
    json_doc_t doc;
    memset(&doc, 0, sizeof doc);
    uint32_t count = 0U;
    goto_state_t state;
    memset(&state, 0, sizeof state);
    if (!callers_escape_prepare(opts, error) || !goto_run_program(opts, &doc, error) ||
        !goto_functions_array(&doc, error, &count) || !goto_walk(&doc, count, &state, error)) {
        json_free(&doc);
        return false;
    }
    json_free(&doc);
    *has_construct = state.has_construct;
    *has_no_body = state.has_no_body;
    (void)snprintf(no_body_name, no_body_cap, "%s", state.no_body_name);
    return true;
}

static bool goto_run_discovery(const promise_opts_t *opts, json_doc_t *doc, const char **error)
{
    callers_context_t *context = callers_context();
    int argc = 0;
    g_goto_argv[argc++] = (char *)opts->cbmc_path;
    g_goto_argv[argc++] = (char *)"--c17";
    g_goto_argv[argc++] = (char *)"--arch";
    g_goto_argv[argc++] = (char *)opts->arch;
    g_goto_argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    g_goto_argv[argc++] = (char *)"--show-goto-functions";
    g_goto_argv[argc++] = (char *)"--json-ui";
    for (uint32_t index = 0U; index < context->source_count; index++) {
        g_goto_argv[argc++] = (char *)context->sources[index].input_path;
    }
    g_goto_argv[argc] = NULL;
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_goto_argv, true, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    if (!json_parse(promise_stdout_buf(), out_len, doc)) {
        return goto_fail(json_last_error(), error);
    }
    if (!promise_cbmc_check_messages(doc, error)) {
        return false;
    }
    if (exit_code != 0) {
        return goto_fail("prover failed to inspect goto functions", error);
    }
    return true;
}

static bool goto_static_shadow(uint32_t source_index, const char *name)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && def->is_static && strcmp(def->name, name) == 0) {
            return true;
        }
    }
    return false;
}

static void goto_mark_def(callers_def_t *def, const char *callee, const json_doc_t *doc, uint32_t ins)
{
    def->uses_program = true;
    if (def->trigger_callee[0] != '\0') {
        return;
    }
    (void)snprintf(def->trigger_callee, sizeof def->trigger_callee, "%.*s",
                   (int)(sizeof def->trigger_callee - 1U), callee);
    (void)snprintf(def->trigger_file, sizeof def->trigger_file, "%s", def->file);
    def->trigger_line = def->line;
    uint32_t location = json_obj_find(doc, ins, "sourceLocation");
    uint32_t line = 0U;
    if (goto_copy_string(doc, location, "line", g_goto_call_line, sizeof g_goto_call_line) &&
        goto_parse_line(g_goto_call_line, &line)) {
        def->trigger_line = line;
    }
    if (goto_copy_string(doc, location, "file", g_goto_call_file, sizeof g_goto_call_file) &&
        g_goto_call_file[0] != '\0') {
        (void)snprintf(def->trigger_file, sizeof def->trigger_file, "%s", g_goto_call_file);
    }
}

static bool goto_same_function(const char *defined, const char *program)
{
    size_t length = strlen(defined);
    return strncmp(program, defined, length) == 0 && (program[length] == '\0' || strncmp(program + length, "$link", 5U) == 0);
}

static bool goto_add_call(const json_doc_t *doc, uint32_t ins, const callers_def_t *def, const char *program,
                          const char **error)
{
    memset(&g_goto_outside, 0, sizeof g_goto_outside);
    g_goto_outside.in_program = def != NULL;
    if (def != NULL) {
        (void)snprintf(g_goto_outside.caller, sizeof g_goto_outside.caller, "%s", def->name);
        (void)snprintf(g_goto_outside.program, sizeof g_goto_outside.program, "%.*s",
                       (int)(sizeof g_goto_outside.program - 1U), program);
    }
    uint32_t location = json_obj_find(doc, ins, "sourceLocation");
    (void)snprintf(g_goto_outside.callee, sizeof g_goto_outside.callee, "%.*s",
                   (int)(sizeof g_goto_outside.callee - 1U), g_goto_callee);
    if (!goto_copy_string(doc, location, "line", g_goto_call_line, sizeof g_goto_call_line) ||
        !goto_parse_line(g_goto_call_line, &g_goto_outside.line) ||
        !goto_copy_string(doc, location, "file", g_goto_outside.file, sizeof g_goto_outside.file)) {
        return goto_fail("a call of a promised function has no place in a source", error);
    }
    return callers_add_outside_use(&g_goto_outside, error);
}

static bool goto_discover_call(const json_doc_t *doc, uint32_t ins, const char *function_name, const char **error)
{
    callers_context_t *context = callers_context();
    uint32_t code = json_obj_find(doc, ins, "code");
    uint32_t callee = goto_sub_elem(doc, code, 1U);
    goto_name_t named = goto_name_for_node(doc, callee, g_goto_callee, sizeof g_goto_callee);
    if (named == GOTO_NAME_UNREADABLE) {
        return goto_fail("a call in the prover's program has no readable name", error);
    }
    if (named == GOTO_NAME_NONE || !is_promised_name(g_goto_callee)) {
        return true;
    }
    g_goto_discover_file[0] = '\0';
    uint32_t location = json_obj_find(doc, ins, "sourceLocation");
    bool has_file = goto_copy_string(doc, location, "file", g_goto_discover_file,
                                     sizeof g_goto_discover_file) && g_goto_discover_file[0] != '\0';
    bool file_match = false;
    if (has_file) {
        for (uint32_t index = 0U; index < context->def_count; index++) {
            callers_def_t *def = &context->defs[index];
            if (goto_same_function(def->name, function_name) && strcmp(def->file, g_goto_discover_file) == 0) {
                file_match = true;
                break;
            }
        }
    }
    bool is_known = false;
    bool is_added = false;
    for (uint32_t index = 0U; index < context->def_count; index++) {
        callers_def_t *def = &context->defs[index];
        if (!goto_same_function(def->name, function_name)) {
            continue;
        }
        if (has_file && file_match && strcmp(def->file, g_goto_discover_file) != 0) {
            continue;
        }
        is_known = true;
        if (!goto_static_shadow(def->source_index, g_goto_callee)) {
            goto_mark_def(def, g_goto_callee, doc, ins);
            if (!is_added && !goto_add_call(doc, ins, def, function_name, error)) {
                return false;
            }
            is_added = true;
        }
    }
    return is_known || goto_add_call(doc, ins, NULL, function_name, error);
}

static bool goto_discover_function(const json_doc_t *doc, uint32_t index, const char **error)
{
    uint32_t node = g_goto_nodes[index];
    bool body = false;
    if (!goto_node_bool(doc, node, "isBodyAvailable", &body)) {
        return goto_fail("prover goto function entry is damaged", error);
    }
    uint32_t instructions_id = json_obj_find(doc, node, "instructions");
    const json_node_t *instructions = json_get(doc, instructions_id);
    if (instructions == NULL || instructions->kind != JSON_ARRAY) {
        return !body || goto_fail("prover goto function entry is damaged", error);
    }
    for (uint32_t ins = instructions->first_child; ins != JSON_NONE; ins = json_get(doc, ins)->next_sibling) {
        if (!goto_copy_string(doc, ins, "instructionId", g_goto_instruction, sizeof g_goto_instruction)) {
            return goto_fail("prover goto instruction is damaged", error);
        }
        if (strcmp(g_goto_instruction, "FUNCTION_CALL") == 0 &&
            !goto_discover_call(doc, ins, g_goto_names[index], error)) {
            return false;
        }
    }
    return true;
}

bool callers_goto_discover(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_opts_t *opts = context->proof_opts;
    json_doc_t doc;
    memset(&doc, 0, sizeof doc);
    uint32_t count = 0U;
    if (!goto_run_discovery(opts, &doc, error)) {
        json_free(&doc);
        return false;
    }
    if (!goto_functions_array(&doc, error, &count)) {
        json_free(&doc);
        return false;
    }
    for (uint32_t index = 0U; index < count; index++) {
        if (!goto_discover_function(&doc, index, error)) {
            json_free(&doc);
            return false;
        }
    }
    json_free(&doc);
    return true;
}
