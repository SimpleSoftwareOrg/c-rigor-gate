#include "promise_targets.h"

#include "promise_path.h"
#include "pycheck.h"
#include "repo_path.h"

#include <stdlib.h>
#include <string.h>

struct promise_entry_value {
    struct text path;
    const struct json_value *blob;
    const struct json_value *base;
};

struct promise_change {
    struct text path;
    bool gone;
};

struct promise_build {
    const struct facts_set *facts;
    struct text *targets;
    size_t target_count;
    struct text *modules;
    size_t module_count;
};

static bool optional_blob(const struct json_value *value)
{
    if (value == NULL) {
        return false;
    }
    return value->kind == JSON_NULL || (value->kind == JSON_STRING && value->string.length > 0);
}

static bool promise_entry(const struct promise_targets_input *input, const struct json_value *entry,
                          struct promise_entry_value *out)
{
    static const char *const keys[] = {"path", "blob", "base_blob"};
    if (entry->kind != JSON_OBJECT || !pycheck_exact_keys(entry, (struct name_list){keys, 3})) {
        return failure_raise(input->failure, "InternalError", text_of("promises entries must be path, blob and base_blob"));
    }
    const struct json_value *path = json_get_literal(entry, "path");
    out->path = path->string;
    out->blob = json_get_literal(entry, "blob");
    out->base = json_get_literal(entry, "base_blob");
    struct text prefix;
    if (path->kind != JSON_STRING || repo_path_unsafe_reason(out->path) != NULL || !promise_path(out->path, &prefix)) {
        return failure_raise(input->failure, "InternalError", text_of("promise path is not a promised path"));
    }
    if (!optional_blob(out->blob) || !optional_blob(out->base) ||
        (out->blob->kind == JSON_NULL && out->base->kind == JSON_NULL)) {
        return failure_raise(input->failure, "InternalError", text_of("promise entry needs a blob or a base_blob"));
    }
    return true;
}

static bool same_optional(const struct json_value *left, const struct json_value *right)
{
    if (left->kind == JSON_NULL || right->kind == JSON_NULL) {
        return left->kind == right->kind;
    }
    return text_equal(left->string, right->string);
}

static bool changed_entry(const struct json_value *blob, const struct json_value *base)
{
    return !same_optional(blob, base);
}

static bool gather_changed(const struct promise_targets_input *input, struct text *paths,
                           struct promise_change *changes, size_t *changed_count)
{
    *changed_count = 0;
    for (size_t index = 0; index < input->promises->count; index++) {
        struct promise_entry_value entry = {0};
        if (!promise_entry(input, input->promises->items[index], &entry)) {
            return false;
        }
        paths[index] = entry.path;
        if (changed_entry(entry.blob, entry.base)) {
            changes[*changed_count] = (struct promise_change){entry.path, entry.blob->kind == JSON_NULL};
            (*changed_count)++;
        }
    }
    return true;
}

static int compare_change(const void *left, const void *right)
{
    const struct promise_change *first = left;
    const struct promise_change *second = right;
    return text_compare(first->path, second->path);
}

static bool collect_changed(const struct promise_targets_input *input, struct promise_change **changes,
                            size_t *changed_count)
{
    if (input->promises == NULL || input->promises->kind != JSON_ARRAY) {
        return failure_raise(input->failure, "InternalError", text_of("assemble promises must be a list"));
    }
    size_t count = input->promises->count;
    struct text *paths = arena_allocate(input->arena, (count + 1) * sizeof *paths);
    *changes = arena_allocate(input->arena, (count + 1) * sizeof **changes);
    if (!gather_changed(input, paths, *changes, changed_count)) {
        return false;
    }
    struct text_set unique;
    if (!text_set_build(input->arena, paths, count, &unique)) {
        return failure_raise(input->failure, "InternalError", text_of("duplicate promise path in assemble metadata"));
    }
    qsort(*changes, *changed_count, sizeof **changes, compare_change);
    return true;
}

static struct text directory_of(struct text path)
{
    size_t slash = path.length;
    while (slash > 0 && path.bytes[slash - 1] != '/') {
        slash--;
    }
    return (struct text){path.bytes, slash > 0 ? slash - 1 : 0};
}

static struct text label_package(struct text label)
{
    size_t start = 0;
    while (start + 1 < label.length && !(label.bytes[start] == '/' && label.bytes[start + 1] == '/')) {
        start++;
    }
    if (start + 1 >= label.length) {
        return (struct text){label.bytes, 0};
    }
    start += 2;
    size_t end = start;
    while (end < label.length && label.bytes[end] != ':') {
        end++;
    }
    return (struct text){label.bytes + start, end - start};
}

