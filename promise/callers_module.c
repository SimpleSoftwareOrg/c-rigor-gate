#define _GNU_SOURCE
#include "callers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool g_base_state_hazard;
static bool g_base_binding_hazard;
static bool g_base_has_fault;
static char g_base_fault_file[PROMISE_PATH_MAX];
static uint32_t g_base_fault_line;
static uint32_t g_base_havoc_count;
static uint32_t g_candidates[CALLERS_MAX_DEFS];
static uint32_t g_candidate_count;
static char g_module_error[PROMISE_REASON_MAX];
static callers_options_t g_candidate_options;
static bool g_is_free; /* the own promise of a caller is not assumed */
static callers_call_t g_own_calls[CALLERS_MAX_CALLS];
static char g_spool_path[PROMISE_PATH_MAX];

static const char *module_fail(const char *message, const char **error)
{
    (void)snprintf(g_module_error, sizeof g_module_error, "%s", message);
    *error = g_module_error;
    return g_module_error;
}

static int module_report_failure(const char *error)
{
    (void)fprintf(stderr, "promise: no verdict: %s\n", error != NULL ? error : "unknown error");
    callers_temp_cleanup();
    return 2;
}

static void reset_caller_state(const callers_def_t *def)
{
    callers_context_t *context = callers_context();
    memset(&context->caller, 0, sizeof context->caller);
    (void)snprintf(context->caller.name, sizeof context->caller.name, "%s", def->name);
    context->state_hazard = g_base_state_hazard;
    context->binding_hazard = g_base_binding_hazard;
    context->has_fault = g_base_has_fault;
    (void)snprintf(context->fault_file, sizeof context->fault_file, "%s", g_base_fault_file);
    context->fault_line = g_base_fault_line;
    context->havoc_object_count = g_base_havoc_count;
    for (uint32_t index = 0U; index < context->source_count; index++) {
        context->sources[index].is_caller_source = false;
        context->sources[index].temp_path[0] = '\0';
    }
}

static bool module_spool_open(FILE **spool, const char **error)
{
    const char *directory = getenv("TMPDIR");
    if (directory == NULL || directory[0] == '\0') {
        directory = "/tmp";
    }
    int wrote = snprintf(g_spool_path, sizeof g_spool_path, "%s/callers_module_XXXXXX", directory);
    if (wrote < 0 || (size_t)wrote >= sizeof g_spool_path) {
        *error = module_fail("temporary path too long", error);
        return false;
    }
    int descriptor = mkstemp(g_spool_path);
    if (descriptor < 0) {
        *error = module_fail("cannot create temporary file", error);
        return false;
    }
    (void)unlink(g_spool_path);
    *spool = fdopen(descriptor, "w+b");
    if (*spool == NULL) {
        (void)close(descriptor);
        *error = module_fail("cannot open temporary file", error);
        return false;
    }
    return true;
}

static bool totals_add_reason(const char *reason)
{
    callers_context_t *context = callers_context();
    const char *name = reason != NULL && reason[0] != '\0' ? reason : "unknown";
    for (uint32_t index = 0U; index < context->totals.reason_count; index++) {
        if (strcmp(context->totals.reasons[index].reason, name) == 0) {
            context->totals.reasons[index].count++;
            return true;
        }
    }
    if (context->totals.reason_count >= CALLERS_MAX_REASONS) {
        return false;
    }
    callers_reason_count_t *item = &context->totals.reasons[context->totals.reason_count++];
    (void)snprintf(item->reason, sizeof item->reason, "%s", name);
    item->count = 1U;
    return true;
}

static bool totals_count_current(void)
{
    callers_context_t *context = callers_context();
    context->totals.callers++;
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        const callers_call_t *call = &context->caller.calls[index];
        context->totals.calls++;
        if (call->word == CALLERS_WORD_SHOWN) {
            context->totals.shown++;
        } else if (call->word == CALLERS_WORD_NOT_SHOWN) {
            context->totals.not_shown++;
        } else {
            context->totals.undecided++;
            if (!totals_add_reason(call->reason)) {
                return false;
            }
        }
    }
    return true;
}

