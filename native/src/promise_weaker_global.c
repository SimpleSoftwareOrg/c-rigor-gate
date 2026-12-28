#include "promise_weaker.h"

#include "buffer.h"

struct occurrence {
    struct text name;
    size_t file_index;
};

struct occurrences {
    struct occurrence *items;
    size_t count;
};

static void add_occurrences(struct occurrences *list, const struct promise_file *file, size_t file_index)
{
    for (size_t i = 0; i < file->new_promises.count; i++) {
        list->items[list->count].name = file->new_promises.items[i];
        list->items[list->count].file_index = file_index;
        list->count++;
    }
}

static size_t old_occurrence_total(const struct promise_file *files, size_t count)
{
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        if (files[i].status != PROMISE_ADDED && files[i].old_lists_ok) {
            total += files[i].old_promises.count;
        }
    }
    return total;
}

static size_t new_occurrence_total(const struct promise_file *files, size_t count)
{
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        if (files[i].status != PROMISE_REMOVED && files[i].new_lists_ok) {
            total += files[i].new_promises.count;
        }
    }
    return total;
}

static void collect_old(struct occurrences *list, const struct promise_file *files, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (files[i].status == PROMISE_ADDED || !files[i].old_lists_ok) {
            continue;
        }
        for (size_t j = 0; j < files[i].old_promises.count; j++) {
            list->items[list->count].name = files[i].old_promises.items[j];
            list->items[list->count].file_index = i;
            list->count++;
        }
    }
}

static void collect_new(struct occurrences *list, const struct promise_file *files, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (files[i].status == PROMISE_REMOVED || !files[i].new_lists_ok) {
            continue;
        }
        add_occurrences(list, &files[i], i);
    }
}

static size_t occurrence_count(const struct occurrences *list, struct text name)
{
    size_t total = 0;
    for (size_t i = 0; i < list->count; i++) {
        if (text_equal(list->items[i].name, name)) {
            total++;
        }
    }
    return total;
}

static const struct occurrence *occurrence_first(const struct occurrences *list, struct text name)
{
    for (size_t i = 0; i < list->count; i++) {
        if (text_equal(list->items[i].name, name)) {
            return &list->items[i];
        }
    }
    return NULL;
}

static void emit_duplicates(struct judge_context *context, struct promise_file *files,
                            const struct occurrences *list)
{
    for (size_t i = 0; i < list->count; i++) {
        const struct occurrence *item = &list->items[i];
        if (occurrence_count(list, item->name) > 1) {
            promise_not_compared(context, &files[item->file_index], "duplicate-promise", item->name);
        }
    }
}

