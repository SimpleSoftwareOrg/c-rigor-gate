#include "callers.h"

#include "json.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    bool seen;
    bool has_assertion;
    bool has_input;
    char file[PROMISE_PATH_MAX];
    uint32_t line;
    promise_field_t fields[PROMISE_MAX_FIELDS];
    uint32_t field_count;
} callee_failure_t;

typedef struct {
    bool seen;
    char file[PROMISE_PATH_MAX];
    uint32_t line;
} global_failure_t;

static char *g_proof_argv[512];
static char g_proof_error[PROMISE_REASON_MAX];
static char g_proof_unwind[32];
static char g_proof_property[PROMISE_PROP_MAX];
static char g_proof_description[PROMISE_PROP_MAX];
static callee_failure_t g_failures[CALLERS_MAX_PROMISES];
static global_failure_t g_global_failure;
static bool g_judged[CALLERS_MAX_PROMISES];
static promise_entry_t g_trace_entry;
static char g_proof_step_type[64];
static char g_proof_function_name[PROMISE_PROP_MAX];
static char g_proof_location_file[PROMISE_PATH_MAX];
static char g_proof_location_line[32];
static char g_proof_status[32];
static char g_proof_site_file[PROMISE_PATH_MAX];
static char g_proof_callee[PROMISE_NAME_MAX];
static char g_proof_marker[PROMISE_PROP_MAX];
static char g_proof_prefix[PROMISE_NAME_MAX + 16U];

static bool proof_fail(const char *message, const char **error)
{
    (void)snprintf(g_proof_error, sizeof g_proof_error, "%s", message);
    *error = g_proof_error;
    return false;
}

