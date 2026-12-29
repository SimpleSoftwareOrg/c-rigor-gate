#include "promise_strength.h"

#include "buffer.h"
#include "mutants_choose.h"
#include "mutants_verdict.h"
#include "promise_strength_internal.h"

#include <string.h>

static bool selection_ok(struct judge_context *context, const struct promise_target_selection *selection)
{
    if (selection->problem_count == 0) {
        return true;
    }
    const struct promise_target_problem *problem = &selection->problems[0];
    struct buffer message;
    buffer_start(&message, context->arena);
    buffer_add_string(&message, "promise selection problem: ");
    if (problem->kind == PROMISE_FILE_WITHOUT_TARGET) {
        buffer_add_text(&message, problem->path);
    } else if (problem->kind == PROMISE_TARGET_WITHOUT_FUNCTION) {
        buffer_add_text(&message, problem->target);
    } else {
        buffer_add_text(&message, problem->target);
        buffer_add_string(&message, " module ");
        buffer_add_text(&message, problem->module);
    }
    return judge_internal_error(context, buffer_text(&message));
}

static size_t module_position(const struct strength_module *modules, size_t count, struct text label)
{
    size_t low = 0;
    size_t high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (text_compare(modules[middle].label, label) < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low;
}

static size_t module_index(const struct strength_state *state, struct text label, bool *found)
{
    size_t position = module_position(state->modules, state->module_count, label);
    *found = position < state->module_count && text_equal(state->modules[position].label, label);
    return position;
}

static void build_modules(struct strength_state *state)
{
    const struct promise_target_selection *selection = state->input->selection;
    struct arena *arena = state->input->context->arena;
    state->module_count = selection->modules.count;
    state->modules = arena_allocate(arena, (state->module_count + 1) * sizeof *state->modules);
    for (size_t i = 0; i < state->module_count; i++) {
        state->modules[i] = (struct strength_module){selection->modules.items[i], NULL, (size_t)-1, {0}};
    }
}

static bool key_letter(char letter)
{
    return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
}

static struct text label_body(struct text label)
{
    for (size_t i = 0; i + 1 < label.length; i++) {
        if (label.bytes[i] == '/' && label.bytes[i + 1] == '/') {
            return (struct text){label.bytes + i + 2, label.length - i - 2};
        }
    }
    return label;
}

static void add_key_part(struct buffer *out, struct text part)
{
    for (size_t i = 0; i < part.length; i++) {
        char letter = part.bytes[i];
        buffer_add_byte(out, key_letter(letter) ? letter : '_');
    }
}

static struct text strength_test_key(struct arena *arena, struct text label)
{
    struct text body = label_body(label);
    size_t colon = body.length;
    for (size_t i = 0; i < body.length; i++) {
        colon = body.bytes[i] == ':' ? i : colon;
    }
    struct buffer out;
    buffer_start(&out, arena);
    add_key_part(&out, (struct text){body.bytes, colon});
    buffer_add_string(&out, "__");
    if (colon < body.length) {
        add_key_part(&out, (struct text){body.bytes + colon + 1, body.length - colon - 1});
    }
    return buffer_text(&out);
}

static bool fill_target(struct strength_state *state, size_t position, struct text label)
{
    struct arena *arena = state->input->context->arena;
    const struct facts *item = facts_find(state->input->facts, label);
    bool found = false;
    if (item == NULL) {
        return judge_internal_error(state->input->context, text_of("promise target has no facts"));
    }
    size_t index = module_index(state, item->promise.module, &found);
    if (!found) {
        return judge_internal_error(state->input->context, text_of("promise selection names an unknown module"));
    }
    struct text path = item->promise.sources.count > 0 ? item->promise.sources.items[0] : text_of("");
    state->targets[position] = (struct strength_target){label, item->promise.module, path,
                                                        strength_test_key(arena, label),
                                                        text_after_last(label, ':'), index};
    state->case_capacity += item->promise.functions.count;
    return true;
}

static bool build_targets(struct strength_state *state)
{
    const struct promise_target_selection *selection = state->input->selection;
    struct arena *arena = state->input->context->arena;
    state->target_count = selection->targets.count;
    state->targets = arena_allocate(arena, (state->target_count + 1) * sizeof *state->targets);
    state->case_capacity = 0;
    for (size_t i = 0; i < state->target_count; i++) {
        if (!fill_target(state, i, selection->targets.items[i])) {
            return false;
        }
    }
    return true;
}

static struct text test_id_for(struct arena *arena, struct text suite, struct text function)
{
    struct buffer ident;
    buffer_start(&ident, arena);
    buffer_add_text(&ident, suite);
    buffer_add_byte(&ident, '/');
    buffer_add_text(&ident, function);
    return buffer_text(&ident);
}

static void build_cases(struct strength_state *state)
{
    struct arena *arena = state->input->context->arena;
    state->cases = arena_allocate(arena, (state->case_capacity + 1) * sizeof *state->cases);
    state->case_count = 0;
    for (size_t i = 0; i < state->target_count; i++) {
        struct strength_target target = state->targets[i];
        const struct facts *item = facts_find(state->input->facts, target.label);
        for (size_t j = 0; j < item->promise.functions.count; j++) {
            struct text function = item->promise.functions.items[j];
            struct strength_case entry = {target.label, target.module, target.path, function,
                                          target.suite, target.test_key,
                                          test_id_for(arena, target.suite, function), target.module_index, 0, false};
            state->cases[state->case_count++] = entry;
        }
    }
}

static bool report_matches_module(struct arena *arena, const struct mutant_report *report,
                                  const struct strength_module *module)
{
    return text_equal(report->label, module->label) ||
           text_equal(report->label, mutants_target_label(arena, module->label));
}

static bool match_report(struct strength_state *state, size_t report_index)
{
    struct judge_context *context = state->input->context;
    const struct mutant_report *report = &state->input->reports->items[report_index];
    for (size_t i = 0; i < state->module_count; i++) {
        if (!report_matches_module(context->arena, report, &state->modules[i])) {
            continue;
        }
        if (state->modules[i].report_index != (size_t)-1) {
            return judge_internal_error(context, text_of("two mutation reports for one promise module"));
        }
        state->modules[i].report_index = report_index;
        state->modules[i].report = report;
        return true;
    }
    return judge_internal_error(context, text_of("mutation report is of another module"));
}

static bool match_reports(struct strength_state *state)
{
    for (size_t i = 0; i < state->input->reports->count; i++) {
        if (!match_report(state, i)) {
            return false;
        }
    }
    return true;
}

static bool report_has_test(const struct mutant_report *report, struct text key)
{
    for (size_t i = 0; i < report->tests->count; i++) {
        if (text_equal(report->tests->items[i]->string, key)) {
            return true;
        }
    }
    return false;
}

static struct text_set expected_tests(const struct strength_state *state, size_t module_position_value)
{
    struct arena *arena = state->input->context->arena;
    struct text *keys = arena_allocate(arena, (state->target_count + 1) * sizeof *keys);
    size_t count = 0;
    for (size_t i = 0; i < state->target_count; i++) {
        if (state->targets[i].module_index == module_position_value) {
            keys[count++] = state->targets[i].test_key;
        }
    }
    struct text_set tests;
    text_set_build(arena, keys, count, &tests);
    return tests;
}

static struct text target_of_test(const struct strength_state *state, size_t module_position_value, struct text key)
{
    for (size_t i = 0; i < state->target_count; i++) {
        if (state->targets[i].module_index == module_position_value && text_equal(state->targets[i].test_key, key)) {
            return state->targets[i].label;
        }
    }
    return text_of("");
}

static bool validate_report_tests(struct strength_state *state, size_t module_position_value)
{
    struct judge_context *context = state->input->context;
    const struct mutant_report *report = state->modules[module_position_value].report;
    struct text_set expected = expected_tests(state, module_position_value);
    for (size_t i = 0; i < report->tests->count; i++) {
        if (!text_set_has(&expected, report->tests->items[i]->string)) {
            return judge_internal_error(context, text_of("a mutation report holds tests of other targets"));
        }
    }
    for (size_t i = 0; i < expected.count; i++) {
        if (!report_has_test(report, expected.items[i])) {
            struct buffer message;
            buffer_start(&message, context->arena);
            buffer_add_string(&message, "promise target without a result in the mutation report: ");
            buffer_add_text(&message, target_of_test(state, module_position_value, expected.items[i]));
            return judge_internal_error(context, buffer_text(&message));
        }
    }
    return true;
}

static bool validate_reports(struct strength_state *state)
{
    for (size_t i = 0; i < state->module_count; i++) {
        if (state->modules[i].report != NULL && !validate_report_tests(state, i)) {
            return false;
        }
    }
    return true;
}

static bool compute_module_verdicts(struct strength_state *state, size_t module_position_value)
{
    struct strength_module *module = &state->modules[module_position_value];
    struct judge_context *context = state->input->context;
    module->run = (struct module_run){context, module->report, &state->patterns, {NULL, 0, NULL, NULL}, NULL, NULL};
    struct gate_result scratch;
    struct gate_result *kept = context->result;
    result_start(context->arena, &scratch, context->manifest->gate);
    context->result = &scratch;
    bool judged = outcome_baseline(&module->run) && module_derive(&module->run);
    context->result = kept;
    return judged;
}

static bool compute_verdicts(struct strength_state *state)
{
    for (size_t i = 0; i < state->module_count; i++) {
        if (state->modules[i].report != NULL && !compute_module_verdicts(state, i)) {
            return false;
        }
    }
    return true;
}

static void append_approval_problems(struct strength_state *state)
{
    const struct approval_set *approvals = state->input->approvals;
    struct judge_context *context = state->input->context;
    for (size_t i = 0; approvals != NULL && i < approvals->problems->count; i++) {
        json_append(context->arena, context->result->findings, approvals->problems->items[i]);
    }
}

static bool prepare_state(struct strength_state *state, const struct promise_strength_input *input)
{
    memset(state, 0, sizeof *state);
    state->input = input;
    size_t capacity = input->approvals != NULL ? input->approvals->count + 1 : 1;
    approvals_stems_start(input->context->arena, &state->used, capacity);
    if (!selection_ok(input->context, input->selection)) {
        return false;
    }
    build_modules(state);
    if (!build_targets(state)) {
        return false;
    }
    build_cases(state);
    if (!outcome_compile(input->context->arena, &state->patterns)) {
        return false;
    }
    append_approval_problems(state);
    return match_reports(state) && validate_reports(state) && compute_verdicts(state);
}

static bool judge_state(struct strength_state *state)
{
    const struct promise_strength_input *input = state->input;
    if (!strength_judge_witness_mode(state, input->release, text_of("release")) ||
        !strength_judge_witness_mode(state, input->san, text_of("san")) || !strength_judge_modules(state)) {
        return false;
    }
    strength_emit_unchecked(state);
    return strength_put_metadata(state);
}

bool promise_strength_decide(const struct promise_strength_input *input)
{
    struct strength_state *state = arena_allocate(input->context->arena, sizeof *state);
    return prepare_state(state, input) && judge_state(state);
}