static bool module_record_current(FILE *spool, bool has_caller, const char *caller_name, const char *file,
                                  uint32_t line, const char **error)
{
    callers_context_t *context = callers_context();
    if (context->module_entry_count >= CALLERS_MAX_MODULE_ENTRIES) {
        *error = module_fail("too many caller results", error);
        return false;
    }
    if (fflush(spool) != 0) {
        *error = module_fail("cannot write module result", error);
        return false;
    }
    long offset = ftell(spool);
    if (offset < 0) {
        *error = module_fail("cannot write module result", error);
        return false;
    }
    if (!callers_write_caller_entry(spool, has_caller, caller_name, file, line) || fflush(spool) != 0) {
        *error = module_fail("cannot write module result", error);
        return false;
    }
    long end = ftell(spool);
    if (end < offset) {
        *error = module_fail("cannot write module result", error);
        return false;
    }
    callers_module_entry_t *entry = &context->module_entries[context->module_entry_count++];
    memset(entry, 0, sizeof *entry);
    if (has_caller) {
        entry->has_caller = true;
        (void)snprintf(entry->caller, sizeof entry->caller, "%s", caller_name);
    }
    (void)snprintf(entry->file, sizeof entry->file, "%s", file != NULL ? file : "");
    entry->line = line;
    entry->spool_offset = offset;
    entry->spool_length = (size_t)(end - offset);
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_mentions_cover(&context->caller.calls[index]);
    }
    if (!totals_count_current()) {
        *error = module_fail("too many undecided reasons", error);
        return false;
    }
    return true;
}

static callers_call_t g_merged_calls[CALLERS_MAX_CALLS];
static uint32_t g_merged_count;
static bool g_merged_has_fault;
static char g_merged_fault_file[PROMISE_PATH_MAX];
static uint32_t g_merged_fault_line;

static int module_word_rank(callers_word_t word)
{
    if (word == CALLERS_WORD_NOT_SHOWN) {
        return 2;
    }
    return word == CALLERS_WORD_UNDECIDED ? 1 : 0;
}

static bool merged_call_worse(const callers_call_t *candidate, const callers_call_t *existing)
{
    int candidate_rank = module_word_rank(candidate->word);
    int existing_rank = module_word_rank(existing->word);
    if (candidate_rank != existing_rank) {
        return candidate_rank > existing_rank;
    }
    if (candidate->under_own != existing->under_own) {
        return candidate->under_own;
    }
    return strcmp(candidate->reason, existing->reason) < 0;
}

static void merge_fault(bool *has_fault, char file[PROMISE_PATH_MAX], uint32_t *line)
{
    callers_context_t *context = callers_context();
    if (!context->has_fault) {
        return;
    }
    if (*has_fault) {
        int order = strcmp(context->fault_file, file);
        if (order > 0 || (order == 0 && context->fault_line >= *line)) {
            return;
        }
    }
    *has_fault = true;
    (void)snprintf(file, PROMISE_PATH_MAX, "%s", context->fault_file);
    *line = context->fault_line;
}

static bool merge_current_calls(void)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        const callers_call_t *call = &context->caller.calls[index];
        bool found = false;
        for (uint32_t at = 0U; at < g_merged_count; at++) {
            callers_call_t *existing = &g_merged_calls[at];
            if (strcmp(existing->callee, call->callee) == 0 && strcmp(existing->file, call->file) == 0 &&
                existing->line == call->line) {
                found = true;
                if (merged_call_worse(call, existing)) {
                    *existing = *call;
                }
                break;
            }
        }
        if (!found && g_merged_count >= CALLERS_MAX_CALLS) {
            return false;
        }
        if (!found) {
            g_merged_calls[g_merged_count++] = *call;
        }
    }
    return true;
}

