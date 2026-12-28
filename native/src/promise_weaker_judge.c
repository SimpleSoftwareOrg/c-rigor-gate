#include "promise_weaker_judge.h"

#include "buffer.h"
#include "promise_weaker.h"
#include "repo_path.h"

struct promise_run {
    struct judge_context *context;
    struct promise_approval_state *approvals;
    size_t changed_count;
    size_t added_count;
    size_t removed_count;
};

static bool is_lower_hex(char character)
{
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
}

bool promise_is_sha256(const struct json_value *value)
{
    if (value == NULL || value->kind != JSON_STRING || value->string.length != SHA256_HEX_LENGTH) {
        return false;
    }
    for (size_t i = 0; i < SHA256_HEX_LENGTH; i++) {
        if (!is_lower_hex(value->string.bytes[i])) {
            return false;
        }
    }
    return true;
}

bool promise_is_non_negative(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_INTEGER && value->digits.length == 0 && value->integer >= 0;
}

bool promise_is_non_empty_string(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

struct json_value *promise_base_finding(struct judge_context *context, const char *rule, enum severity severity,
                                        const struct promise_file *file)
{
    struct json_value *finding = judge_finding(context, rule, severity);
    json_put_literal(context->arena, finding, "path", json_string(context->arena, file->shown));
    json_put_literal(context->arena, finding, "target", json_string(context->arena, file->target));
    return finding;
}

struct text promise_approval_scope(struct arena *arena, const struct promise_file *file, struct text name)
{
    struct buffer scope;
    buffer_start(&scope, arena);
    buffer_add_text(&scope, file->path);
    buffer_add_byte(&scope, ':');
    buffer_add_text(&scope, name);
    buffer_add_byte(&scope, ':');
    buffer_add_text(&scope, file->old_text_sha256);
    buffer_add_byte(&scope, ':');
    buffer_add_signed(&scope, file->old_unwind);
    buffer_add_byte(&scope, ':');
    buffer_add_text(&scope, file->new_text_sha256);
    buffer_add_byte(&scope, ':');
    buffer_add_signed(&scope, file->new_unwind);
    return buffer_text(&scope);
}

void promise_put_scope(struct judge_context *context, struct json_value *finding, const struct promise_file *file,
                       struct text name)
{
    struct text scope = promise_approval_scope(context->arena, file, name);
    json_put_literal(context->arena, finding, "scope", json_string(context->arena, scope));
}

static void record_used_approval(struct judge_context *context, struct promise_approval_state *state,
                                 const struct approval *approval)
{
    if (state->used.count == state->capacity) {
        struct approval_stems grown;
        state->capacity = state->capacity == 0 ? 16 : state->capacity * 2;
        approvals_stems_start(context->arena, &grown, state->capacity);
        for (size_t i = 0; i < state->used.count; i++) {
            grown.items[i] = state->used.items[i];
        }
        grown.count = state->used.count;
        state->used = grown;
    }
    (void)approvals_use(context, &state->used, approval);
}

enum severity promise_severity_for(struct judge_context *context, const struct promise_file *file, struct text name)
{
    if (file->approvals == NULL || file->approvals->set == NULL) {
        return SEVERITY_ERROR;
    }
    struct text scope = promise_approval_scope(context->arena, file, name);
    const struct approval *approval = approvals_covering(file->approvals->set, "promise-weaker", scope);
    if (approval == NULL) {
        return SEVERITY_ERROR;
    }
    record_used_approval(context, file->approvals, approval);
    return SEVERITY_INFO;
}

void promise_not_compared(struct judge_context *context, const struct promise_file *file, const char *reason,
                          struct text function)
{
    struct json_value *finding = promise_base_finding(context, "promise-not-compared", SEVERITY_ERROR, file);
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, reason));
    if (function.length > 0) {
        json_put_literal(context->arena, finding, "function", json_string(context->arena, function));
    }
}

void promise_emit_undecided(struct judge_context *context, const struct promise_file *file, struct text name,
                            const struct json_value *entry)
{
    enum severity severity = promise_severity_for(context, file, name);
    struct json_value *finding = promise_base_finding(context, "promise-undecided", severity, file);
    const struct json_value *reason = json_get_literal(entry, "reason");
    struct json_value *property = json_get_literal(entry, "property");
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    promise_put_scope(context, finding, file, name);
    if (reason != NULL && reason->kind == JSON_STRING && reason->string.length > 0) {
        json_put_literal(context->arena, finding, "reason", json_string(context->arena, reason->string));
    } else {
        json_put_literal(context->arena, finding, "reason", json_literal(context->arena, "unknown"));
    }
    if (property != NULL) {
        json_put_literal(context->arena, finding, "property", property);
    }
}

