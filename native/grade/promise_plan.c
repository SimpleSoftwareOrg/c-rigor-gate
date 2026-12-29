#include "promise_plan.h"

#include "promise_plan_internal.h"
#include "promise_sources.h"

#include "buffer.h"
#include "clex.h"
#include "file_io.h"
#include "grade.h"
#include "json_write.h"
#include "promise_base.h"
#include "promise_buck.h"
#include "promise_path.h"
#include "promises_extract.h"
#include "repo_path.h"
#include "sha256.h"
#include "text_set.h"

#include <stdlib.h>
#include <string.h>

static bool plan_refuse(const struct grading *grading, const char *what, struct text detail)
{
    struct buffer message;
    buffer_start(&message, grading->arena);
    buffer_add_string(&message, what);
    buffer_add_text(&message, detail);
    return failure_raise(grading->failure, "InternalError", buffer_text(&message));
}

static bool read_optional_blob(const struct grading *grading, const struct json_value *item, const char *key,
                               struct maybe_blob *out)
{
    const struct json_value *value = json_get_literal(item, key);
    *out = (struct maybe_blob){{NULL, 0}, false};
    if (value == NULL || value->kind == JSON_NULL) {
        return true;
    }
    if (value->kind != JSON_STRING || value->string.length == 0) {
        return plan_refuse(grading, "assemble promises has a bad ", text_of(key));
    }
    *out = (struct maybe_blob){value->string, true};
    return true;
}

static bool read_source_entry(const struct plan_build *build, const struct json_value *item, struct plan_source *source)
{
    const struct json_value *path = item->kind == JSON_OBJECT ? json_get_literal(item, "path") : NULL;
    if (path == NULL || path->kind != JSON_STRING || path->string.length == 0) {
        return plan_refuse(build->grading, "assemble promises has a bad path", text_of(""));
    }
    memset(source, 0, sizeof *source);
    source->path = path->string;
    return read_optional_blob(build->grading, item, "base_blob", &source->base) &&
           read_optional_blob(build->grading, item, "blob", &source->head);
}

static bool load_sources(struct plan_build *build, const struct json_value *promises)
{
    if (promises == NULL || promises->kind != JSON_ARRAY) {
        return plan_refuse(build->grading, "assemble has no promise list", text_of(""));
    }
    build->source_count = promises->count;
    build->sources = arena_allocate(build->grading->arena, (promises->count + 1) * sizeof *build->sources);
    for (size_t index = 0; index < promises->count; index++) {
        if (!read_source_entry(build, promises->items[index], &build->sources[index])) {
            return false;
        }
    }
    return true;
}

static void add_blob(const struct plan_source *source, struct text *list, size_t *count)
{
    if (source->base.present) {
        list[(*count)++] = source->base.value;
    }
    if (source->head.present) {
        list[(*count)++] = source->head.value;
    }
}

static bool load_blob_texts(const struct plan_build *build, struct text_set *names, struct text *contents)
{
    struct text *blobs = arena_allocate(build->grading->arena, (build->source_count * 2 + 1) * sizeof *blobs);
    size_t count = 0;
    for (size_t index = 0; index < build->source_count; index++) {
        add_blob(&build->sources[index], blobs, &count);
    }
    (void)text_set_build(build->grading->arena, blobs, count, names);
    return names->count == 0 || git_read_blobs(build->git, names->items, names->count, contents);
}

static void assign_texts(struct plan_build *build, const struct text_set *names, const struct text *contents)
{
    for (size_t index = 0; index < build->source_count; index++) {
        struct plan_source *source = &build->sources[index];
        if (source->base.present) {
            source->base_text = contents[text_set_position(names, source->base.value)];
        }
        if (source->head.present) {
            source->head_text = contents[text_set_position(names, source->head.value)];
        }
    }
}

