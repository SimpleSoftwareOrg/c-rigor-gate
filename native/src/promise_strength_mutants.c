#include "promise_strength_internal.h"

#include "buffer.h"
#include "mutants_verdict.h"

#include <string.h>

static const char stub_operator[] = "function-body";
static const char witness_kind[] = "witness-equivalent-mutant";

struct record_search {
    const struct strength_case *entry;
    const struct test_record *exact_record;
    size_t exact_count;
};

static void refuse_record(struct strength_state *state, const struct strength_case *entry)
{
    struct judge_context *context = state->input->context;
    struct buffer message;
    buffer_start(&message, context->arena);
    buffer_add_string(&message, "duplicate promise result in ");
    buffer_add_text(&message, state->mode);
    buffer_add_string(&message, ": ");
    buffer_add_text(&message, entry->target);
    judge_internal_error(context, buffer_text(&message));
}

static bool find_record(struct strength_state *state, const struct strength_case *entry,
                        const struct test_records *records, const struct test_record **record)
{
    struct record_search search = {entry, NULL, 0};
    for (size_t i = 0; i < records->count; i++) {
        if (!text_equal(records->items[i].test_id, entry->test_id)) {
            continue;
        }
        search.exact_count++;
        search.exact_record = &records->items[i];
    }
    if (search.exact_count > 1) {
        refuse_record(state, entry);
        return false;
    }
    *record = search.exact_record;
    return true;
}

static struct json_value *case_finding(struct judge_context *context, const char *rule, enum severity severity,
                                       const struct strength_case *entry)
{
    struct json_value *finding = judge_finding(context, rule, severity);
    struct arena *arena = context->arena;
    json_put_literal(arena, finding, "module", json_string(arena, entry->module));
    json_put_literal(arena, finding, "promise", json_string(arena, entry->promise));
    json_put_literal(arena, finding, "function", json_string(arena, entry->function));
    return finding;
}

static void emit_witness_breaks(struct strength_state *state, const struct strength_case *entry, struct text mode)
{
    struct json_value *finding = case_finding(state->input->context, "witness-breaks-promise", SEVERITY_ERROR, entry);
    json_put_literal(state->input->context->arena, finding, "why", json_string(state->input->context->arena, mode));
}

static void append_result_problems(struct strength_state *state, const struct results_files *files)
{
    struct judge_context *context = state->input->context;
    for (size_t i = 0; i < files->count; i++) {
        const struct json_value *problems = files->items[i].problems;
        for (size_t j = 0; j < problems->count; j++) {
            json_append(context->arena, context->result->findings, problems->items[j]);
        }
    }
}

bool strength_judge_witness_mode(struct strength_state *state, const struct results_files *files, struct text mode)
{
    struct test_records records = results_flatten(state->input->context->arena, files);
    state->mode = mode;
    append_result_problems(state, files);
    for (size_t i = 0; i < state->case_count; i++) {
        struct strength_case *entry = &state->cases[i];
        const struct test_record *record = NULL;
        if (!find_record(state, entry, &records, &record)) {
            return false;
        }
        entry->has_no_result = entry->has_no_result || record == NULL;
        entry->checked |= record != NULL ? STRENGTH_WITNESS : 0;
        if (record != NULL && !text_is(record->status, "pass")) {
            emit_witness_breaks(state, entry, mode);
        }
    }
    return true;
}

static bool changes_function(const struct mutant *mutant, struct text function)
{
    return mutant->header == NULL && text_equal(mutant->function, function);
}

static size_t find_stub(struct strength_state *state, const struct strength_case *entry, bool *valid)
{
    const struct mutant_report *report = state->modules[entry->module_index].report;
    size_t found = (size_t)-1;
    *valid = true;
    for (size_t i = 0; i < report->mutant_count; i++) {
        const struct mutant *mutant = &report->mutants[i];
        const struct json_value *operator_value = json_get_literal(mutant->document, "operator");
        if (!changes_function(mutant, entry->function) || !text_is(operator_value->string, stub_operator)) {
            continue;
        }
        if (found != (size_t)-1) {
            *valid = judge_internal_error(state->input->context, text_of("two empty body mutants for one promise function"));
            return found;
        }
        found = i;
    }
    return found;
}

static void emit_stub_missing(struct strength_state *state, const struct strength_case *entry)
{
    struct json_value *finding = case_finding(state->input->context, "promise-stub-missing", SEVERITY_ERROR, entry);
    json_put_literal(state->input->context->arena, finding, "why", json_literal(state->input->context->arena, "missing"));
}

static void put_mutant_fields(struct judge_context *context, struct json_value *finding,
                              const struct mutant *mutant, enum verdict_kind kind)
{
    json_put_literal(context->arena, finding, "id", json_string(context->arena, mutant->ident));
    json_put_literal(context->arena, finding, "operator", json_get_literal(mutant->document, "operator"));
    json_put_literal(context->arena, finding, "why", json_literal(context->arena, mutant_verdict_name(kind)));
}

static bool judge_stub(struct strength_state *state, struct strength_case *entry, size_t index)
{
    struct strength_module *module = &state->modules[entry->module_index];
    if (index == (size_t)-1) {
        emit_stub_missing(state, entry);
        return true;
    }
    struct strength_verdict verdict;
    if (!strength_own_verdict(state, entry, index, &verdict)) {
        return false;
    }
    if (verdict.skipped) {
        return true;
    }
    entry->checked |= STRENGTH_STUB;
    if (!verdict.killed) {
        struct judge_context *context = state->input->context;
        struct json_value *finding = case_finding(context, "promise-met-by-stub", SEVERITY_ERROR, entry);
        put_mutant_fields(context, finding, &module->report->mutants[index], verdict.kind);
    }
    return true;
}

