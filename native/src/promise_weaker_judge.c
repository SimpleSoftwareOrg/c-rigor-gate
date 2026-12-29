#include "promise_weaker_judge.h"

#include "buffer.h"
#include "promise_weaker.h"
#include "repo_path.h"

#include <stdlib.h>

struct promise_run {
    struct judge_context *context;
    struct promise_approval_state *approvals;
    size_t changed_count;
    size_t added_count;
    size_t removed_count;
    struct json_value *bindings;
};

static int compare_binding_files(const void *left, const void *right)
{
    const struct promise_file *first = *(const struct promise_file *const *)left;
    const struct promise_file *second = *(const struct promise_file *const *)right;
    return text_compare(first->path, second->path);
}

static struct json_value *binding_sha(struct arena *arena, const struct text *sha, bool has_side)
{
    return has_side && sha->length > 0 ? json_string(arena, *sha) : json_new(arena, JSON_NULL);
}

static struct json_value *binding_value(struct judge_context *context, const struct promise_file *file)
{
    struct arena *arena = context->arena;
    struct json_value *entry = json_new(arena, JSON_OBJECT);
    bool has_old = file->status != PROMISE_ADDED;
    bool has_new = file->status != PROMISE_REMOVED;
    json_put_text(arena, entry, "path", file->path);
    json_put_literal(arena, entry, "old_sha256", binding_sha(arena, &file->old_sha256, has_old));
    json_put_literal(arena, entry, "new_sha256", binding_sha(arena, &file->new_sha256, has_new));
    return entry;
}

static struct json_value *build_bindings(struct judge_context *context, const struct promise_file *files, size_t count)
{
    struct arena *arena = context->arena;
    struct json_value *bindings = json_new(arena, JSON_ARRAY);
    const struct promise_file **sorted = arena_allocate(arena, (count + 1) * sizeof *sorted);
    for (size_t i = 0; i < count; i++) {
        sorted[i] = &files[i];
    }
    if (count > 1) {
        qsort(sorted, count, sizeof *sorted, compare_binding_files);
    }
    for (size_t i = 0; i < count; i++) {
        json_append(arena, bindings, binding_value(context, sorted[i]));
    }
    return bindings;
}

static bool read_text_set(struct arena *arena, const struct json_value *value, struct text_set *out)
{
    if (value == NULL || !json_is_string_list(value)) {
        return false;
    }
    struct text *items = arena_allocate(arena, (value->count + 1) * sizeof *items);
    for (size_t i = 0; i < value->count; i++) {
        items[i] = value->items[i]->string;
    }
    return text_set_build(arena, items, value->count, out);
}

static bool carries_value(const struct json_value *value)
{
    if (value->kind == JSON_NULL) {
        return false;
    }
    if (value->kind == JSON_STRING) {
        return value->string.length > 0;
    }
    if (value->kind == JSON_ARRAY || value->kind == JSON_OBJECT) {
        return value->count > 0;
    }
    return true;
}

static bool carried_side_field(const struct json_value *entry, const char *prefix)
{
    for (size_t i = 0; i < entry->count; i++) {
        const struct json_member *member = &entry->members[i];
        if (text_starts_with(member->key, text_of(prefix)) && !text_is(member->key, "old_path") &&
            carries_value(member->value)) {
            return true;
        }
    }
    return false;
}

static bool reject_absent_side(struct judge_context *context, const struct json_value *entry, const char *prefix,
                               const char *message)
{
    if (!carried_side_field(entry, prefix)) {
        return true;
    }
    return judge_internal_error(context, text_of(message));
}

struct promise_bound {
    bool proved;
    long long unwind;
};

static bool read_optional_bound(struct judge_context *context, const struct json_value *entry, const char *key,
                                struct promise_bound *out)
{
    const struct json_value *value = json_get_literal(entry, key);
    *out = (struct promise_bound){.proved = false, .unwind = 0};
    if (value == NULL || value->kind == JSON_NULL) {
        return true;
    }
    if (!promise_is_non_negative(value)) {
        return judge_internal_error(context,
                                    text_of("promises manifest: unwind bounds must be non-negative integers or null"));
    }
    *out = (struct promise_bound){.proved = true, .unwind = value->integer};
    return true;
}