static void extract_side(struct plan_build *build, const struct clex_nfa *lexer, struct plan_source *source,
                         bool head)
{
    struct maybe_blob blob = head ? source->head : source->base;
    struct text bytes = head ? source->head_text : source->base_text;
    struct text_set *names = head ? &source->new_names : &source->old_names;
    struct promise_file_data data;
    *names = (struct text_set){NULL, 0};
    if (!blob.present || !text_ends_with(source->path, text_of(".c")) || bytes.length == 0) {
        return;
    }
    memset(&data, 0, sizeof data);
    data.path = source->path;
    data.is_source = true;
    promises_extract_file(build->grading->arena, lexer, bytes, &data);
    *names = data.names;
}

static bool load_names(struct plan_build *build)
{
    struct text_set names;
    struct text *contents = arena_allocate(build->grading->arena, (build->source_count * 2 + 1) * sizeof *contents);
    if (!load_blob_texts(build, &names, contents)) {
        return false;
    }
    assign_texts(build, &names, contents);
    struct arena *arena = build->grading->arena;
    struct clex_nfa *lexer = arena_allocate(arena, sizeof *lexer);
    clex_build(arena, lexer);
    for (size_t index = 0; index < build->source_count; index++) {
        struct plan_source *source = &build->sources[index];
        extract_side(build, lexer, source, false);
        extract_side(build, lexer, source, true);
    }
    return true;
}

static bool target_exists(const struct promise_targets *targets, struct text path)
{
    for (size_t index = 0; index < targets->count; index++) {
        if (text_equal(targets->items[index].path, path)) {
            return true;
        }
    }
    return false;
}

static bool add_target(struct promise_targets *targets, struct promise_target value)
{
    if (target_exists(targets, value.path)) {
        return false;
    }
    targets->items[targets->count++] = value;
    return true;
}

static bool target_text(const struct grading *grading, const struct json_value *item, const char *key, struct text *out)
{
    const struct json_value *value = item->kind == JSON_OBJECT ? json_get_literal(item, key) : NULL;
    if (value == NULL || value->kind != JSON_STRING || value->string.length == 0) {
        return plan_refuse(grading, "first answer has a bad promise target", text_of(""));
    }
    *out = value->string;
    return true;
}

static bool target_bound(const struct grading *grading, const struct json_value *item, struct promise_target *target)
{
    const struct json_value *unwind = item->kind == JSON_OBJECT ? json_get_literal(item, "unwind") : NULL;
    bool good = unwind != NULL && unwind->kind == JSON_INTEGER && unwind->digits.length == 0 && unwind->integer > 0;
    if (!good) {
        return plan_refuse(grading, "first answer has a bad promise bound: ", target->path);
    }
    target->unwind = unwind->integer;
    return true;
}

static bool read_head_target(const struct plan_build *build, const struct json_value *item, struct promise_target *target)
{
    const struct json_value *prove = item->kind == JSON_OBJECT ? json_get_literal(item, "prove") : NULL;
    struct text path = {NULL, 0};
    struct text label = {NULL, 0};
    if (!target_text(build->grading, item, "path", &path) || !target_text(build->grading, item, "target", &label)) {
        return false;
    }
    if (repo_path_unsafe_reason(path) != NULL) {
        return plan_refuse(build->grading, "first answer has a bad promise path: ", path);
    }
    if (prove == NULL || (prove->kind != JSON_TRUE && prove->kind != JSON_FALSE)) {
        return plan_refuse(build->grading, "first answer has a bad promise prove flag", text_of(""));
    }
    *target = (struct promise_target){path, label, prove->kind == JSON_TRUE, 0, NULL, 0};
    return (!target->prove || target_bound(build->grading, item, target)) &&
           promise_target_sources(build->grading, &build->head_entries, item, target);
}

static bool load_head_targets(struct plan_build *build)
{
    const struct json_value *document = build->grade->answers[STAGE_FIRST].document;
    const struct json_value *promises = document == NULL ? NULL : json_get_literal(document, "promises");
    build->head_targets = (struct promise_targets){NULL, 0};
    if (promises == NULL || promises->kind == JSON_NULL) {
        return true;
    }
    if (promises->kind != JSON_ARRAY) {
        return plan_refuse(build->grading, "first answer has no promise target list", text_of(""));
    }
    build->head_targets.items = arena_allocate(build->grading->arena, (promises->count + 1) * sizeof *build->head_targets.items);
    for (size_t index = 0; index < promises->count; index++) {
        struct promise_target target = {.path = {NULL, 0}, .unwind = 0};
        if (!read_head_target(build, promises->items[index], &target)) {
            return false;
        }
        if (!add_target(&build->head_targets, target)) {
            return plan_refuse(build->grading, "two head targets promise ", target.path);
        }
    }
    return true;
}