static bool judge_other_mutant(struct strength_state *state, const struct strength_case *entry,
                               const struct mutant *mutant, struct strength_verdict verdict)
{
    if (verdict.killed || verdict.kind == VERDICT_EQUIVALENT) {
        return true;
    }
    if (verdict.kind == VERDICT_SURVIVED) {
        const struct approval_set *approvals = state->input->approvals;
        const struct approval *approval = approvals != NULL ? approvals_covering(approvals, witness_kind, mutant->ident) : NULL;
        if (approval != NULL) {
            return approvals_use(state->input->context, &state->used, approval);
        }
    }
    struct judge_context *context = state->input->context;
    put_mutant_fields(context, case_finding(context, "promise-survived-mutant", SEVERITY_ERROR, entry), mutant, verdict.kind);
    return true;
}

static bool judge_one_other(struct strength_state *state, struct strength_case *entry,
                            size_t index, bool *skipped)
{
    const struct mutant *mutant = &state->modules[entry->module_index].report->mutants[index];
    struct strength_verdict verdict;
    if (!strength_own_verdict(state, entry, index, &verdict)) {
        return false;
    }
    if (verdict.skipped) {
        *skipped = true;
        return true;
    }
    return judge_other_mutant(state, entry, mutant, verdict);
}

static bool judge_other_mutants(struct strength_state *state, struct strength_case *entry, size_t stub)
{
    struct strength_module *module = &state->modules[entry->module_index];
    const struct mutant_report *report = module->report;
    bool skipped = false;
    for (size_t i = 0; i < report->mutant_count; i++) {
        const struct mutant *mutant = &report->mutants[i];
        if (i == stub || !changes_function(mutant, entry->function)) {
            continue;
        }
        if (!judge_one_other(state, entry, i, &skipped)) {
            return false;
        }
    }
    if (!skipped) {
        entry->checked |= STRENGTH_OTHER;
    }
    return true;
}

static bool promised_here(const struct strength_state *state, size_t module_index_value, const struct mutant *mutant)
{
    for (size_t i = 0; i < state->case_count; i++) {
        if (state->cases[i].module_index == module_index_value && changes_function(mutant, state->cases[i].function)) {
            return true;
        }
    }
    return false;
}

static bool judge_module_cases(struct strength_state *state, size_t module_position_value)
{
    struct strength_module *module = &state->modules[module_position_value];
    for (size_t i = 0; i < state->case_count; i++) {
        struct strength_case *entry = &state->cases[i];
        if (entry->module_index != module_position_value || entry->has_no_result) {
            continue;
        }
        bool valid = false;
        size_t stub = find_stub(state, entry, &valid);
        if (!valid || !judge_stub(state, entry, stub) || !judge_other_mutants(state, entry, stub)) {
            return false;
        }
    }
    for (size_t i = 0; i < module->report->mutant_count; i++) {
        if (!promised_here(state, module_position_value, &module->report->mutants[i])) {
            state->outside_count++;
        }
    }
    return true;
}

bool strength_judge_modules(struct strength_state *state)
{
    for (size_t i = 0; i < state->module_count; i++) {
        if (state->modules[i].report == NULL) {
            struct json_value *finding = judge_finding(state->input->context, "witness-missing", SEVERITY_ERROR);
            json_put_literal(state->input->context->arena, finding, "module", json_string(state->input->context->arena,
                                                                                         state->modules[i].label));
            continue;
        }
        if (!judge_module_cases(state, i)) {
            return false;
        }
    }
    return true;
}

void strength_emit_unchecked(struct strength_state *state)
{
    for (size_t i = 0; i < state->case_count; i++) {
        struct strength_case *entry = &state->cases[i];
        if (!entry->has_no_result && (entry->checked & STRENGTH_ALL) == STRENGTH_ALL) {
            continue;
        }
        struct arena *arena = state->input->context->arena;
        struct json_value *finding = case_finding(state->input->context, "promise-strength-unchecked", SEVERITY_ERROR, entry);
        json_put_literal(arena, finding, "why", json_literal(arena, entry->has_no_result ? "no-result" : "unchecked"));
        json_put_literal(arena, finding, "test", json_string(arena, entry->test_id));
    }
}

static size_t judged_mutants(const struct strength_state *state)
{
    size_t total = 0;
    for (size_t i = 0; i < state->module_count; i++) {
        const struct mutant_report *report = state->modules[i].report;
        total += report != NULL ? report->mutant_count : 0;
    }
    return total - state->outside_count;
}

static void put_counts(const struct strength_state *state, struct json_value *metadata)
{
    struct arena *arena = state->input->context->arena;
    json_put_literal(arena, metadata, "promises", json_integer(arena, (long long)state->case_count));
    json_put_literal(arena, metadata, "judged", json_integer(arena, (long long)judged_mutants(state)));
    json_put_literal(arena, metadata, "outside", json_integer(arena, (long long)state->outside_count));
}

bool strength_put_metadata(struct strength_state *state)
{
    struct judge_context *context = state->input->context;
    struct arena *arena = context->arena;
    struct json_value *metadata = context->result->metadata;
    struct json_value *used = NULL;
    if (!approvals_sorted_stems(context, &state->used, &used)) {
        return false;
    }
    struct json_value *kinds = json_new(arena, JSON_OBJECT);
    if (state->used.count > 0) {
        json_put_literal(arena, kinds, witness_kind, used);
    }
    put_counts(state, metadata);
    json_put_literal(arena, metadata, "approvals_used", used);
    json_put_literal(arena, metadata, "approvals_used_by_kind", kinds);
    return true;
}

