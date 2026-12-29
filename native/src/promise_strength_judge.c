#include "promise_strength.h"

#include "buffer.h"
#include "directory.h"
#include "facts.h"
#include "promise_targets.h"

#include <string.h>

static bool load_promises(struct judge_context *context, struct json_value **promises, struct facts_set *facts,
                          struct promise_target_selection *selection)
{
    const char *promises_path = NULL;
    const char *facts_path = NULL;
    if (!judge_path(context, "promises", &promises_path) || !judge_path(context, "facts", &facts_path) ||
        !judge_read_json(context, promises_path, promises) ||
        !facts_load_directory(context->arena, facts_path, facts, context->failure)) {
        return false;
    }
    struct promise_targets_input input = {context->arena, *promises, facts, context->failure};
    return promise_targets_select(&input, selection);
}

static bool input_text(struct judge_context *context, const char *role, const char *missing)
{
    const struct json_value *value = json_get_literal(context->manifest->inputs, role);
    if (value == NULL || value->kind != JSON_STRING || value->string.length == 0) {
        return judge_internal_error(context, text_of(missing));
    }
    return true;
}

static bool load_reports(struct judge_context *context, struct mutant_reports *reports)
{
    const char *path = NULL;
    if (!input_text(context, "reports", "promise-author needs mutation reports") ||
        !judge_path(context, "reports", &path)) {
        return false;
    }
    if (!directory_exists(path)) {
        return judge_internal_error(context, text_of("promise-author: mutation reports directory is missing"));
    }
    return mutants_load_reports_any(context, path, reports);
}

static bool load_results(struct judge_context *context, const char *role, struct results_files *files)
{
    const char *path = NULL;
    const char *missing = text_is(text_of(role), "release") ? "promise-author needs release results"
                                                             : "promise-author needs san results";
    if (!input_text(context, role, missing) || !judge_path(context, role, &path)) {
        return false;
    }
    if (!directory_exists(path)) {
        struct buffer message;
        buffer_start(&message, context->arena);
        buffer_add_string(&message, "promise-author: ");
        buffer_add_string(&message, role);
        buffer_add_string(&message, " results directory is missing");
        return judge_internal_error(context, buffer_text(&message));
    }
    return results_parse_directory(context->arena, path, files, context->failure);
}

static bool load_approvals(struct judge_context *context, struct approval_set *approvals, bool *present)
{
    const struct json_value *value = json_get_literal(context->manifest->inputs, "approvals");
    const char *path = NULL;
    *present = value != NULL && value->kind == JSON_STRING;
    if (!*present) {
        return true;
    }
    return judge_path(context, "approvals", &path) && approvals_load_resolved(context, path, approvals);
}

bool promise_strength_judge(struct judge_context *context)
{
    struct json_value *promises = NULL;
    struct facts_set facts;
    struct promise_target_selection selection;
    struct mutant_reports reports;
    struct results_files release;
    struct results_files san;
    struct approval_set approvals;
    bool present = false;
    memset(&approvals, 0, sizeof approvals);
    if (!load_promises(context, &promises, &facts, &selection) || !load_reports(context, &reports) ||
        !load_results(context, "release", &release) || !load_results(context, "san", &san) ||
        !load_approvals(context, &approvals, &present)) {
        return false;
    }
    struct promise_strength_input input = {context, &selection, &facts, &reports, &release, &san,
                                           present ? &approvals : NULL};
    return promise_strength_decide(&input);
}