void promise_emit_function_info(struct judge_context *context, const struct promise_file *file, const char *rule,
                                struct text name)
{
    struct json_value *finding = promise_base_finding(context, rule, SEVERITY_INFO, file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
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
        if (text_starts_with(member->key, text_of(prefix)) && carries_value(member->value)) {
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

static void judge_added(struct judge_context *context, const struct promise_file *file, const struct json_value *entry)
{
    struct text_set added;
    if (!read_text_set(context->arena, json_get_literal(entry, "new_promises"), &added)) {
        promise_not_compared(context, file, "missing-promise-list", text_of(""));
        return;
    }
    for (size_t i = 0; i < added.count; i++) {
        promise_emit_function_info(context, file, "promise-new", added.items[i]);
    }
}

static bool load_changed_bounds(struct judge_context *context, const struct json_value *entry,
                                struct promise_file *file)
{
    const struct json_value *old_unwind = json_get_literal(entry, "old_unwind");
    const struct json_value *new_unwind = json_get_literal(entry, "new_unwind");
    if (!promise_is_non_negative(old_unwind) || !promise_is_non_negative(new_unwind)) {
        return judge_internal_error(context, text_of("promises manifest: changed file needs non-negative integer unwind bounds"));
    }
    file->old_unwind = old_unwind->integer;
    file->new_unwind = new_unwind->integer;
    return true;
}

static bool load_changed_hashes(struct judge_context *context, const struct json_value *entry,
                                struct promise_file *file)
{
    const struct json_value *old_sha = json_get_literal(entry, "old_sha256");
    const struct json_value *new_sha = json_get_literal(entry, "new_sha256");
    const struct json_value *old_text = json_get_literal(entry, "old_text_sha256");
    const struct json_value *new_text = json_get_literal(entry, "new_text_sha256");
    if (!promise_is_sha256(old_sha) || !promise_is_sha256(new_sha) ||
        !promise_is_sha256(old_text) || !promise_is_sha256(new_text)) {
        promise_not_compared(context, file, "sha256-mismatch", text_of(""));
        return false;
    }
    file->old_sha256 = old_sha->string;
    file->new_sha256 = new_sha->string;
    file->old_text_sha256 = old_text->string;
    file->new_text_sha256 = new_text->string;
    return true;
}

static bool promises_need_compare(const struct promise_file *file)
{
    return !text_equal(file->old_text_sha256, file->new_text_sha256) ||
           file->new_unwind < file->old_unwind;
}

static void load_changed_lists(struct judge_context *context, const struct json_value *entry,
                               struct promise_file *file)
{
    file->has_lists = read_text_set(context->arena, json_get_literal(entry, "old_promises"), &file->old_promises) &&
                      read_text_set(context->arena, json_get_literal(entry, "new_promises"), &file->new_promises);
    if (!file->has_lists) {
        promise_not_compared(context, file, "missing-promise-list", text_of(""));
    }
}

static void judge_changed_result_field(struct judge_context *context, const struct promise_file *file,
                                       const struct json_value *result)
{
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

static bool judge_changed(struct judge_context *context, struct promise_file *file, const struct json_value *entry)
{
    if (!load_changed_bounds(context, entry, file)) {
        return false;
    }
    if (!load_changed_hashes(context, entry, file)) {
        return true;
    }
    if (!promises_need_compare(file)) {
        const struct json_value *result = json_get_literal(entry, "result");
        if (result != NULL && result->kind == JSON_OBJECT) {
            promise_judge_same_text_result(context, file, result);
        }
        return true;
    }
    load_changed_lists(context, entry, file);
    judge_changed_result_field(context, file, json_get_literal(entry, "result"));
    return true;
}

static bool load_file_common(struct judge_context *context, const struct json_value *entry, struct promise_file *file,
                             struct text *status)
{
    if (entry->kind != JSON_OBJECT) {
        return judge_internal_error(context, text_of("promises manifest: each file entry must be an object"));
    }
    const struct json_value *path = json_get_literal(entry, "path");
    const struct json_value *target = json_get_literal(entry, "target");
    const struct json_value *state = json_get_literal(entry, "status");
    if (!promise_is_non_empty_string(path) || !promise_is_non_empty_string(target) || !promise_is_non_empty_string(state)) {
        return judge_internal_error(context, text_of("promises manifest: file entry needs non-empty path, target and status"));
    }
    *file = (struct promise_file){.path = path->string,
                                  .shown = repo_path_display(context->arena, path->string),
                                  .target = target->string};
    *status = state->string;
    return true;
}

static bool judge_present_file(struct promise_run *run, struct promise_file *file,
                               const struct json_value *entry, struct text status)
{
    if (text_is(status, "changed")) {
        run->changed_count++;
        return judge_changed(run->context, file, entry);
    }
    if (text_is(status, "unchanged")) {
        return judge_changed(run->context, file, entry);
    }
    return judge_internal_error(run->context,
                                text_of("promises manifest: status must be changed, added, removed or unchanged"));
}

static bool judge_removed_entry(struct promise_run *run, const struct json_value *entry)
{
    if (!reject_absent_side(run->context, entry, "new_", "promises manifest: removed file must not carry new_* fields")) {
        return false;
    }
    run->removed_count++;
    return true;
}

static bool judge_added_entry(struct promise_run *run, struct promise_file *file, const struct json_value *entry)
{
    if (!reject_absent_side(run->context, entry, "old_", "promises manifest: added file must not carry old_* fields")) {
        return false;
    }
    run->added_count++;
    judge_added(run->context, file, entry);
    return true;
}

static bool judge_file(struct promise_run *run, const struct json_value *entry)
{
    struct promise_file file;
    struct text status;
    if (!load_file_common(run->context, entry, &file, &status)) {
        return false;
    }
    file.approvals = run->approvals;
    if (text_is(status, "removed")) {
        return judge_removed_entry(run, entry);
    }
    if (text_is(status, "added")) {
        return judge_added_entry(run, &file, entry);
    }
    return judge_present_file(run, &file, entry, status);
}

static bool put_metadata(const struct promise_run *run)
{
    struct arena *arena = run->context->arena;
    struct json_value *metadata = run->context->result->metadata;
    json_put_literal(arena, metadata, "changed", json_integer(arena, (long long)run->changed_count));
    json_put_literal(arena, metadata, "added", json_integer(arena, (long long)run->added_count));
    json_put_literal(arena, metadata, "removed", json_integer(arena, (long long)run->removed_count));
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
    struct promise_run run = {.context = context, .approvals = approvals != NULL ? &state : NULL};
    for (size_t i = 0; i < files->count; i++) {
        if (!judge_file(&run, files->items[i])) {
            return false;
        }
    }
    return put_metadata(&run);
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