static bool base_is(struct text path, const char *name)
{
    return text_is(text_after_last(path, '/'), name);
}

static bool is_source_file(struct text path)
{
    struct text name = text_after_last(path, '/');
    return name.length >= 2 && name.bytes[name.length - 2] == '.' && name.bytes[name.length - 1] == 'c';
}

static void add_problem(struct promise_target_selection *selection, struct promise_target_problem problem)
{
    selection->problems[selection->problem_count++] = problem;
}

static void validate_targets(const struct facts_set *facts, struct promise_target_selection *selection)
{
    for (size_t index = 0; index < facts->count; index++) {
        const struct facts *item = &facts->items[index];
        if (!text_is(item->kind, "c_promise")) {
            continue;
        }
        if (item->promise.functions.count == 0) {
            add_problem(selection, (struct promise_target_problem){PROMISE_TARGET_WITHOUT_FUNCTION, text_of(""), item->label, text_of("")});
        }
        if (item->promise.module.length == 0 || facts_find(facts, item->promise.module) == NULL) {
            add_problem(selection, (struct promise_target_problem){PROMISE_MODULE_NOT_FOUND, text_of(""), item->label, item->promise.module});
        }
    }
}

static bool target_owns_source(const struct facts *item, struct text path)
{
    return text_is(item->kind, "c_promise") && text_set_has(&item->promise.sources, path);
}

static void select_target(struct promise_build *build, const struct facts *item)
{
    build->targets[build->target_count++] = item->label;
    if (facts_find(build->facts, item->promise.module) != NULL) {
        build->modules[build->module_count++] = item->promise.module;
    }
}

static size_t select_direct(struct promise_build *build, struct text path)
{
    size_t count = 0;
    for (size_t index = 0; index < build->facts->count; index++) {
        if (target_owns_source(&build->facts->items[index], path)) {
            select_target(build, &build->facts->items[index]);
            count++;
        }
    }
    return count;
}

static void select_all(struct promise_build *build)
{
    for (size_t index = 0; index < build->facts->count; index++) {
        if (text_is(build->facts->items[index].kind, "c_promise")) {
            select_target(build, &build->facts->items[index]);
        }
    }
}

static void select_package(struct promise_build *build, struct text package)
{
    for (size_t index = 0; index < build->facts->count; index++) {
        const struct facts *item = &build->facts->items[index];
        if (text_is(item->kind, "c_promise") && text_equal(label_package(item->label), package)) {
            select_target(build, item);
        }
    }
}

static void scan_change(struct promise_build *build, struct promise_change change,
                        struct promise_target_selection *selection)
{
    if (is_source_file(change.path)) {
        if (!change.gone && select_direct(build, change.path) == 0) {
            add_problem(selection, (struct promise_target_problem){PROMISE_FILE_WITHOUT_TARGET, change.path, text_of(""), text_of("")});
        }
        return;
    }
    if (!change.gone && base_is(change.path, "BUCK")) {
        select_package(build, directory_of(change.path));
        return;
    }
    select_all(build);
}

static void scan_changed(const struct promise_change *changes, size_t changed_count, struct promise_build *build,
                         struct promise_target_selection *selection)
{
    for (size_t index = 0; index < changed_count; index++) {
        scan_change(build, changes[index], selection);
    }
}

bool promise_targets_select(const struct promise_targets_input *input, struct promise_target_selection *selection)
{
    memset(selection, 0, sizeof *selection);
    size_t count = input->promises != NULL && input->promises->kind == JSON_ARRAY ? input->promises->count : 0;
    struct promise_change *changes = NULL;
    size_t changed_count = 0;
    if (!collect_changed(input, &changes, &changed_count)) {
        return false;
    }
    size_t capacity = (changed_count + 1) * (input->facts->count + 1);
    struct promise_build build = {input->facts, NULL, 0, NULL, 0};
    build.targets = arena_allocate(input->arena, capacity * sizeof *build.targets);
    build.modules = arena_allocate(input->arena, capacity * sizeof *build.modules);
    selection->problems = arena_allocate(input->arena, (count + input->facts->count + 1) * 2 * sizeof *selection->problems);
    validate_targets(input->facts, selection);
    scan_changed(changes, changed_count, &build, selection);
    (void)text_set_build(input->arena, build.targets, build.target_count, &selection->targets);
    (void)text_set_build(input->arena, build.modules, build.module_count, &selection->modules);
    return true;
}