static bool proof_copy_string(const json_doc_t *doc, uint32_t object, const char *key, char *out, size_t cap)
{
    uint32_t id = json_obj_find(doc, object, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static bool proof_parse_u32(const char *text, uint32_t *out)
{
    if (text == NULL || text[0] == '\0') {
        return false;
    }
    uint32_t value = 0U;
    for (size_t index = 0U; text[index] != '\0'; index++) {
        if (text[index] < '0' || text[index] > '9' || value > 429496728U) {
            return false;
        }
        value = value * 10U + (uint32_t)(text[index] - '0');
    }
    *out = value;
    return true;
}

static bool proof_item_property(const json_doc_t *doc, uint32_t item, const char **error)
{
    if (!proof_copy_string(doc, item, "property", g_proof_property, sizeof g_proof_property)) {
        return proof_fail("prover result item missing property", error);
    }
    g_proof_description[0] = '\0';
    (void)proof_copy_string(doc, item, "description", g_proof_description, sizeof g_proof_description);
    return true;
}

static bool starts_with(const char *text, const char *prefix)
{
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static bool promise_property_matches(const callers_promise_t *promise)
{
    (void)snprintf(g_proof_marker, sizeof g_proof_marker, "ctest_callers_requires_%s", promise->name);
    if (strcmp(g_proof_description, g_proof_marker) == 0) {
        return true;
    }
    (void)snprintf(g_proof_prefix, sizeof g_proof_prefix, "%s.", promise->name);
    if (starts_with(g_proof_property, g_proof_prefix)) {
        return true;
    }
    (void)snprintf(g_proof_prefix, sizeof g_proof_prefix, "%s_requires.", promise->name);
    return starts_with(g_proof_property, g_proof_prefix);
}

static int promise_for_property(void)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (promise_property_matches(promise)) {
            return (int)index;
        }
    }
    return -1;
}

static bool step_matches_callee(const json_doc_t *doc, uint32_t step, const char *callee)
{
    uint32_t function_id = json_obj_find(doc, step, "function");
    g_proof_function_name[0] = '\0';
    bool matched = proof_copy_string(doc, function_id, "displayName", g_proof_function_name,
                                     sizeof g_proof_function_name) &&
                   strcmp(g_proof_function_name, callee) == 0;
    if (!matched && !proof_copy_string(doc, function_id, "identifier", g_proof_function_name,
                                       sizeof g_proof_function_name)) {
        return false;
    }
    return matched || strcmp(g_proof_function_name, callee) == 0;
}

static bool trace_call_site(const json_doc_t *doc, uint32_t item, const char *callee, char *file, size_t file_cap,
                            uint32_t *line)
{
    uint32_t trace_id = json_obj_find(doc, item, "trace");
    const json_node_t *trace = json_get(doc, trace_id);
    if (trace == NULL || trace->kind != JSON_ARRAY) {
        return false;
    }
    bool found = false;
    for (uint32_t step = trace->first_child; step != JSON_NONE; step = json_get(doc, step)->next_sibling) {
        if (!proof_copy_string(doc, step, "stepType", g_proof_step_type, sizeof g_proof_step_type) ||
            strcmp(g_proof_step_type, "function-call") != 0 || !step_matches_callee(doc, step, callee)) {
            continue;
        }
        uint32_t location = json_obj_find(doc, step, "sourceLocation");
        if (proof_copy_string(doc, location, "file", g_proof_location_file, sizeof g_proof_location_file) &&
            proof_copy_string(doc, location, "line", g_proof_location_line, sizeof g_proof_location_line) &&
            proof_parse_u32(g_proof_location_line, line)) {
            (void)snprintf(file, file_cap, "%s", g_proof_location_file);
            found = true;
        }
    }
    return found;
}

static void failure_store_input(uint32_t promise_index, const json_doc_t *doc, uint32_t item)
{
    callee_failure_t *failure = &g_failures[promise_index];
    bool assertion = strstr(g_proof_property, ".assertion.") != NULL ||
                     starts_with(g_proof_description, "ctest_callers_requires_");
    if (!assertion && failure->has_input) {
        return;
    }
    memset(&g_trace_entry, 0, sizeof g_trace_entry);
    promise_extract_trace_values(doc, item, &g_trace_entry);
    failure->field_count = g_trace_entry.given_count;
    for (uint32_t index = 0U; index < g_trace_entry.given_count; index++) {
        failure->fields[index] = g_trace_entry.given[index];
    }
    failure->has_assertion = failure->has_assertion || assertion;
    failure->has_input = true;
}

static void store_global_failure(const json_doc_t *doc, uint32_t item)
{
    if (g_global_failure.seen) {
        return;
    }
    g_global_failure.seen = true;
    g_global_failure.file[0] = '\0';
    g_global_failure.line = 0U;
    char line_text[32];
    uint32_t location = json_obj_find(doc, item, "sourceLocation");
    (void)proof_copy_string(doc, location, "file", g_global_failure.file, sizeof g_global_failure.file);
    if (proof_copy_string(doc, location, "line", line_text, sizeof line_text)) {
        (void)proof_parse_u32(line_text, &g_global_failure.line);
    }
}

/* A fault in the `requires` that the caller itself assumes is not one of a call. */
static bool is_own_requires(void)
{
    const callers_promise_t *own = callers_context()->caller.promise;
    if (own == NULL) {
        return false;
    }
    (void)snprintf(g_proof_prefix, sizeof g_proof_prefix, "%s_requires.", own->name);
    return starts_with(g_proof_property, g_proof_prefix);
}

static void store_callee_failure(uint32_t promise_index, const json_doc_t *doc, uint32_t item)
{
    callee_failure_t *failure = &g_failures[promise_index];
    uint32_t site_line = 0U;
    (void)snprintf(g_proof_callee, sizeof g_proof_callee, "%s", callers_context()->promises[promise_index].name);
    bool traced = trace_call_site(doc, item, g_proof_callee, g_proof_site_file, sizeof g_proof_site_file, &site_line);
    if ((traced || !failure->seen) && (!failure->seen || site_line != 0U)) {
        (void)snprintf(failure->file, sizeof failure->file, "%s", g_proof_site_file);
        failure->line = site_line;
    }
    failure->seen = true;
    failure_store_input(promise_index, doc, item);
}

/* The prover names every assertion of its program, also the ones that hold. */
static bool note_judged(const json_doc_t *doc, uint32_t item, const char **error)
{
    if (!proof_item_property(doc, item, error)) {
        return false;
    }
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        (void)snprintf(g_proof_marker, sizeof g_proof_marker, "ctest_callers_requires_%s", context->promises[index].name);
        g_judged[index] = g_judged[index] || strcmp(g_proof_description, g_proof_marker) == 0;
    }
    return true;
}

/* C and the compiler define what these give. A number with a fraction that does not fit the integer is undefined, so it stays a fault. */
static bool is_integer_conversion(void)
{
    static const char *const kinds[] = {"signed to signed", "signed to unsigned", "unsigned to signed", "unsigned to unsigned"};
    static const char begin[] = "arithmetic overflow on ";
    if (strstr(g_proof_property, ".overflow.") == NULL || !starts_with(g_proof_description, begin)) {
        return false;
    }
    const char *kind = g_proof_description + sizeof begin - 1U;
    for (size_t index = 0U; index < sizeof kinds / sizeof kinds[0]; index++) {
        if (starts_with(kind, kinds[index]) && starts_with(kind + strlen(kinds[index]), " type conversion")) {
            return true;
        }
    }
    return false;
}