static struct plan_source *find_source(struct plan_build *build, struct text path)
{
    for (size_t index = 0; index < build->source_count; index++) {
        if (text_equal(build->sources[index].path, path)) {
            return &build->sources[index];
        }
    }
    return NULL;
}

static struct promise_target *find_target(struct promise_targets *targets, struct text path)
{
    for (size_t index = 0; index < targets->count; index++) {
        if (text_equal(targets->items[index].path, path)) {
            return &targets->items[index];
        }
    }
    return NULL;
}

static bool old_side_allowed(const struct plan_build *build, const struct plan_row *row)
{
    if (row->has_base && row->old_names.count > 0 && !row->has_old_target) {
        return plan_refuse(build->grading, "old promise file has no promise target; keep its c_promise target: ", row->path);
    }
    return !(!row->has_base && row->has_old_target) ||
           plan_refuse(build->grading, "old promise target source is not in the tree: ", row->path);
}

static bool new_side_allowed(const struct plan_build *build, const struct plan_row *row)
{
    if (row->has_head && row->new_names.count > 0 && !row->has_new_target) {
        return plan_refuse(build->grading,
                           "head promise file has no promise target; add a c_promise target for it: ", row->path);
    }
    return !(!row->has_head && row->has_new_target) ||
           plan_refuse(build->grading, "head promise target source is not in the tree: ", row->path);
}

static bool source_allowed(const struct plan_build *build, const struct plan_row *row)
{
    if (!old_side_allowed(build, row) || !new_side_allowed(build, row)) {
        return false;
    }
    return row->has_base || row->has_head || plan_refuse(build->grading, "empty promise target source: ", row->path);
}

static void fill_row(struct plan_build *build, struct plan_row *row, const struct plan_source *source)
{
    memset(row, 0, sizeof *row);
    row->path = source->path;
    row->has_base = source->base.present;
    row->has_head = source->head.present;
    row->base_blob = source->base.value;
    row->head_blob = source->head.value;
    row->old_names = source->old_names;
    row->new_names = source->new_names;
    struct promise_target *old_target = find_target(&build->old_targets, source->path);
    struct promise_target *new_target = find_target(&build->head_targets, source->path);
    row->has_old_target = old_target != NULL;
    row->has_new_target = new_target != NULL;
    if (old_target != NULL) {
        row->old_target = *old_target;
    }
    if (new_target != NULL) {
        row->new_target = *new_target;
    }
    row->status = !source->base.present ? PLAN_ADDED : !source->head.present ? PLAN_REMOVED :
                  text_equal(source->base.value, source->head.value) ? PLAN_UNCHANGED : PLAN_CHANGED;
}

static struct text_set target_paths(const struct plan_build *build)
{
    size_t capacity = build->old_targets.count + build->head_targets.count + 1;
    struct text *paths = arena_allocate(build->grading->arena, capacity * sizeof *paths);
    size_t count = 0;
    for (size_t index = 0; index < build->old_targets.count; index++) {
        paths[count++] = build->old_targets.items[index].path;
    }
    for (size_t index = 0; index < build->head_targets.count; index++) {
        paths[count++] = build->head_targets.items[index].path;
    }
    struct text_set unique;
    (void)text_set_build(build->grading->arena, paths, count, &unique);
    return unique;
}

static bool build_rows(struct plan_build *build)
{
    struct text_set unique = target_paths(build);
    build->row_count = unique.count;
    build->rows = arena_allocate(build->grading->arena, (unique.count + 1) * sizeof *build->rows);
    for (size_t index = 0; index < unique.count; index++) {
        struct plan_row *row = &build->rows[index];
        struct plan_source *source = find_source(build, unique.items[index]);
        if (source == NULL) {
            return plan_refuse(build->grading, "promise target source is missing: ", unique.items[index]);
        }
        fill_row(build, row, source);
        if (!source_allowed(build, row)) {
            return false;
        }
    }
    return true;
}