static void group_start(void)
{
    callers_context_t *context = callers_context();
    g_merged_count = context->caller.call_count;
    for (uint32_t index = 0U; index < g_merged_count; index++) {
        g_merged_calls[index] = context->caller.calls[index];
    }
    g_merged_has_fault = false;
    g_merged_fault_file[0] = '\0';
    g_merged_fault_line = 0U;
    merge_fault(&g_merged_has_fault, g_merged_fault_file, &g_merged_fault_line);
}

static void group_finish(void)
{
    callers_context_t *context = callers_context();
    context->caller.call_count = g_merged_count;
    for (uint32_t index = 0U; index < g_merged_count; index++) {
        context->caller.calls[index] = g_merged_calls[index];
    }
    context->has_fault = g_merged_has_fault;
    (void)snprintf(context->fault_file, sizeof context->fault_file, "%s", g_merged_fault_file);
    context->fault_line = g_merged_fault_line;
}

static bool same_module_place(const callers_def_t *left, const callers_def_t *right)
{
    return left->line == right->line && strcmp(left->name, right->name) == 0 &&
           strcmp(left->file, right->file) == 0;
}

/* CANDIDATE_LIMIT: the prover reached its limit for this caller alone, so no call of it has a verdict. */
typedef enum {
    CANDIDATE_DONE = 0,
    CANDIDATE_LIMIT,
    CANDIDATE_ERROR
} candidate_result_t;

static bool begin_candidate(const callers_def_t *def, const callers_options_t *call_options, const char **error)
{
    callers_context_t *context = callers_context();
    g_candidate_options = *call_options;
    g_candidate_options.caller_name = def->name;
    g_candidate_options.caller_def_source = def->source_index;
    g_candidate_options.caller_def_offset = def->offset;
    context->options = &g_candidate_options;
    reset_caller_state(def);
    promise_cbmc_cause_reset();
    callers_apply_own_promise(def, g_is_free);
    return callers_scan_caller_sources(error);
}

/* Only the limits of the prover's own run are an answer about this caller. Everything else is a fault of the check. */
static candidate_result_t candidate_failure(void)
{
    return promise_cbmc_at_limit() ? CANDIDATE_LIMIT : CANDIDATE_ERROR;
}

/* The calls that only the prover's program shows, such as one through a pointer. */
static bool add_program_calls(const callers_def_t *def, const char **error)
{
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->outside_count; index++) {
        const callers_outside_t *use = &context->outside[index];
        if (use->in_program && strcmp(use->caller, def->name) == 0 && strcmp(use->file, def->file) == 0 &&
            !callers_add_construct_call(use->callee, use->file, use->line, error)) {
            return false;
        }
    }
    return true;
}

static candidate_result_t run_candidate(const callers_def_t *def, const callers_options_t *call_options, const char **error)
{
    callers_context_t *context = callers_context();
    if (!begin_candidate(def, call_options, error) || !callers_build_promise_files(error)) {
        return CANDIDATE_ERROR;
    }
    if (!callers_symbols_postcheck(error)) {
        return candidate_failure();
    }
    bool has_bound = false;
    bool has_construct = false;
    bool has_no_body = false;
    char no_body_name[PROMISE_NAME_MAX];
    no_body_name[0] = '\0';
    if (!context->caller.caller_input_bad) {
        if (!callers_goto_audit(&has_construct, &has_no_body, no_body_name, sizeof no_body_name, error)) {
            return candidate_failure();
        }
        if (!has_construct && !has_no_body && context->caller.call_count > 0U && !callers_proof_run(&has_bound, error)) {
            return candidate_failure();
        }
    } else if (!add_program_calls(def, error)) {
        return CANDIDATE_ERROR;
    }
    callers_finish_calls(has_construct, has_no_body);
    return CANDIDATE_DONE;
}

/* A caller without a single call that the reader can place still gets an entry. */
static void add_trigger_call(const callers_def_t *def)
{
    callers_context_t *context = callers_context();
    if (context->caller.call_count > 0U) {
        return;
    }
    context->caller.call_count = 1U;
    callers_call_t *call = &context->caller.calls[0];
    memset(call, 0, sizeof *call);
    (void)snprintf(call->callee, sizeof call->callee, "%s", def->trigger_callee);
    (void)snprintf(call->file, sizeof call->file, "%s", def->trigger_file);
    call->line = def->trigger_line;
}