static bool read_sha_value(const struct json_value *entry, const char *key, struct text *out)
{
    const struct json_value *value = json_get_literal(entry, key);
    if (!promise_is_sha256(value)) {
        return false;
    }
    *out = value->string;
    return true;
}

static void load_lists(struct judge_context *context, struct promise_file *file, const struct json_value *entry)
{
    file->old_lists_ok = read_text_set(context->arena, json_get_literal(entry, "old_promises"), &file->old_promises);
    file->new_lists_ok = read_text_set(context->arena, json_get_literal(entry, "new_promises"), &file->new_promises);
    if (!file->old_lists_ok || !file->new_lists_ok) {
        promise_not_compared(context, file, "missing-promise-list", text_of(""));
    }
}

static void load_test_sha(struct promise_file *file, const struct json_value *entry)
{
    const struct json_value *test = json_get_literal(entry, "new_test_sha256");
    file->new_test_sha_ok = promise_is_sha256(test);
    if (file->new_test_sha_ok) {
        file->new_test_sha256 = test->string;
    }
}

static void load_pair_hashes(struct judge_context *context, struct promise_file *file, const struct json_value *entry)
{
    bool old_sha = read_sha_value(entry, "old_sha256", &file->old_sha256);
    bool new_sha = read_sha_value(entry, "new_sha256", &file->new_sha256);
    bool old_text = read_sha_value(entry, "old_text_sha256", &file->old_text_sha256);
    bool new_text = read_sha_value(entry, "new_text_sha256", &file->new_text_sha256);
    file->old_sha_ok = old_text;
    file->new_sha_ok = new_text;
    file->hashes_ok = old_sha && new_sha && old_text && new_text;
    if (!file->hashes_ok) {
        promise_not_compared(context, file, "sha256-mismatch", text_of(""));
    }
}

static void load_new_hashes(struct promise_file *file, const struct json_value *entry)
{
    file->new_sha_ok = read_sha_value(entry, "new_text_sha256", &file->new_text_sha256);
    file->hashes_ok = file->new_sha_ok;
    (void)read_sha_value(entry, "new_sha256", &file->new_sha256);
    load_test_sha(file, entry);
}

static bool read_old_path(struct judge_context *context, struct promise_file *file, const struct json_value *entry)
{
    const struct json_value *path = json_get_literal(entry, "old_path");
    if (path == NULL || path->kind == JSON_NULL) {
        return true;
    }
    if (!promise_is_non_empty_string(path)) {
        return judge_internal_error(context, text_of("promises manifest: old_path must be a non-empty string"));
    }
    file->has_old_path = true;
    file->old_path = path->string;
    return true;
}

static void load_removed_hashes(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    file->old_lists_ok = read_text_set(run->context->arena, json_get_literal(entry, "old_promises"),
                                       &file->old_promises);
    if (!file->old_lists_ok) {
        promise_not_compared(run->context, file, "missing-promise-list", text_of(""));
    }
    file->old_sha_ok = read_sha_value(entry, "old_text_sha256", &file->old_text_sha256);
    if (!file->old_sha_ok) {
        promise_not_compared(run->context, file, "sha256-mismatch", text_of(""));
    }
    (void)read_sha_value(entry, "old_sha256", &file->old_sha256);
}

static bool load_removed(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    if (!reject_absent_side(run->context, entry, "new_",
                            "promises manifest: removed file must not carry new_* fields")) {
        return false;
    }
    run->removed_count++;
    load_removed_hashes(run, file, entry);
    struct promise_bound bound;
    if (!read_optional_bound(run->context, entry, "old_unwind", &bound)) {
        return false;
    }
    file->old_proved = bound.proved;
    file->old_unwind = bound.unwind;
    return true;
}

static bool load_added(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    if (!reject_absent_side(run->context, entry, "old_",
                            "promises manifest: added file must not carry old_* fields")) {
        return false;
    }
    run->added_count++;
    struct promise_bound bound;
    if (!read_old_path(run->context, file, entry) ||
        !read_optional_bound(run->context, entry, "new_unwind", &bound)) {
        return false;
    }
    file->new_proved = bound.proved;
    file->new_unwind = bound.unwind;
    file->old_lists_ok = true;
    file->new_lists_ok = read_text_set(run->context->arena, json_get_literal(entry, "new_promises"),
                                       &file->new_promises);
    if (!file->new_lists_ok) {
        promise_not_compared(run->context, file, "missing-promise-list", text_of(""));
    }
    load_new_hashes(file, entry);
    return true;
}

