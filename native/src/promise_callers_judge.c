#include "promise_callers_judge.h"

#include "buffer.h"
#include "directory.h"
#include "pycheck.h"

#include <string.h>

enum {
    JUDGE_MAX_FOUND = 65536,
    JUDGE_MAX_WALK = 64,
    JUDGE_PATH_MAX = 1024
};

struct judged_result {
    const struct promise_callers_module *module;
    char *path;
    struct text relative;
    bool inside;
    bool duplicate;
};

struct judge_walk_item {
    char *path;
    char *relative;
};

static struct judge_walk_item g_walk[JUDGE_MAX_WALK];
static struct text g_found[JUDGE_MAX_FOUND];
static size_t g_found_count;

static char *strip_trailing_slash(struct arena *arena, const char *path)
{
    size_t length = strlen(path);
    while (length > 1U && path[length - 1U] == '/') {
        length--;
    }
    return arena_copy(arena, path, length);
}

static bool has_prefix(struct text path, const char *prefix)
{
    size_t length = strlen(prefix);
    if (path.length < length || memcmp(path.bytes, prefix, length) != 0) {
        return false;
    }
    return path.length == length || path.bytes[length] == '/' || (length == 1U && prefix[0] == '/');
}

static struct text relative_path(struct arena *arena, const char *prefix, const char *path)
{
    size_t length = strlen(prefix);
    const char *start = path;
    if (strcmp(prefix, ".") == 0 && strncmp(path, "./", 2U) == 0) {
        start = path + 2;
    } else if (length == 1U && prefix[0] == '/') {
        start = path + 1;
    } else if (path[length] == '/') {
        start = path + length + 1U;
    }
    return text_of(arena_copy(arena, start, strlen(start)));
}

static bool safe_relative(struct text value)
{
    size_t start = 0U;
    for (size_t index = 0U; index <= value.length; index++) {
        bool edge = index == value.length || value.bytes[index] == '/';
        if (!edge) {
            continue;
        }
        size_t length = index - start;
        if (length == 0U || (length == 1U && value.bytes[start] == '.') ||
            (length == 2U && value.bytes[start] == '.' && value.bytes[start + 1U] == '.')) {
            return false;
        }
        start = index + 1U;
    }
    return true;
}

static char *join_result_path(struct arena *arena, const char *prefix, struct text result)
{
    struct buffer path;
    buffer_start(&path, arena);
    buffer_add_string(&path, prefix);
    if (!(prefix[0] == '/' && prefix[1] == '\0')) {
        buffer_add_byte(&path, '/');
    }
    buffer_add_text(&path, result);
    buffer_add_byte(&path, '\0');
    return path.bytes;
}

static void resolve_one(struct arena *arena, const char *prefix, const struct promise_callers_module *module,
                        struct judged_result *out)
{
    memset(out, 0, sizeof *out);
    out->module = module;
    if (!module->has_result) {
        return;
    }
    if (has_prefix(module->result, prefix)) {
        out->path = arena_copy(arena, module->result.bytes, module->result.length);
        out->relative = relative_path(arena, prefix, out->path);
        out->inside = safe_relative(out->relative);
        return;
    }
    if ((module->result.length > 0U && module->result.bytes[0] == '/') || !safe_relative(module->result)) {
        out->path = arena_copy(arena, module->result.bytes, module->result.length);
        return;
    }
    out->path = join_result_path(arena, prefix, module->result);
    out->inside = true;
    out->relative = relative_path(arena, prefix, out->path);
}

static void mark_duplicates(struct judged_result *results, size_t count)
{
    for (size_t index = 0U; index < count; index++) {
        if (results[index].path == NULL) {
            continue;
        }
        for (size_t other = index + 1U; other < count; other++) {
            if (results[other].path != NULL && strcmp(results[index].path, results[other].path) == 0) {
                results[index].duplicate = true;
                results[other].duplicate = true;
            }
        }
    }
}

static void report_duplicates(struct judge_context *context, struct judged_result *results, size_t count)
{
    for (size_t index = 0U; index < count; index++) {
        if (results[index].duplicate) {
            promise_callers_result_finding_value(context, &results[index].module->label, "doubled-result",
                                                 results[index].module->result);
        }
    }
}

