#include "promise_targets_judge.h"

#include "facts.h"
#include "promise_targets.h"

static void emit_problem(struct judge_context *context, const struct promise_target_problem *problem)
{
    if (problem->kind == PROMISE_FILE_WITHOUT_TARGET) {
        struct json_value *finding = judge_finding(context, "promise-file-without-target", SEVERITY_ERROR);
        json_put_text(context->arena, finding, "path", problem->path);
    } else if (problem->kind == PROMISE_TARGET_WITHOUT_FUNCTION) {
        struct json_value *finding = judge_finding(context, "promise-target-without-function", SEVERITY_ERROR);
        json_put_text(context->arena, finding, "target", problem->target);
    } else {
        struct json_value *finding = judge_finding(context, "promise-module-not-found", SEVERITY_ERROR);
        json_put_text(context->arena, finding, "target", problem->target);
        json_put_text(context->arena, finding, "module", problem->module);
    }
}

static bool promise_targets_judge_run(struct judge_context *context)
{
    const char *promises_path = NULL;
    const char *facts_path = NULL;
    struct json_value *promises = NULL;
    struct facts_set facts;
    if (!judge_path(context, "promises", &promises_path) || !judge_path(context, "facts", &facts_path) ||
        !judge_read_json(context, promises_path, &promises) ||
        !facts_load_directory(context->arena, facts_path, &facts, context->failure)) {
        return false;
    }
    struct promise_target_selection selection;
    struct promise_targets_input input = {context->arena, promises, &facts, context->failure};
    if (!promise_targets_select(&input, &selection)) {
        return false;
    }
    for (size_t i = 0; i < selection.problem_count; i++) {
        emit_problem(context, &selection.problems[i]);
    }
    json_put_literal(context->arena, context->result->metadata, "targets", text_set_json(context->arena, &selection.targets));
    json_put_literal(context->arena, context->result->metadata, "modules", text_set_json(context->arena, &selection.modules));
    return true;
}

bool promise_targets_judge(struct judge_context *context)
{
    return promise_targets_judge_run(context);
}