static bool load_present(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    struct promise_bound old_bound;
    struct promise_bound new_bound;
    if (!read_optional_bound(run->context, entry, "old_unwind", &old_bound) ||
        !read_optional_bound(run->context, entry, "new_unwind", &new_bound)) {
        return false;
    }
    file->old_proved = old_bound.proved;
    file->old_unwind = old_bound.unwind;
    file->new_proved = new_bound.proved;
    file->new_unwind = new_bound.unwind;
    file->has_old_side = true;
    load_pair_hashes(run->context, file, entry);
    load_test_sha(file, entry);
    load_lists(run->context, file, entry);
    return true;
}

static bool set_status(struct promise_file *file, struct text state)
{
    if (text_is(state, "changed")) {
        file->status = PROMISE_CHANGED;
    } else if (text_is(state, "unchanged")) {
        file->status = PROMISE_UNCHANGED;
    } else if (text_is(state, "added")) {
        file->status = PROMISE_ADDED;
    } else if (text_is(state, "removed")) {
        file->status = PROMISE_REMOVED;
    } else {
        return false;
    }
    return true;
}

static bool load_common(struct judge_context *context, const struct json_value *entry, struct promise_file *file,
                        bool *recognized)
{
    if (entry->kind != JSON_OBJECT) {
        return judge_internal_error(context, text_of("promises manifest: each file entry must be an object"));
    }
    const struct json_value *path = json_get_literal(entry, "path");
    const struct json_value *target = json_get_literal(entry, "target");
    const struct json_value *state = json_get_literal(entry, "status");
    if (!promise_is_non_empty_string(path) || !promise_is_non_empty_string(target) ||
        !promise_is_non_empty_string(state)) {
        return judge_internal_error(context,
                                    text_of("promises manifest: file entry needs non-empty path, target and status"));
    }
    *file = (struct promise_file){.path = path->string, .shown = repo_path_display(context->arena, path->string),
                                  .target = target->string};
    *recognized = set_status(file, state->string);
    return true;
}

static bool load_entry(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    bool recognized = false;
    if (!load_common(run->context, entry, file, &recognized)) {
        return false;
    }
    if (!recognized) {
        return judge_internal_error(run->context,
                                    text_of("promises manifest: status must be changed, added, removed or unchanged"));
    }
    file->approvals = run->approvals;
    if (file->status == PROMISE_REMOVED) {
        return load_removed(run, file, entry);
    }
    if (file->status == PROMISE_ADDED) {
        return load_added(run, file, entry);
    }
    if (file->status == PROMISE_CHANGED) {
        run->changed_count++;
    }
    return load_present(run, file, entry);
}

static bool copy_old_side(struct promise_file *target, const struct promise_file *source)
{
    if (source->status == PROMISE_ADDED || !text_equal(source->path, target->old_path)) {
        return false;
    }
    target->old_proved = source->old_proved;
    target->old_unwind = source->old_unwind;
    target->old_sha256 = source->old_sha256;
    target->old_text_sha256 = source->old_text_sha256;
    target->old_promises = source->old_promises;
    target->old_lists_ok = source->old_lists_ok;
    target->old_sha_ok = source->old_sha_ok;
    target->has_old_side = true;
    target->old_path_matched = true;
    target->hashes_ok = source->old_sha_ok && target->new_sha_ok;
    return true;
}

static void resolve_old_paths(struct judge_context *context, struct promise_file *files, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (files[i].status != PROMISE_ADDED || !files[i].has_old_path) {
            continue;
        }
        bool matched = false;
        for (size_t j = 0; j < count; j++) {
            if (copy_old_side(&files[i], &files[j])) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            promise_not_compared(context, &files[i], "missing-old-file", text_of(""));
        }
    }
}

static void judge_compare_entry(struct judge_context *context, struct promise_file *file,
                                const struct json_value *entry)
{
    if (!file->hashes_ok) {
        return;
    }
    const struct json_value *result = json_get_literal(entry, "result");
    if (!promise_needs_compare(file)) {
        if (result != NULL && result->kind == JSON_OBJECT) {
            promise_judge_same_text_result(context, file, result);
        }
        return;
    }
    if (result == NULL || result->kind == JSON_NULL) {
        promise_not_compared(context, file, "missing-result", text_of(""));
        return;
    }
    if (result->kind != JSON_OBJECT) {
        promise_not_compared(context, file, "damaged-result", text_of(""));
        return;
    }
    promise_judge_changed_result(context, file, result);
}