static bool add_found(struct judge_context *context, const char *relative)
{
    if (strlen(relative) >= JUDGE_PATH_MAX) {
        return judge_internal_error(context, text_of("promise-callers: result file path is too long"));
    }
    if (g_found_count >= JUDGE_MAX_FOUND) {
        return judge_internal_error(context, text_of("promise-callers: too many result files"));
    }
    g_found[g_found_count++] = text_of(arena_copy(context->arena, relative, strlen(relative)));
    return true;
}

static bool push_walk(struct judge_context *context, size_t *walk_count, const char *path, const char *relative)
{
    if (*walk_count >= JUDGE_MAX_WALK) {
        return judge_internal_error(context, text_of("promise-callers: results directory nests too deep"));
    }
    g_walk[*walk_count].path = arena_copy(context->arena, path, strlen(path));
    g_walk[*walk_count].relative = arena_copy(context->arena, relative, strlen(relative));
    (*walk_count)++;
    return true;
}

static char *join_relative(struct arena *arena, const char *parent, struct text name)
{
    struct buffer path;
    buffer_start(&path, arena);
    if (parent[0] != '\0') {
        buffer_add_string(&path, parent);
        buffer_add_byte(&path, '/');
    }
    buffer_add_text(&path, name);
    buffer_add_byte(&path, '\0');
    return path.bytes;
}

static bool walk_entry(struct judge_context *context, size_t *walk_count, const struct judge_walk_item *item,
                       struct text name)
{
    char *full = directory_join(context->arena, item->path, name);
    char *relative = join_relative(context->arena, item->relative, name);
    if (directory_exists(full) && !path_is_link(full)) {
        return push_walk(context, walk_count, full, relative);
    }
    return add_found(context, relative);
}

static bool walk_results(struct judge_context *context, const char *directory)
{
    size_t walk_count = 0U;
    g_found_count = 0U;
    if (!push_walk(context, &walk_count, directory, "")) {
        return false;
    }
    while (walk_count > 0U) {
        struct judge_walk_item item = g_walk[--walk_count];
        struct directory_listing listing;
        if (!directory_list(context->arena, item.path, &listing, context->failure)) {
            return false;
        }
        for (size_t index = 0U; index < listing.count; index++) {
            if (!walk_entry(context, &walk_count, &item, listing.names[index])) {
                return false;
            }
        }
    }
    return true;
}

static void report_extra_results(struct judge_context *context, const struct text_set *expected)
{
    for (size_t index = 0U; index < g_found_count; index++) {
        if (!text_set_has(expected, g_found[index])) {
            struct json_value *finding = promise_callers_result_finding(context, NULL, "unknown-result");
            json_put_literal(context->arena, finding, "result", json_string(context->arena, g_found[index]));
        }
    }
}

static bool read_plan_and_results(struct judge_context *context, const char *role, const char *message,
                                  const char **path)
{
    if (!judge_path(context, role, path)) {
        return false;
    }
    if (!directory_exists(*path)) {
        return judge_internal_error(context, text_of(message));
    }
    return true;
}

static void report_unread(struct judge_context *context, const struct promise_callers_module *module)
{
    struct json_value *finding = judge_finding(context, "caller-module-unread", SEVERITY_INFO);
    json_put_literal(context->arena, finding, "module", json_string(context->arena, module->label));
    json_put_literal(context->arena, finding, "reason", json_string(context->arena, module->unread));
}

static void report_missing(struct judge_context *context, const struct promise_callers_module *module)
{
    struct json_value *finding = promise_callers_result_finding(context, &module->label, "missing-result");
    if (module->reason.length > 0U) {
        json_put_literal(context->arena, finding, "why", json_string(context->arena, module->reason));
    }
}

static bool is_readable(const struct judged_result *result)
{
    return result->module->unread.length == 0U && result->module->has_result && !result->duplicate && result->inside;
}

static bool report_one_result(struct judge_context *context, const struct judged_result *result,
                              const struct promise_callers_answer *answer, struct promise_callers_counts *total)
{
    const struct promise_callers_module *module = result->module;
    if (is_readable(result)) {
        return promise_callers_report_answer(context, answer, total);
    }
    if (module->unread.length > 0U) {
        report_unread(context, module);
        total->unread_modules++;
    } else if (!module->has_result) {
        report_missing(context, module);
    } else if (!result->duplicate) {
        promise_callers_result_finding_value(context, &module->label, "foreign-result", module->result);
    }
    return true;
}

