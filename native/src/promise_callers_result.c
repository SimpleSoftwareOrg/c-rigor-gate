#include "promise_callers_judge.h"

#include "directory.h"
#include "file_io.h"
#include "json_read.h"
#include "look.h"

#include <string.h>

struct json_value *promise_callers_result_finding(struct judge_context *context, const struct text *module,
                                                  const char *reason)
{
    struct json_value *finding = judge_finding(context, "caller-result", SEVERITY_ERROR);
    if (module != NULL) {
        json_put_literal(context->arena, finding, "module", json_string(context->arena, *module));
    }
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, reason));
    return finding;
}

void promise_callers_result_finding_value(struct judge_context *context, const struct text *module,
                                          const char *reason, struct text value)
{
    struct json_value *finding = promise_callers_result_finding(context, module, reason);
    json_put_literal(context->arena, finding, "result", json_string(context->arena, value));
}

static void emit_not_shown(struct judge_context *context, const struct promise_callers_module *module,
                           struct json_value *caller, const struct json_value *call)
{
    struct json_value *finding = judge_finding(context, "caller-not-shown", SEVERITY_ERROR);
    json_put_literal(context->arena, finding, "module", json_string(context->arena, module->label));
    json_put_literal(context->arena, finding, "caller", caller);
    json_put_literal(context->arena, finding, "function",
                     json_string(context->arena, json_get_literal(call, "callee")->string));
    json_put_literal(context->arena, finding, "file",
                     json_string(context->arena, json_get_literal(call, "file")->string));
    json_put_literal(context->arena, finding, "line", json_get_literal(call, "line"));
    json_put_literal(context->arena, finding, "input", json_get_literal(call, "input"));
}

static void emit_undecided(struct judge_context *context, const struct promise_callers_module *module,
                           struct json_value *caller, const struct json_value *call)
{
    struct json_value *finding = judge_finding(context, "caller-undecided", SEVERITY_INFO);
    json_put_literal(context->arena, finding, "module", json_string(context->arena, module->label));
    json_put_literal(context->arena, finding, "caller", caller);
    json_put_literal(context->arena, finding, "function",
                     json_string(context->arena, json_get_literal(call, "callee")->string));
    json_put_literal(context->arena, finding, "file",
                     json_string(context->arena, json_get_literal(call, "file")->string));
    json_put_literal(context->arena, finding, "line", json_get_literal(call, "line"));
    json_put_literal(context->arena, finding, "reason",
                     json_string(context->arena, json_get_literal(call, "reason")->string));
}

static void emit_call_findings(struct judge_context *context, const struct promise_callers_module *module,
                               const struct json_value *entry)
{
    struct json_value *caller = json_get_literal(entry, "caller");
    const struct json_value *calls = json_get_literal(entry, "calls");
    for (size_t index = 0U; index < calls->count; index++) {
        const struct json_value *call = calls->items[index];
        const struct json_value *word = json_get_literal(call, "word");
        if (json_is_string(word, "not-shown")) {
            emit_not_shown(context, module, caller, call);
        } else if (json_is_string(word, "undecided")) {
            emit_undecided(context, module, caller, call);
        }
    }
}

static void emit_entries(struct judge_context *context, const struct promise_callers_module *module,
                         const struct json_value *document)
{
    const struct json_value *callers = json_get_literal(document, "callers");
    for (size_t index = 0U; index < callers->count; index++) {
        emit_call_findings(context, module, callers->items[index]);
    }
}

static const char *read_result_document(struct judge_context *context, const char *path, struct json_value **document)
{
    struct text bytes = {NULL, 0};
    if (path_is_link(path)) {
        return "damaged-result";
    }
    int problem = file_try_read(context->arena, path, &bytes);
    if (problem != 0) {
        look_note(path, problem);
        return look_means_absent(problem) ? "missing-result" : "damaged-result";
    }
    struct failure local;
    failure_clear(&local);
    if (!json_parse(context->arena, bytes, document, &local) || (*document)->kind != JSON_OBJECT) {
        return "damaged-result";
    }
    return NULL;
}

void promise_callers_read_answer(struct judge_context *context, const char *path, struct promise_callers_answer *answer)
{
    answer->problem = read_result_document(context, path, &answer->document);
    if (answer->problem != NULL) {
        return;
    }
    struct promise_callers_counts *counts = arena_allocate(context->arena, sizeof *counts);
    memset(counts, 0, sizeof *counts);
    answer->problem = promise_callers_check_shape(answer->module, answer->document, counts);
}

bool promise_callers_answer_counts(const struct promise_callers_answer *answer)
{
    return answer->document != NULL && (answer->problem == NULL || strcmp(answer->problem, "counts-mismatch") == 0);
}

bool promise_callers_report_answer(struct judge_context *context, const struct promise_callers_answer *answer,
                                   struct promise_callers_counts *total)
{
    if (answer->problem != NULL) {
        promise_callers_result_finding_value(context, &answer->module->label, answer->problem, answer->module->result);
    }
    if (!promise_callers_answer_counts(answer)) {
        return true;
    }
    emit_entries(context, answer->module, answer->document);
    return promise_callers_count_entries(answer->document, total) ||
           judge_internal_error(context, text_of("promise-callers: too many different reasons"));
}
