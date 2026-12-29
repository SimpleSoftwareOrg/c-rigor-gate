#include "promise_sources.h"

#include "buffer.h"
#include "repo_path.h"

#include <stdlib.h>

static bool refuse_source(const struct grading *grading, const char *what, struct text target, struct text source)
{
    struct buffer message;
    buffer_start(&message, grading->arena);
    buffer_add_string(&message, "first answer promise target ");
    buffer_add_text(&message, target);
    buffer_add_string(&message, what);
    buffer_add_text(&message, source);
    return failure_raise(grading->failure, "InternalError", buffer_text(&message));
}

static bool head_source(const struct git_entries *head, struct text path)
{
    for (size_t index = 0; index < head->count; index++) {
        if (!text_equal(head->items[index].path, path)) {
            continue;
        }
        return text_is(head->items[index].kind, "blob") &&
               (text_is(head->items[index].mode, "100644") || text_is(head->items[index].mode, "100755"));
    }
    return false;
}

static bool duplicate_source(const struct promise_target *target, struct text path)
{
    for (size_t index = 0; index < target->source_count; index++) {
        if (text_equal(target->sources[index], path)) {
            return true;
        }
    }
    return false;
}

static bool add_source(const struct grading *grading, const struct git_entries *head,
                       const struct json_value *item, struct promise_target *target)
{
    if (item->kind != JSON_STRING || item->string.length == 0) {
        return refuse_source(grading, " has a bad source path: ", target->target, text_of(""));
    }
    struct text path = item->string;
    if (repo_path_unsafe_reason(path) != NULL) {
        return refuse_source(grading, " has a bad source path: ", target->target, path);
    }
    if (!head_source(head, path)) {
        return refuse_source(grading, " has a source not in the head tree: ", target->target, path);
    }
    if (duplicate_source(target, path)) {
        return refuse_source(grading, " has a duplicate source: ", target->target, path);
    }
    target->sources[target->source_count++] = path;
    return true;
}

static int compare_sources(const void *left, const void *right)
{
    const struct text *first = left;
    const struct text *second = right;
    return text_compare(*first, *second);
}

bool promise_target_sources(const struct grading *grading, const struct git_entries *head,
                            const struct json_value *item, struct promise_target *target)
{
    const struct json_value *sources = item->kind == JSON_OBJECT ? json_get_literal(item, "sources") : NULL;
    target->sources = NULL;
    target->source_count = 0;
    if (sources == NULL || sources->kind == JSON_NULL) {
        return true;
    }
    if (sources->kind != JSON_ARRAY) {
        return refuse_source(grading, " has a bad source list: ", target->target, text_of(""));
    }
    target->sources = arena_allocate(grading->arena, (sources->count + 1) * sizeof *target->sources);
    for (size_t index = 0; index < sources->count; index++) {
        if (!add_source(grading, head, sources->items[index], target)) {
            return false;
        }
    }
    if (target->source_count > 1) {
        qsort(target->sources, target->source_count, sizeof *target->sources, compare_sources);
    }
    return true;
}
