#include "promise_callers_judge.h"

bool promise_callers_is_exported(const struct promise_callers_export *export, struct text name)
{
    return !export->has_names || text_set_has(&export->names, name);
}

static void emit_exported(struct judge_context *context, struct text target, struct text name)
{
    struct json_value *finding = judge_finding(context, "caller-undecided", SEVERITY_INFO);
    json_put_literal(context->arena, finding, "module", json_string(context->arena, target));
    json_put_literal(context->arena, finding, "caller", json_new(context->arena, JSON_NULL));
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, "exported"));
}

static bool report_target(struct judge_context *context, const struct promise_callers_export *export,
                          struct promise_callers_counts *total)
{
    for (size_t index = 0U; index < export->promises.count; index++) {
        struct text name = export->promises.items[index];
        if (!promise_callers_is_exported(export, name)) {
            continue;
        }
        emit_exported(context, export->target, name);
        total->calls++;
        total->undecided++;
        if (!promise_callers_count_reason(total, text_of("exported"))) {
            return judge_internal_error(context, text_of("promise-callers: too many different reasons"));
        }
    }
    return true;
}

bool promise_callers_report_exports(struct judge_context *context, const struct promise_callers_plan *plan,
                                    struct promise_callers_counts *total)
{
    for (size_t index = 0U; index < plan->export_count; index++) {
        if (!report_target(context, &plan->exports[index], total)) {
            return false;
        }
    }
    return true;
}