static void build_expected(struct judge_context *context, const struct judged_result *results, size_t count,
                           struct text_set *expected)
{
    struct text *items = arena_allocate(context->arena, (count + 1) * sizeof *items);
    size_t item_count = 0U;
    for (size_t index = 0U; index < count; index++) {
        if (results[index].inside && results[index].relative.length > 0U) {
            items[item_count++] = results[index].relative;
        }
    }
    (void)text_set_build(context->arena, items, item_count, expected);
}

struct results_run {
    struct judge_context *context;
    const struct promise_callers_plan *plan;
    struct judged_result *results;
    const char *results_dir;
    struct promise_callers_counts *total;
};

static struct promise_callers_answer *read_answers(const struct results_run *run)
{
    struct arena *arena = run->context->arena;
    struct promise_callers_answer *answers = arena_allocate(arena, (run->plan->count + 1U) * sizeof *answers);
    for (size_t index = 0U; index < run->plan->count; index++) {
        answers[index] = (struct promise_callers_answer){run->results[index].module, NULL, NULL};
        if (is_readable(&run->results[index])) {
            promise_callers_read_answer(run->context, run->results[index].path, &answers[index]);
        }
    }
    promise_callers_settle_conditions(arena, run->plan, answers);
    return answers;
}

static bool process_results(struct results_run *run)
{
    struct text_set expected;
    build_expected(run->context, run->results, run->plan->count, &expected);
    const struct promise_callers_answer *answers = read_answers(run);
    for (size_t index = 0U; index < run->plan->count; index++) {
        if (!report_one_result(run->context, &run->results[index], &answers[index], run->total)) {
            return false;
        }
    }
    if (!promise_callers_report_exports(run->context, run->plan, run->total) || !walk_results(run->context, run->results_dir)) {
        return false;
    }
    report_extra_results(run->context, &expected);
    return true;
}

static bool load_inputs(struct judge_context *context, struct promise_callers_plan *plan, const char **results_dir)
{
    const char *plan_path = NULL;
    struct json_value *document = NULL;
    if (!judge_path(context, "plan", &plan_path) || !judge_read_json(context, plan_path, &document) ||
        !promise_callers_plan_load(context, document, plan)) {
        return false;
    }
    return read_plan_and_results(context, "results", "promise-callers: results path is not a directory", results_dir);
}

static struct json_value *build_reasons(struct judge_context *context, const struct promise_callers_counts *total)
{
    struct json_value *reasons = json_new(context->arena, JSON_OBJECT);
    for (size_t index = 0U; index < total->reason_count; index++) {
        json_put_literal(context->arena, reasons, total->reasons[index].reason,
                         json_integer(context->arena, (long long)total->reasons[index].count));
    }
    return reasons;
}

static void put_metadata(struct judge_context *context, const struct promise_callers_counts *total)
{
    struct json_value *metadata = context->result->metadata;
    json_put_literal(context->arena, metadata, "callers", json_integer(context->arena, total->callers));
    json_put_literal(context->arena, metadata, "calls", json_integer(context->arena, total->calls));
    json_put_literal(context->arena, metadata, "shown", json_integer(context->arena, total->shown));
    json_put_literal(context->arena, metadata, "not-shown", json_integer(context->arena, total->not_shown));
    json_put_literal(context->arena, metadata, "undecided", json_integer(context->arena, total->undecided));
    json_put_literal(context->arena, metadata, "undecided-reasons", build_reasons(context, total));
    if (total->under_own > 0) {
        json_put_literal(context->arena, metadata, "shown-under-own-promise", json_integer(context->arena, total->under_own));
    }
    if (total->unread_modules > 0) {
        json_put_literal(context->arena, metadata, "modules-unread", json_integer(context->arena, total->unread_modules));
    }
}

bool promise_callers_judge(struct judge_context *context)
{
    struct promise_callers_plan plan;
    const char *results_dir = NULL;
    if (!load_inputs(context, &plan, &results_dir)) {
        return false;
    }
    char *prefix = strip_trailing_slash(context->arena, results_dir);
    struct judged_result *results = arena_allocate(context->arena, (plan.count + 1) * sizeof *results);
    for (size_t index = 0U; index < plan.count; index++) {
        resolve_one(context->arena, prefix, &plan.modules[index], &results[index]);
    }
    mark_duplicates(results, plan.count);
    report_duplicates(context, results, plan.count);
    struct promise_callers_counts *total = arena_allocate(context->arena, sizeof *total);
    memset(total, 0, sizeof *total);
    struct results_run run = {context, &plan, results, prefix, total};
    if (!process_results(&run)) {
        return false;
    }
    put_metadata(context, total);
    return true;
}