static bool judge_files(struct promise_run *run, struct promise_file *files, const struct json_value *entries, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (files[i].status == PROMISE_REMOVED) {
            continue;
        }
        promise_judge_proof(run->context, &files[i], entries->items[i]);
        if (files[i].status != PROMISE_ADDED || files[i].has_old_side) {
            judge_compare_entry(run->context, &files[i], entries->items[i]);
        }
    }
    return promise_judge_global(run->context, files, count);
}

static bool put_metadata(const struct promise_run *run)
{
    struct arena *arena = run->context->arena;
    struct json_value *metadata = run->context->result->metadata;
    json_put_literal(arena, metadata, "changed", json_integer(arena, (long long)run->changed_count));
    json_put_literal(arena, metadata, "added", json_integer(arena, (long long)run->added_count));
    json_put_literal(arena, metadata, "removed", json_integer(arena, (long long)run->removed_count));
    json_put_literal(arena, metadata, "files", run->bindings);
    if (run->approvals != NULL) {
        struct json_value *used = NULL;
        if (!approvals_sorted_stems(run->context, &run->approvals->used, &used)) {
            return false;
        }
        json_put_literal(arena, metadata, "approvals_used", used);
    }
    return true;
}

static bool validate_manifest(struct judge_context *context, const struct json_value *promises,
                              const struct json_value **files)
{
    if (promises == NULL || promises->kind != JSON_OBJECT) {
        return judge_internal_error(context, text_of("promises manifest must be a JSON object"));
    }
    const struct json_value *schema = json_get_literal(promises, "schema");
    const struct json_value *items = json_get_literal(promises, "files");
    if (schema == NULL || schema->kind != JSON_INTEGER || !json_number_equals(schema, 1)) {
        return judge_internal_error(context, text_of("promises manifest schema must be 1"));
    }
    if (items == NULL || items->kind != JSON_ARRAY) {
        return judge_internal_error(context, text_of("promises manifest files must be an array"));
    }
    *files = items;
    return true;
}

static bool judge_manifest(struct promise_run *run, const struct json_value *files)
{
    struct promise_file *parsed = arena_allocate(run->context->arena, files->count * sizeof *parsed);
    for (size_t i = 0; i < files->count; i++) {
        if (!load_entry(run, &parsed[i], files->items[i])) {
            return false;
        }
    }
    resolve_old_paths(run->context, parsed, files->count);
    run->bindings = build_bindings(run->context, parsed, files->count);
    return judge_files(run, parsed, files, files->count);
}

bool promise_weaker_decide(struct judge_context *context, const struct json_value *promises,
                           const struct approval_set *approvals)
{
    const struct json_value *files = NULL;
    if (!validate_manifest(context, promises, &files)) {
        return false;
    }
    struct promise_approval_state state = {.set = approvals};
    approvals_stems_start(context->arena, &state.used, 16);
    state.capacity = 16;
    struct promise_run run = {.context = context, .approvals = approvals != NULL ? &state : NULL,
                              .bindings = json_new(context->arena, JSON_ARRAY)};
    if (files->count == 0) {
        (void)judge_finding(context, "nothing-to-judge", SEVERITY_INFO);
        return put_metadata(&run);
    }
    return judge_manifest(&run, files) && put_metadata(&run);
}

static bool load_optional_approvals(struct judge_context *context, struct approval_set *approvals, bool *loaded)
{
    const struct json_value *given = json_get_literal(context->manifest->inputs, "approvals");
    const char *path = NULL;
    *loaded = false;
    if (given == NULL || given->kind == JSON_NULL) {
        return true;
    }
    *loaded = true;
    return judge_path(context, "approvals", &path) && approvals_load_resolved(context, path, approvals);
}

bool promise_weaker_judge(struct judge_context *context)
{
    const char *path = NULL;
    struct json_value *promises = NULL;
    struct approval_set approvals;
    bool has_approvals = false;
    if (!judge_path(context, "promises", &path) || !judge_read_json(context, path, &promises) ||
        !load_optional_approvals(context, &approvals, &has_approvals)) {
        return false;
    }
    return promise_weaker_decide(context, promises, has_approvals ? &approvals : NULL);
}