static void leave_undecided(const char *reason)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        call->indirect = false;
        call->given_count = 0U;
        call->word = CALLERS_WORD_UNDECIDED;
        (void)snprintf(call->reason, sizeof call->reason, "%s", reason);
    }
    context->has_fault = false;
    context->fault_file[0] = '\0';
    context->fault_line = 0U;
}

static candidate_result_t run_construct_candidate(const callers_def_t *def, const callers_options_t *call_options,
                                                  const char **error)
{
    if (!begin_candidate(def, call_options, error) || !add_program_calls(def, error)) {
        return CANDIDATE_ERROR;
    }
    add_trigger_call(def);
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        context->caller.calls[index].construct = true;
    }
    leave_undecided("construct");
    return CANDIDATE_DONE;
}

static bool is_shown_as(const callers_call_t *call, const callers_call_t *own)
{
    return call->word == CALLERS_WORD_SHOWN && call->line == own->line && strcmp(call->callee, own->callee) == 0 &&
           strcmp(call->file, own->file) == 0;
}

static bool is_any_under_own(void)
{
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        if (context->caller.calls[index].under_own) {
            return true;
        }
    }
    return false;
}

/* A call that is shown without the own promise of its caller too rests on no condition. */
static bool drop_idle_conditions(const callers_def_t *def, const callers_options_t *call_options, const char **error)
{
    callers_context_t *context = callers_context();
    if (!is_any_under_own()) {
        return true;
    }
    uint32_t count = context->caller.call_count;
    memcpy(g_own_calls, context->caller.calls, count * sizeof g_own_calls[0]);
    bool has_fault = context->has_fault;
    g_is_free = true;
    candidate_result_t result = run_candidate(def, call_options, error);
    g_is_free = false;
    for (uint32_t index = 0U; index < count; index++) {
        bool is_idle = result == CANDIDATE_DONE && context->caller.call_count == count && is_shown_as(&context->caller.calls[index], &g_own_calls[index]);
        g_own_calls[index].under_own = g_own_calls[index].under_own && !is_idle;
    }
    memcpy(context->caller.calls, g_own_calls, count * sizeof g_own_calls[0]);
    context->caller.call_count = count;
    context->has_fault = has_fault;
    return result != CANDIDATE_ERROR;
}

static bool check_candidate(const callers_def_t *def, const callers_options_t *call_options, const char **error)
{
    candidate_result_t result = callers_constructs_everywhere() || def->construct
                                    ? run_construct_candidate(def, call_options, error)
                                    : run_candidate(def, call_options, error);
    if (result == CANDIDATE_LIMIT) {
        if (!begin_candidate(def, call_options, error) || !add_program_calls(def, error)) {
            return false;
        }
        add_trigger_call(def);
        leave_undecided("no-verdict");
        return true;
    }
    return result == CANDIDATE_DONE && drop_idle_conditions(def, call_options, error);
}

static bool is_listed(const callers_outside_t *use, const char *caller)
{
    const callers_context_t *context = callers_context();
    uint32_t listed = 0U;
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        const callers_call_t *call = &context->caller.calls[index];
        if (call->line == use->line && strcmp(call->callee, use->callee) == 0 && strcmp(call->file, use->file) == 0) {
            listed++;
        }
    }
    return strcmp(use->caller, caller) == 0 && listed >= use->program_calls;
}

static void attach_program_calls(const char *caller)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->outside_count; index++) {
        callers_outside_t *use = &context->outside[index];
        use->attached = use->attached || (use->in_program && is_listed(use, caller));
    }
}