static bool shares_promise(const struct plan_row *left, const struct plan_row *right)
{
    for (size_t index = 0; index < left->old_names.count; index++) {
        if (text_set_has(&right->new_names, left->old_names.items[index])) {
            return true;
        }
    }
    return false;
}

static struct plan_row *one_removed_match(struct plan_build *build, const struct plan_row *added, size_t *matches)
{
    struct plan_row *found = NULL;
    *matches = 0;
    for (size_t index = 0; index < build->row_count; index++) {
        struct plan_row *old_row = &build->rows[index];
        if (old_row->status == PLAN_REMOVED && shares_promise(old_row, added)) {
            found = old_row;
            (*matches)++;
        }
    }
    return found;
}

static void pair_moved(struct plan_build *build)
{
    for (size_t index = 0; index < build->row_count; index++) {
        struct plan_row *added = &build->rows[index];
        size_t matches = 0;
        if (added->status != PLAN_ADDED) {
            continue;
        }
        struct plan_row *old_row = one_removed_match(build, added, &matches);
        if (matches != 1) {
            continue;
        }
        added->has_old_path = true;
        added->old_path = old_row->path;
        added->old_names = old_row->old_names;
        added->old_target = old_row->old_target;
        added->has_old_target = old_row->has_old_target;
    }
}

static bool check_promise_targets(struct plan_build *build)
{
    for (size_t index = 0; index < build->source_count; index++) {
        const struct plan_source *source = &build->sources[index];
        bool named = source->old_names.count > 0 || source->new_names.count > 0;
        if (!named || !text_ends_with(source->path, text_of(".c"))) {
            continue;
        }
        bool targeted = target_exists(&build->old_targets, source->path) || target_exists(&build->head_targets, source->path);
        if (!targeted) {
            return plan_refuse(build->grading, "a promise file has no promise target; add a c_promise target for it: ", source->path);
        }
    }
    return true;
}

static bool validate_old_targets(const struct plan_build *build)
{
    for (size_t index = 0; index < build->old_targets.count; index++) {
        for (size_t other = index + 1; other < build->old_targets.count; other++) {
            if (text_equal(build->old_targets.items[index].path, build->old_targets.items[other].path)) {
                return plan_refuse(build->grading, "two old targets promise ", build->old_targets.items[index].path);
            }
        }
    }
    return true;
}

static const struct json_value *assemble_promises(const struct grade *grade)
{
    const struct json_value *metadata = grade->early[EARLY_ASSEMBLE].metadata;
    return metadata == NULL ? NULL : json_get_literal(metadata, "promises");
}

static bool load_base_tree(struct plan_build *build, const struct json_value *promises, struct text *merge_base)
{
    return git_merge_base(build->git, build->grading->base, build->grading->head, merge_base) &&
           git_list_tree(build->git, *merge_base, &build->base_entries) &&
           git_list_tree(build->git, build->grading->head, &build->head_entries) &&
           load_sources(build, promises) && load_names(build) && load_head_targets(build);
}

static bool build_plan_rows(struct plan_build *build, struct text merge_base)
{
    struct promise_base_scan scan = {build->grading, build->git, merge_base, &build->base_entries, &build->old_targets};
    return promise_targets_read_base(&scan) && validate_old_targets(build) && build_rows(build) && check_promise_targets(build);
}

bool promise_plan_build(struct grade *grade, struct promise_plan_result *result)
{
    struct arena *arena = grade->grading->arena;
    struct plan_build *build = arena_allocate(arena, sizeof *build);
    struct git git = {arena, grade->grading->failure, grading_path(grade->grading, "src")};
    struct text merge_base;
    memset(build, 0, sizeof *build);
    build->grade = grade;
    build->grading = grade->grading;
    build->git = &git;
    if (!load_base_tree(build, assemble_promises(grade), &merge_base) || !build_plan_rows(build, merge_base)) {
        return false;
    }
    pair_moved(build);
    return promise_plan_write(build, result) &&
           (!result->has_files || promise_base_archive(build->grading, build->git, &build->base_entries));
}
