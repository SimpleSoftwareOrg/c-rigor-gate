#include "promise_files.h"

#include "promise_path.h"

#include <stdlib.h>

struct promise_piece {
    struct text path;
    const struct git_entry *entry;
    bool is_head;
};

struct promise_pair {
    struct text path;
    const struct git_entry *base;
    const struct git_entry *head;
};

struct promise_recorder {
    const struct grading *grading;
    struct gate_result *notes;
    struct json_value *promises;
    const struct text *head_paths;
    size_t head_count;
};

static int compare_promise_pieces(const void *left, const void *right)
{
    const struct promise_piece *first = left;
    const struct promise_piece *second = right;
    int order = text_compare(first->path, second->path);
    return order != 0 ? order : (int)first->is_head - (int)second->is_head;
}

static void add_promise_pieces(const struct git_entries *entries, bool is_head,
                               struct promise_piece *pieces, size_t *count)
{
    for (size_t i = 0; i < entries->count; i++) {
        struct text prefix;
        if (promise_path(entries->items[i].path, &prefix)) {
            pieces[*count] = (struct promise_piece){entries->items[i].path, &entries->items[i], is_head};
            (*count)++;
        }
    }
}

static bool same_promise(const struct promise_pair *pair)
{
    return pair->base != NULL && pair->head != NULL && text_equal(pair->base->mode, pair->head->mode) &&
           text_equal(pair->base->blob, pair->head->blob);
}

static bool removed_with_package(const struct promise_pair *pair, const struct promise_recorder *recorder)
{
    if (pair->base == NULL || pair->head != NULL) {
        return false;
    }
    struct text prefix;
    return promise_path(pair->path, &prefix) &&
           promise_package_removed(prefix, recorder->head_paths, recorder->head_count);
}

static void put_blob(struct arena *arena, struct json_value *object, const char *key,
                     const struct git_entry *entry)
{
    json_put_literal(arena, object, key, entry == NULL ? json_new(arena, JSON_NULL) : json_string(arena, entry->blob));
}

static struct json_value *promise_value(struct arena *arena, const struct promise_pair *pair)
{
    struct json_value *entry = json_new(arena, JSON_OBJECT);
    json_put_text(arena, entry, "path", pair->path);
    put_blob(arena, entry, "base_blob", pair->base);
    put_blob(arena, entry, "blob", pair->head);
    return entry;
}

static void add_promise_mismatch(const struct promise_recorder *recorder, const struct promise_pair *pair)
{
    struct arena *arena = recorder->grading->arena;
    bool is_author = text_is(recorder->grading->role, "promise-author");
    struct json_value *finding = result_add_finding(arena, recorder->notes, "promise-mismatch",
                                                   is_author ? SEVERITY_INFO : SEVERITY_ERROR);
    json_put_text(arena, finding, "path", pair->path);
    put_blob(arena, finding, "base_blob", pair->base);
    put_blob(arena, finding, "blob", pair->head);
}

static void record_promise(const struct promise_recorder *recorder, const struct promise_pair *pair)
{
    struct arena *arena = recorder->grading->arena;
    json_append(arena, recorder->promises, promise_value(arena, pair));
    if (!same_promise(pair) && !removed_with_package(pair, recorder)) {
        add_promise_mismatch(recorder, pair);
    }
}

static void group_promises(const struct promise_recorder *recorder, const struct promise_piece *pieces, size_t count)
{
    size_t index = 0;
    while (index < count) {
        struct promise_pair pair = {pieces[index].path, NULL, NULL};
        while (index < count && text_equal(pieces[index].path, pair.path)) {
            pair.head = pieces[index].is_head ? pieces[index].entry : pair.head;
            pair.base = pieces[index].is_head ? pair.base : pieces[index].entry;
            index++;
        }
        record_promise(recorder, &pair);
    }
}

static void record_promises(const struct promise_recorder *recorder, const struct git_entries *base,
                            const struct git_entries *head)
{
    struct arena *arena = recorder->grading->arena;
    size_t capacity = base->count + head->count + 1;
    struct promise_piece *pieces = arena_allocate(arena, capacity * sizeof *pieces);
    size_t count = 0;
    add_promise_pieces(base, false, pieces, &count);
    add_promise_pieces(head, true, pieces, &count);
    qsort(pieces, count, sizeof *pieces, compare_promise_pieces);
    group_promises(recorder, pieces, count);
}

static struct text *head_paths_of(struct arena *arena, const struct git_entries *head)
{
    struct text *paths = arena_allocate(arena, (head->count + 1) * sizeof *paths);
    for (size_t i = 0; i < head->count; i++) {
        paths[i] = head->items[i].path;
    }
    return paths;
}

bool promise_files_record(const struct promise_record *record, struct json_value **promises)
{
    const struct grading *grading = record->grading;
    struct arena *arena = grading->arena;
    struct git_entries base;
    struct text merge_base;
    if (!git_merge_base(record->git, grading->base, grading->head, &merge_base) ||
        !git_list_tree(record->git, merge_base, &base)) {
        return false;
    }
    *promises = json_new(arena, JSON_ARRAY);
    struct promise_recorder recorder = {grading, record->notes, *promises,
                                        head_paths_of(arena, record->head), record->head->count};
    record_promises(&recorder, &base, record->head);
    return true;
}

static const struct git_entry *find_entry(const struct git_entries *entries, struct text path)
{
    for (size_t i = 0; i < entries->count; i++) {
        if (text_equal(entries->items[i].path, path)) {
            return &entries->items[i];
        }
    }
    return NULL;
}

bool promise_files_base_source(const struct git *git, struct promise_base_check *check)
{
    struct git_entries base;
    struct git_entries at_head;
    if (!git_list_tree(git, check->merge_base, &base) || !git_list_tree(git, check->head, &at_head)) {
        return false;
    }
    struct promise_pair pair = {check->path, find_entry(&base, check->path), find_entry(&at_head, check->path)};
    if (pair.base == NULL) {
        check->state = PROMISE_BASE_MISSING;
        return true;
    }
    if (!same_promise(&pair)) {
        check->state = PROMISE_BASE_CHANGED;
        return true;
    }
    check->state = PROMISE_BASE_OK;
    return git_read_blobs(git, &pair.base->blob, 1, &check->source);
}

bool promise_files_check_witness(const struct grading *grading, struct text path)
{
    struct text prefix;
    if (!promise_path(path, &prefix)) {
        return true;
    }
    return grading_refuse(grading, "a witness file with a promise path: ", path);
}