static void emit_dropped(struct judge_context *context, struct promise_file *file, struct text name)
{
    if (!file->old_sha_ok) {
        return;
    }
    struct buffer scope;
    buffer_start(&scope, context->arena);
    buffer_add_text(&scope, file->path);
    buffer_add_byte(&scope, ':');
    buffer_add_text(&scope, name);
    buffer_add_byte(&scope, ':');
    buffer_add_text(&scope, file->old_text_sha256);
    buffer_add_string(&scope, ":dropped");
    struct text text = buffer_text(&scope);
    enum severity severity = promise_severity_scope(context, file, text);
    struct json_value *finding = promise_base_finding(context, "promise-dropped", severity, file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    json_put_literal(context->arena, finding, "scope", json_string(context->arena, text));
}

static bool old_path_matches(struct promise_file *old_file, struct promise_file *new_file)
{
    return text_equal(old_file->path, new_file->path);
}

static void emit_move_kept(struct judge_context *context, const struct promise_file *new_file, struct text name)
{
    bool lost_proof = new_file->old_proved && !new_file->new_proved;
    if (!promise_needs_compare(new_file) && !lost_proof) {
        promise_emit_function_info(context, new_file, "promise-kept", name);
    }
}

static bool move_source_ok(struct judge_context *context, const struct promise_file *old_file,
                           const struct promise_file *new_file, struct text name)
{
    if (!new_file->has_old_path) {
        promise_not_compared(context, new_file, "missing-old-path", name);
        return false;
    }
    if (!new_file->old_path_matched) {
        promise_not_compared(context, new_file, "other-file", name);
        return false;
    }
    if (!text_equal(new_file->old_path, old_file->path)) {
        promise_not_compared(context, new_file, "other-old-file", name);
        return false;
    }
    return true;
}

static void handle_move(struct judge_context *context, struct promise_file *files,
                        const struct occurrence *old_item, const struct occurrence *new_item)
{
    struct promise_file *old_file = &files[old_item->file_index];
    struct promise_file *new_file = &files[new_item->file_index];
    if (old_path_matches(old_file, new_file) || !move_source_ok(context, old_file, new_file, old_item->name)) {
        return;
    }
    emit_move_kept(context, new_file, old_item->name);
}

static void judge_old_occurrences(struct judge_context *context, struct promise_file *files,
                                  const struct occurrences *old_list, const struct occurrences *new_list)
{
    for (size_t i = 0; i < old_list->count; i++) {
        const struct occurrence *old_item = &old_list->items[i];
        struct text name = old_item->name;
        if (occurrence_count(old_list, name) > 1) {
            continue;
        }
        size_t new_count = occurrence_count(new_list, name);
        if (new_count == 0) {
            emit_dropped(context, &files[old_item->file_index], name);
        } else if (new_count == 1) {
            handle_move(context, files, old_item, occurrence_first(new_list, name));
        }
    }
}

static bool added_names_emit(struct promise_file *new_file)
{
    return new_file->status == PROMISE_ADDED && !(new_file->has_old_path && !new_file->old_path_matched);
}

static void judge_new_occurrences(struct judge_context *context, struct promise_file *files,
                                  const struct occurrences *old_list, const struct occurrences *new_list)
{
    for (size_t i = 0; i < new_list->count; i++) {
        struct text name = new_list->items[i].name;
        if (occurrence_count(old_list, name) > 0 || occurrence_count(new_list, name) > 1) {
            continue;
        }
        struct promise_file *file = &files[new_list->items[i].file_index];
        if (added_names_emit(file)) {
            promise_emit_function_info(context, file, "promise-new", name);
        }
    }
}

static bool disposition_rule(struct text rule)
{
    return text_is(rule, "promise-kept") || text_is(rule, "promise-weakened") ||
           text_is(rule, "promise-undecided") || text_is(rule, "promise-not-compared") ||
           text_is(rule, "promise-dropped");
}

static bool finding_field_is(const struct json_value *finding, const char *key, struct text value)
{
    const struct json_value *field = json_get_literal(finding, key);
    return field != NULL && field->kind == JSON_STRING && text_equal(field->string, value);
}

static bool finding_covers_file(const struct json_value *finding, const struct promise_file *files, size_t count,
                                size_t old_index)
{
    const struct json_value *path = json_get_literal(finding, "path");
    if (path == NULL || path->kind != JSON_STRING) {
        return false;
    }
    const struct promise_file *old_file = &files[old_index];
    if (text_equal(path->string, old_file->shown)) {
        return true;
    }
    for (size_t i = 0; i < count; i++) {
        if (files[i].status == PROMISE_ADDED && files[i].has_old_path &&
            text_equal(files[i].old_path, old_file->path) && text_equal(path->string, files[i].shown)) {
            return true;
        }
    }
    return false;
}

static bool finding_disposes(struct judge_context *context, const struct promise_file *files, size_t count,
                             const struct occurrence *item)
{
    const struct json_value *findings = context->result->findings;
    for (size_t i = 0; i < findings->count; i++) {
        const struct json_value *finding = findings->items[i];
        const struct json_value *rule = json_get_literal(finding, "rule");
        if (rule == NULL || rule->kind != JSON_STRING || !disposition_rule(rule->string)) {
            continue;
        }
        if (finding_field_is(finding, "function", item->name)) {
            return true;
        }
        if (text_is(rule->string, "promise-not-compared") && json_get_literal(finding, "function") == NULL &&
            finding_covers_file(finding, files, count, item->file_index)) {
            return true;
        }
    }
    return false;
}

static bool file_settled(const struct promise_file *file)
{
    if (file->status != PROMISE_CHANGED && file->status != PROMISE_UNCHANGED) {
        return false;
    }
    bool lost_proof = file->old_proved && !file->new_proved;
    return !promise_needs_compare(file) && !lost_proof;
}

static void judge_unjudged(struct judge_context *context, struct promise_file *files, size_t count,
                           const struct occurrences *old_list)
{
    for (size_t i = 0; i < old_list->count; i++) {
        const struct occurrence *item = &old_list->items[i];
        struct promise_file *file = &files[item->file_index];
        if (file_settled(file) || finding_disposes(context, files, count, item)) {
            continue;
        }
        promise_not_compared(context, file, "not-judged", item->name);
    }
}

bool promise_judge_global(struct judge_context *context, struct promise_file *files, size_t count)
{
    size_t old_total = old_occurrence_total(files, count);
    size_t new_total = new_occurrence_total(files, count);
    struct occurrences old_list = {arena_allocate(context->arena, (old_total + 1) * sizeof *old_list.items), 0};
    struct occurrences new_list = {arena_allocate(context->arena, (new_total + 1) * sizeof *new_list.items), 0};
    collect_old(&old_list, files, count);
    collect_new(&new_list, files, count);
    emit_duplicates(context, files, &old_list);
    emit_duplicates(context, files, &new_list);
    judge_old_occurrences(context, files, &old_list, &new_list);
    judge_new_occurrences(context, files, &old_list, &new_list);
    judge_unjudged(context, files, count, &old_list);
    return true;
}