static void add_outside_entry(const callers_outside_t *use)
{
    callers_context_t *context = callers_context();
    memset(&context->caller, 0, sizeof context->caller);
    context->has_fault = false;
    context->caller.call_count = 1U;
    callers_call_t *call = &context->caller.calls[0];
    memset(call, 0, sizeof *call);
    (void)snprintf(call->callee, sizeof call->callee, "%s", use->callee);
    (void)snprintf(call->file, sizeof call->file, "%s", use->file);
    call->line = use->line;
    call->construct = true;
    call->word = CALLERS_WORD_UNDECIDED;
    (void)snprintf(call->reason, sizeof call->reason, "construct");
}

static int candidate_compare(uint32_t left, uint32_t right)
{
    callers_context_t *context = callers_context();
    const callers_def_t *first = &context->defs[left];
    const callers_def_t *second = &context->defs[right];
    int file_order = strcmp(first->file, second->file);
    if (file_order != 0) {
        return file_order;
    }
    if (first->line != second->line) {
        return first->line < second->line ? -1 : 1;
    }
    int name_order = strcmp(first->name, second->name);
    if (name_order != 0) {
        return name_order;
    }
    return left < right ? -1 : (left > right ? 1 : 0);
}

static void sort_candidates(void)
{
    callers_context_t *context = callers_context();
    g_candidate_count = 0U;
    for (uint32_t index = 0U; index < context->def_count; index++) {
        if (context->defs[index].uses_text || context->defs[index].uses_program) {
            g_candidates[g_candidate_count++] = index;
        }
    }
    for (uint32_t index = 1U; index < g_candidate_count; index++) {
        uint32_t key = g_candidates[index];
        uint32_t pos = index;
        while (pos > 0U && candidate_compare(key, g_candidates[pos - 1U]) < 0) {
            g_candidates[pos] = g_candidates[pos - 1U];
            pos--;
        }
        g_candidates[pos] = key;
    }
}

static bool module_sources_only_prototypes(bool *has_any, bool *only_prototypes, const char **error)
{
    callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    *has_any = false;
    *only_prototypes = true;
    for (uint32_t index = 0U; index < context->source_count; index++) {
        size_t length = 0U;
        if (!callers_text_read(list->items[index].file_path, &length, error)) {
            return false;
        }
        bool source_any = false;
        bool source_only = true;
        if (!callers_lex_mentions_only_prototypes(context->text, length, list->items[index].shown_path,
                                                  &source_any, &source_only, error)) {
            return false;
        }
        *has_any = *has_any || source_any;
        *only_prototypes = *only_prototypes && source_only;
    }
    return true;
}

static void forget_symbols(void)
{
    callers_context_t *context = callers_context();
    context->state_hazard = false;
    context->binding_hazard = false;
    context->has_fault = false;
    context->fault_file[0] = '\0';
    context->fault_line = 0U;
    context->havoc_object_count = 0U;
}

/* What all callers share. A failure here is about no single caller, so it is an error, a limit of the prover too. */
static bool prepare_shared(const char **error)
{
    callers_context_t *context = callers_context();
    forget_symbols();
    if (!callers_constructs_everywhere() && !callers_symbols_precheck(error)) {
        return false;
    }
    g_base_state_hazard = context->state_hazard;
    g_base_binding_hazard = context->binding_hazard;
    g_base_has_fault = context->has_fault;
    (void)snprintf(g_base_fault_file, sizeof g_base_fault_file, "%s", context->fault_file);
    g_base_fault_line = context->fault_line;
    g_base_havoc_count = context->havoc_object_count;
    return callers_annotate_sources(error) && callers_goto_discover(error);
}

static void clean_callers(void)
{
    callers_context_t *context = callers_context();
    callers_temp_cleanup();
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        context->promise_files[index].temp_path[0] = '\0';
    }
}

static bool is_defined(const callers_promise_t *promise)
{
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        if (!context->defs[index].is_static && strcmp(context->defs[index].name, promise->name) == 0) {
            return true;
        }
    }
    return false;
}

/* The modules that can call a function are the ones above its own. So a promise belongs to the module that defines the function:
 * with one of a function from further below, the callers in between would never be asked. */