static bool process_failure(const json_doc_t *doc, uint32_t item, bool *has_bound, bool *has_unknown,
                            const char **error)
{
    if (!proof_item_property(doc, item, error)) {
        return false;
    }
    if (promise_is_unwind_failure(doc, item) || strstr(g_proof_property, "recursion") != NULL) {
        *has_bound = true;
        return true;
    }
    if (strstr(g_proof_property, ".no-body.") != NULL || is_integer_conversion()) {
        return true;
    }
    if (strcmp(g_proof_property, "ctest_callers_unknown") == 0) {
        *has_unknown = true;
        return true;
    }
    int promise_index = promise_for_property();
    if (promise_index < 0 || is_own_requires()) {
        store_global_failure(doc, item);
    }
    if (promise_index < 0) {
        return true;
    }
    store_callee_failure((uint32_t)promise_index, doc, item);
    return true;
}

static int promise_index_for_call(const callers_call_t *call)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        if (strcmp(context->promises[index].name, call->callee) == 0) {
            return (int)index;
        }
    }
    return -1;
}

static bool every_call_judged(const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        const callers_call_t *call = &context->caller.calls[index];
        int promise = promise_index_for_call(call);
        if (!call->indirect && !call->construct && promise >= 0 && context->promises[promise].binding.valid &&
            !g_judged[promise]) {
            return proof_fail("prover output has no result for a promised call", error);
        }
    }
    return true;
}

static bool parse_result_items(const json_doc_t *doc, uint32_t result_id, bool expect_ok, bool *has_bound,
                               bool *has_unknown, const char **error)
{
    bool any_failure = false;
    const json_node_t *result = json_get(doc, result_id);
    if (result == NULL || result->kind != JSON_ARRAY) {
        return proof_fail("prover output missing result array", error);
    }
    for (uint32_t item = result->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        if (!proof_copy_string(doc, item, "status", g_proof_status, sizeof g_proof_status)) {
            return proof_fail("prover result item missing status", error);
        }
        if (!note_judged(doc, item, error)) {
            return false;
        }
        if (strcmp(g_proof_status, "SUCCESS") == 0) {
            continue;
        }
        if (strcmp(g_proof_status, "UNKNOWN") == 0) {
            *has_unknown = true;
            continue;
        }
        if (strcmp(g_proof_status, "FAILURE") != 0) {
            return proof_fail("prover result item has unfinished status", error);
        }
        any_failure = true;
        if (!process_failure(doc, item, has_bound, has_unknown, error)) {
            return false;
        }
    }
    if (any_failure == expect_ok) {
        return proof_fail("prover result disagrees with its own status", error);
    }
    return every_call_judged(error);
}

static void copy_failure_input(callers_call_t *call, const callee_failure_t *failure)
{
    call->given_count = failure->field_count;
    for (uint32_t index = 0U; index < failure->field_count; index++) {
        call->given[index] = failure->fields[index];
    }
}

static void mark_call(callers_call_t *call, callers_word_t word, const char *reason)
{
    call->word = word;
    (void)snprintf(call->reason, sizeof call->reason, "%s", reason != NULL ? reason : "");
    if (word != CALLERS_WORD_NOT_SHOWN) {
        call->given_count = 0U;
    }
}

static void mark_failure_calls(const callee_failure_t *failure, uint32_t promise_index, callers_call_t *call,
                               bool *exact)
{
    if (strcmp(call->file, failure->file) != 0 || call->line != failure->line) {
        return;
    }
    mark_call(call, CALLERS_WORD_NOT_SHOWN, "");
    copy_failure_input(call, failure);
    exact[promise_index] = true;
}

static void apply_proof_call(callers_call_t *call, int promise_index, bool has_bound, bool has_unknown,
                             bool *exact)
{
    const callee_failure_t *failure = &g_failures[promise_index];
    if (failure->seen) {
        if (!exact[promise_index] && strcmp(call->file, failure->file) == 0 &&
            call->line == failure->line) {
            mark_call(call, CALLERS_WORD_NOT_SHOWN, "");
            copy_failure_input(call, failure);
            exact[promise_index] = true;
            return;
        }
        if (call->coverage_seen && call->coverage_hits == 0U) {
            mark_call(call, CALLERS_WORD_UNDECIDED, "unreachable");
        } else {
            mark_call(call, CALLERS_WORD_UNDECIDED, "no-verdict");
        }
        return;
    }
    if (has_bound) {
        mark_call(call, CALLERS_WORD_UNDECIDED, "bound");
    } else if (has_unknown && !callers_context()->has_fault) {
        mark_call(call, CALLERS_WORD_UNDECIDED, "no-verdict");
    } else if (call->coverage_seen && call->coverage_hits > 0U) {
        mark_call(call, CALLERS_WORD_SHOWN, "");
    } else {
        mark_call(call, CALLERS_WORD_UNDECIDED, "unreachable");
    }
}

