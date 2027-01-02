#include "promise_callers_plan.h"

#include "buffer.h"

#include <string.h>

static const char *const bad_promises = "promise-callers: plan promises must be a list of non-empty names";

static bool plan_error(struct judge_context *context, const char *message)
{
    return judge_internal_error(context, text_of(message));
}

static bool plan_string(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

static bool read_string_list(struct judge_context *context, const struct json_value *value, struct text_set *set,
                             const char *bad)
{
    if (value == NULL || value->kind != JSON_ARRAY) {
        return plan_error(context, bad);
    }
    struct text *items = arena_allocate(context->arena, (value->count + 1) * sizeof *items);
    for (size_t index = 0; index < value->count; index++) {
        if (!plan_string(value->items[index])) {
            return plan_error(context, bad);
        }
        items[index] = value->items[index]->string;
    }
    if (!text_set_build(context->arena, items, value->count, set)) {
        return plan_error(context, "promise-callers: plan lists a file or promise twice");
    }
    return true;
}

static bool read_result_field(struct judge_context *context, const struct json_value *entry,
                              struct promise_callers_module *module)
{
    const struct json_value *value = json_get_literal(entry, "result");
    if (value == NULL) {
        return plan_error(context, "promise-callers: plan module needs result");
    }
    if (value->kind == JSON_NULL) {
        module->has_result = false;
        return true;
    }
    if (!plan_string(value)) {
        return plan_error(context, "promise-callers: plan result must be a non-empty string or null");
    }
    module->has_result = true;
    module->result = value->string;
    return true;
}

static bool read_reason(struct judge_context *context, const struct json_value *entry, struct promise_callers_module *module)
{
    const struct json_value *reason = json_get_literal(entry, "why");
    if (reason == NULL) {
        return true;
    }
    if (module->has_result || !plan_string(reason)) {
        return plan_error(context, "promise-callers: plan why must say in words why a module has no result");
    }
    module->reason = reason->string;
    return true;
}

static bool read_unread(struct judge_context *context, const struct json_value *entry, struct promise_callers_module *module)
{
    const struct json_value *unread = json_get_literal(entry, "unread");
    if (entry->count != 3 || !json_is_string(unread, "other-platform")) {
        return plan_error(context, "promise-callers: a plan module that was not read has only module, promises and a known unread");
    }
    module->unread = unread->string;
    return read_string_list(context, json_get_literal(entry, "promises"), &module->promises, bad_promises);
}

static bool is_source(const struct json_value *item)
{
    return item->kind == JSON_OBJECT && item->count == 2 && plan_string(json_get_literal(item, "path")) &&
           plan_string(json_get_literal(item, "preprocessed_sha256"));
}

static bool read_sources(struct judge_context *context, const struct json_value *entry, struct promise_callers_module *module)
{
    const struct json_value *value = json_get_literal(entry, "sources");
    bool good = value != NULL && value->kind == JSON_ARRAY && value->count > 0;
    for (size_t index = 0; good && index < value->count; index++) {
        good = is_source(value->items[index]) &&
               text_set_has(&module->files, json_get_literal(value->items[index], "path")->string);
    }
    module->sources = value;
    return good || plan_error(context, "promise-callers: plan sources must be files of the module with their digests");
}

static bool read_checked(struct judge_context *context, const struct json_value *entry,
                         struct promise_callers_module *module)
{
    size_t optional = json_get_literal(entry, "why") == NULL ? 0U : 1U;
    if (entry->count != 5U + optional) {
        return plan_error(context, "promise-callers: each plan module must have module, files, promises, sources and result");
    }
    return read_string_list(context, json_get_literal(entry, "files"), &module->files,
                            "promise-callers: plan files must be a list of non-empty paths") &&
           read_string_list(context, json_get_literal(entry, "promises"), &module->promises,
                            bad_promises) &&
           read_sources(context, entry, module) && read_result_field(context, entry, module) &&
           read_reason(context, entry, module);
}

static bool read_module(struct judge_context *context, const struct json_value *entry,
                        struct promise_callers_module *module)
{
    memset(module, 0, sizeof *module);
    if (entry == NULL || entry->kind != JSON_OBJECT) {
        return plan_error(context, "promise-callers: each plan module must be an object");
    }
    const struct json_value *label = json_get_literal(entry, "module");
    if (!plan_string(label)) {
        return plan_error(context, "promise-callers: plan module needs a non-empty module label");
    }
    module->label = label->string;
    return json_get_literal(entry, "unread") != NULL ? read_unread(context, entry, module) : read_checked(context, entry, module);
}

static bool module_seen(const struct promise_callers_plan *plan, struct text label)
{
    for (size_t index = 0; index < plan->count; index++) {
        if (text_equal(plan->modules[index].label, label)) {
            return true;
        }
    }
    return false;
}

static bool read_filled_list(struct judge_context *context, const struct json_value *value, struct text_set *set,
                             const char *bad)
{
    return read_string_list(context, value, set, bad) && (set->count > 0U || plan_error(context, bad));
}

static bool read_names(struct judge_context *context, const struct json_value *entry, struct promise_callers_export *export)
{
    static const char *const bad_names = "promise-callers: plan names must be a list of non-empty names, and not an empty one";
    export->has_names = json_get_literal(entry, "names") != NULL;
    return !export->has_names || read_filled_list(context, json_get_literal(entry, "names"), &export->names, bad_names);
}

static bool read_export(struct judge_context *context, const struct json_value *entry, struct promise_callers_export *export)
{
    memset(export, 0, sizeof *export);
    size_t optional = entry->kind == JSON_OBJECT && json_get_literal(entry, "names") != NULL ? 1U : 0U;
    if (entry->kind != JSON_OBJECT || entry->count != 2U + optional || !plan_string(json_get_literal(entry, "target"))) {
        return plan_error(context, "promise-callers: each plan export must have target, promises and, for a list, names");
    }
    export->target = json_get_literal(entry, "target")->string;
    return read_filled_list(context, json_get_literal(entry, "promises"), &export->promises,
                            "promise-callers: a plan export links at least one promise, each a non-empty name") &&
           read_names(context, entry, export);
}

static bool load_exports(struct judge_context *context, const struct json_value *items, struct promise_callers_plan *plan)
{
    plan->export_count = items->count;
    plan->exports = arena_allocate(context->arena, (plan->export_count + 1) * sizeof *plan->exports);
    struct text *targets = arena_allocate(context->arena, (plan->export_count + 1) * sizeof *targets);
    for (size_t index = 0; index < plan->export_count; index++) {
        if (!read_export(context, items->items[index], &plan->exports[index])) {
            return false;
        }
        targets[index] = plan->exports[index].target;
    }
    struct text_set every;
    return text_set_build(context->arena, targets, plan->export_count, &every) ||
           plan_error(context, "promise-callers: plan names a target of its exports twice");
}

static bool load_modules(struct judge_context *context, const struct json_value *items,
                         struct promise_callers_plan *plan)
{
    plan->count = items->count;
    plan->modules = arena_allocate(context->arena, (plan->count + 1) * sizeof *plan->modules);
    for (size_t index = 0; index < plan->count; index++) {
        if (!read_module(context, items->items[index], &plan->modules[index])) {
            return false;
        }
        if (module_seen(&(struct promise_callers_plan){.modules = plan->modules, .count = index}, plan->modules[index].label)) {
            return plan_error(context, "promise-callers: plan names a module twice");
        }
    }
    return true;
}

bool promise_callers_plan_load(struct judge_context *context, const struct json_value *document,
                               struct promise_callers_plan *plan)
{
    if (document == NULL || document->kind != JSON_OBJECT || document->count != 3 ||
        !json_number_equals(json_get_literal(document, "schema"), 3)) {
        return plan_error(context, "promise-callers: plan must be {schema: 3, modules: [...], exports: [...]}");
    }
    const struct json_value *modules = json_get_literal(document, "modules");
    const struct json_value *exports = json_get_literal(document, "exports");
    if (modules == NULL || modules->kind != JSON_ARRAY || exports == NULL || exports->kind != JSON_ARRAY) {
        return plan_error(context, "promise-callers: plan modules and exports must be arrays");
    }
    return load_modules(context, modules, plan) && load_exports(context, exports, plan);
}