static bool check_promised_here(const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (context->options->is_promised_here[promise->file_index] && !is_defined(promise)) {
            (void)snprintf(g_module_error, sizeof g_module_error, "the promise of %s belongs to the module that defines it", promise->name);
            *error = g_module_error;
            return false;
        }
    }
    return true;
}

/* Reads the texts. `named` is false when none of them can use a promised function. */
static bool read_module(const promise_opts_t *opts, bool *named, const char **error)
{
    bool only_prototypes = true;
    if (!callers_prepare_promises(error) || !callers_sources_setup(error) || !callers_collect_source_defs(error) ||
        !check_promised_here(error) || !callers_constructs_find(error) || !module_sources_only_prototypes(named, &only_prototypes, error)) {
        return false;
    }
    *named = *named && !only_prototypes;
    if (!*named) {
        return true;
    }
    return callers_constructs_read_trees(opts, error) && callers_sources_setup(error) &&
           callers_collect_source_defs(error) && callers_constructs_assign(error) && prepare_shared(error);
}

/* One function of the module: more than one definition when several sources include the same header. */
static bool check_group(uint32_t first, uint32_t end, const callers_options_t *call_options, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t at = first; at < end; at++) {
        if (!check_candidate(&context->defs[g_candidates[at]], call_options, error)) {
            return false;
        }
        if (at == first) {
            group_start();
        } else if (!merge_current_calls()) {
            (void)module_fail("too many calls in one function", error);
            return false;
        } else {
            merge_fault(&g_merged_has_fault, g_merged_fault_file, &g_merged_fault_line);
        }
    }
    group_finish();
    return true;
}

static bool check_callers(FILE *spool, const callers_options_t *call_options, const char **error)
{
    callers_context_t *context = callers_context();
    sort_candidates();
    for (uint32_t index = 0U; index < g_candidate_count;) {
        const callers_def_t *def = &context->defs[g_candidates[index]];
        uint32_t end = index + 1U;
        while (end < g_candidate_count && same_module_place(def, &context->defs[g_candidates[end]])) {
            end++;
        }
        if (!check_group(index, end, call_options, error)) {
            return false;
        }
        attach_program_calls(def->name);
        if (!module_record_current(spool, true, def->name, def->file, def->line, error)) {
            return false;
        }
        clean_callers();
        index = end;
    }
    return true;
}

static bool record_outside(FILE *spool, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->outside_count; index++) {
        const callers_outside_t *use = &context->outside[index];
        if (use->attached) {
            continue;
        }
        add_outside_entry(use);
        if (!module_record_current(spool, false, NULL, use->file, use->line, error)) {
            return false;
        }
    }
    return true;
}

static bool check_module(const promise_opts_t *opts, const callers_options_t *call_options, FILE *spool, const char **error)
{
    bool named = false;
    if (!read_module(opts, &named, error)) {
        return false;
    }
    return !named || (check_callers(spool, call_options, error) && record_outside(spool, error) && callers_mentions_check(error));
}

int promise_module_callers_run(const promise_opts_t *opts, const callers_options_t *call_options, const char *out_path)
{
    callers_context_t *context = callers_context();
    const char *error = NULL;
    FILE *spool = NULL;
    if (!module_spool_open(&spool, &error)) {
        return module_report_failure(error);
    }
    context->options = call_options;
    context->proof_opts = opts;
    context->outside_count = 0U;
    context->module_entry_count = 0U;
    memset(&context->totals, 0, sizeof context->totals);
    callers_word_t overall = CALLERS_WORD_SHOWN;
    bool checked = check_module(opts, call_options, spool, &error);
    clean_callers();
    context->options = call_options;
    if (checked && !callers_write_module_result(opts, out_path, spool, &overall)) {
        checked = false;
        error = "cannot write result file";
    }
    (void)fclose(spool);
    if (!checked) {
        return module_report_failure(error);
    }
    return overall == CALLERS_WORD_SHOWN ? 0 : 1;
}