static void apply_proof_results(bool has_bound, bool has_unknown)
{
    callers_context_t *context = callers_context();
    bool exact[CALLERS_MAX_PROMISES];
    memset(exact, 0, sizeof exact);
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        int promise_index = promise_index_for_call(call);
        if (call->indirect || call->construct || promise_index < 0 ||
            !context->promises[promise_index].binding.valid) {
            continue;
        }
        call->word = CALLERS_WORD_UNDECIDED;
        (void)snprintf(call->reason, sizeof call->reason, "no-verdict");
        if (g_failures[promise_index].seen) {
            mark_failure_calls(&g_failures[promise_index], (uint32_t)promise_index, call, exact);
        }
    }
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        int promise_index = promise_index_for_call(call);
        if (call->indirect || call->construct || promise_index < 0 ||
            !context->promises[promise_index].binding.valid || call->word == CALLERS_WORD_NOT_SHOWN) {
            continue;
        }
        apply_proof_call(call, promise_index, has_bound, has_unknown, exact);
    }
}

int callers_common_proof_args(char **argv, const promise_opts_t *opts)
{
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    argv[argc++] = (char *)"--nondet-static";
    argv[argc++] = (char *)"--function";
    argv[argc++] = (char *)"ctest_callers_entry";
    argv[argc++] = (char *)"--json-ui";
    return argc;
}

static void proof_args(const promise_opts_t *opts)
{
    int argc = callers_common_proof_args(g_proof_argv, opts);
    g_proof_argv[argc++] = (char *)"--bounds-check";
    g_proof_argv[argc++] = (char *)"--pointer-check";
    g_proof_argv[argc++] = (char *)"--pointer-overflow-check";
    g_proof_argv[argc++] = (char *)"--signed-overflow-check";
    g_proof_argv[argc++] = (char *)"--conversion-check";
    g_proof_argv[argc++] = (char *)"--div-by-zero-check";
    g_proof_argv[argc++] = (char *)"--undefined-shift-check";
    g_proof_argv[argc++] = (char *)"--memory-leak-check";
    g_proof_argv[argc++] = (char *)"--unwinding-assertions";
    g_proof_argv[argc++] = (char *)"--unwind";
    (void)snprintf(g_proof_unwind, sizeof g_proof_unwind, "%u", opts->unwind);
    g_proof_argv[argc++] = g_proof_unwind;
    argc = callers_inputs_append(g_proof_argv, argc);
    g_proof_argv[argc] = NULL;
}

static bool proof_parse_output(size_t out_len, int exit_code, bool *has_bound, bool *has_unknown,
                               const char **error)
{
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        return proof_fail(json_last_error(), error);
    }
    bool ok = false;
    if (!promise_cbmc_check_messages(&doc, error)) {
        json_free(&doc);
        return false;
    }
    uint32_t result_id = JSON_NONE;
    uint32_t status_id = JSON_NONE;
    const json_node_t *root = json_get(&doc, doc.root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        json_free(&doc);
        return proof_fail("prover output root is not a JSON array", error);
    }
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(&doc, elem)->next_sibling) {
        uint32_t found = json_obj_find(&doc, elem, "result");
        if (found != JSON_NONE) {
            result_id = found;
        }
        uint32_t st = json_obj_find(&doc, elem, "cProverStatus");
        if (st != JSON_NONE) {
            status_id = st;
        }
    }
    if (status_id == JSON_NONE) {
        json_free(&doc);
        return proof_fail("prover output missing cProverStatus", error);
    }
    bool expect_ok = exit_code == 0;
    if ((expect_ok && !json_str_equals(&doc, status_id, "success")) ||
        (!expect_ok && !json_str_equals(&doc, status_id, "failure"))) {
        json_free(&doc);
        return proof_fail("prover status disagrees with exit code", error);
    }
    if (result_id == JSON_NONE) {
        json_free(&doc);
        return proof_fail("prover output missing result array", error);
    }
    ok = parse_result_items(&doc, result_id, expect_ok, has_bound, has_unknown, error);
    json_free(&doc);
    return ok;
}

bool callers_proof_run(bool *has_bound, const char **error)
{
    callers_context_t *context = callers_context();
    const promise_opts_t *opts = context->proof_opts;
    memset(g_failures, 0, sizeof g_failures);
    memset(g_judged, 0, sizeof g_judged);
    memset(&g_global_failure, 0, sizeof g_global_failure);
    context->has_fault = false;
    context->fault_file[0] = '\0';
    context->fault_line = 0U;
    *has_bound = false;
    if (!callers_cover_reachability(opts, error)) {
        return false;
    }
    proof_args(opts);
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_proof_argv, false, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    bool has_unknown = false;
    if (!proof_parse_output(out_len, exit_code, has_bound, &has_unknown, error)) {
        return false;
    }
    if (g_global_failure.seen) {
        context->has_fault = true;
        (void)snprintf(context->fault_file, sizeof context->fault_file, "%s", g_global_failure.file);
        context->fault_line = g_global_failure.line;
    }
    apply_proof_results(*has_bound, has_unknown);
    return true;
}
