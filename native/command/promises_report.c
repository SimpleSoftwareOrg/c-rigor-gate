#include "promises_report.h"

#include "buffer.h"
#include "clex.h"
#include "git_objects.h"
#include "promises_callers.h"
#include "repo_path.h"
#include "sha256.h"
#include "text_set.h"

#include <stdlib.h>

const char *promises_change_word(enum promise_change kind)
{
    static const char *const words[] = {"unchanged", "new", "removed", "changed", "helper-changed"};
    return words[kind];
}

struct file_list {
    struct promise_file_data *items;
    size_t count;
};

struct dir_status {
    struct text dir;
    struct text first_changed;
    size_t changed_count;
};

struct dir_statuses {
    struct dir_status *items;
    size_t count;
};

struct promise_key {
    struct text path;
    struct text name;
    const struct promise_file_data *base;
    const struct promise_file_data *head;
};

struct blob_store {
    struct text_set names;
    struct text *contents;
};

struct report_build {
    struct arena *arena;
    const struct git *git;
    struct file_list base;
    struct file_list head;
    struct promise_caller_files callers;
    struct promise_report *report;
};

static bool is_regular_blob(const struct git_entry *entry)
{
    bool mode_ok = text_is(entry->mode, "100644") || text_is(entry->mode, "100755");
    return mode_ok && text_is(entry->kind, "blob") && repo_path_unsafe_reason(entry->path) == NULL;
}

static int compare_file_data(const void *left, const void *right)
{
    const struct promise_file_data *first = left;
    const struct promise_file_data *second = right;
    return text_compare(first->path, second->path);
}

static struct file_list select_files(struct arena *arena, const struct git_entries *entries)
{
    struct file_list list = {arena_allocate(arena, (entries->count + 1) * sizeof *list.items), 0};
    for (size_t index = 0; index < entries->count; index++) {
        struct text dir = {NULL, 0};
        if (!is_regular_blob(&entries->items[index]) || !promises_dir_of(entries->items[index].path, &dir)) {
            continue;
        }
        struct text path = entries->items[index].path;
        list.items[list.count++] = (struct promise_file_data){path, dir, entries->items[index].blob,
                                                              promises_is_c_file(path), promises_is_code_file(path), NULL, 0, {NULL, 0}};
    }
    if (list.count > 1) {
        qsort(list.items, list.count, sizeof *list.items, compare_file_data);
    }
    return list;
}

static void add_wanted_blobs(struct buffer *wanted, const struct file_list *list)
{
    for (size_t index = 0; index < list->count; index++) {
        if (list->items[index].is_code) {
            buffer_add(wanted, (const char *)&list->items[index].blob, sizeof(struct text));
        }
    }
}

static void add_caller_blobs(struct buffer *wanted, const struct promise_caller_files *callers)
{
    for (size_t index = 0; index < callers->count; index++) {
        buffer_add(wanted, (const char *)&callers->items[index].blob, sizeof(struct text));
    }
}

static bool read_store(const struct git *git, const struct buffer *wanted, struct blob_store *store)
{
    text_set_build(git->arena, (const struct text *)(const void *)wanted->bytes, wanted->length / sizeof(struct text),
                   &store->names);
    store->contents = arena_allocate(git->arena, (store->names.count + 1) * sizeof *store->contents);
    return store->names.count == 0 || git_read_blobs(git, store->names.items, store->names.count, store->contents);
}

static bool load_blobs(const struct report_build *build, struct blob_store *store)
{
    struct buffer wanted;
    buffer_start(&wanted, build->git->arena);
    add_wanted_blobs(&wanted, &build->base);
    add_wanted_blobs(&wanted, &build->head);
    add_caller_blobs(&wanted, &build->callers);
    return read_store(build->git, &wanted, store);
}

static void parse_files(struct arena *arena, const struct clex_nfa *lexer, struct file_list *list, const struct blob_store *store)
{
    for (size_t index = 0; index < list->count; index++) {
        if (!list->items[index].is_code) {
            continue;
        }
        size_t position = text_set_position(&store->names, list->items[index].blob);
        promises_extract_file(arena, lexer, store->contents[position], &list->items[index]);
    }
}

static void assign_caller_sources(const struct blob_store *store, struct promise_caller_files *callers)
{
    for (size_t index = 0; index < callers->count; index++) {
        size_t position = text_set_position(&store->names, callers->items[index].blob);
        callers->items[index].source = store->contents[position];
    }
}

static void record_dirty_file(struct dir_statuses *dirs, struct text dir, struct text path)
{
    for (size_t index = 0; index < dirs->count; index++) {
        if (text_equal(dirs->items[index].dir, dir)) {
            if (dirs->items[index].changed_count == 0) {
                dirs->items[index].first_changed = path;
            }
            dirs->items[index].changed_count++;
            return;
        }
    }
    dirs->items[dirs->count++] = (struct dir_status){dir, path, 1};
}

static bool has_other_changed_file(const struct dir_statuses *dirs, struct text dir, struct text path)
{
    for (size_t index = 0; index < dirs->count; index++) {
        if (text_equal(dirs->items[index].dir, dir)) {
            return dirs->items[index].changed_count > 1 ||
                   (dirs->items[index].changed_count == 1 && !text_equal(dirs->items[index].first_changed, path));
        }
    }
    return false;
}

static void record_tail_dirty(struct dir_statuses *dirs, const struct file_list *list, size_t start)
{
    for (size_t index = start; index < list->count; index++) {
        record_dirty_file(dirs, list->items[index].dir, list->items[index].path);
    }
}

static struct dir_statuses find_dirty_dirs(struct arena *arena, const struct file_list *base, const struct file_list *head)
{
    struct dir_statuses dirs = {arena_allocate(arena, (base->count + head->count + 1) * sizeof *dirs.items), 0};
    size_t left = 0;
    size_t right = 0;
    while (left < base->count && right < head->count) {
        int order = text_compare(base->items[left].path, head->items[right].path);
        const struct promise_file_data *chosen = order <= 0 ? &base->items[left] : &head->items[right];
        if (order != 0 || !promises_file_equal(&base->items[left], &head->items[right])) {
            record_dirty_file(&dirs, chosen->dir, chosen->path);
        }
        left += order <= 0 ? 1 : 0;
        right += order >= 0 ? 1 : 0;
    }
    record_tail_dirty(&dirs, base, left);
    record_tail_dirty(&dirs, head, right);
    return dirs;
}

static int compare_text_step(const struct text_set *left, size_t idx_left, const struct text_set *right, size_t idx_right)
{
    if (idx_right == right->count) {
        return -1;
    }
    if (idx_left == left->count) {
        return 1;
    }
    return text_compare(left->items[idx_left], right->items[idx_right]);
}

static void add_file_keys(struct buffer *keys, const struct promise_file_data *base, const struct promise_file_data *head)
{
    const struct text_set empty = {NULL, 0};
    const struct text_set *left = base != NULL ? &base->names : &empty;
    const struct text_set *right = head != NULL ? &head->names : &empty;
    struct text path = base != NULL ? base->path : head->path;
    size_t idx_left = 0;
    size_t idx_right = 0;
    while (idx_left < left->count || idx_right < right->count) {
        int order = compare_text_step(left, idx_left, right, idx_right);
        struct text name = order <= 0 ? left->items[idx_left] : right->items[idx_right];
        struct promise_key key = {path, name, base, head};
        buffer_add(keys, (const char *)&key, sizeof key);
        idx_left += order <= 0 ? 1 : 0;
        idx_right += order >= 0 ? 1 : 0;
    }
}

static int compare_file_step(const struct file_list *base, size_t left, const struct file_list *head, size_t right)
{
    if (right == head->count) {
        return -1;
    }
    if (left == base->count) {
        return 1;
    }
    return text_compare(base->items[left].path, head->items[right].path);
}

static void collect_pair_keys(struct buffer *keys, const struct file_list *base, const struct file_list *head)
{
    size_t left = 0;
    size_t right = 0;
    while (left < base->count || right < head->count) {
        int order = compare_file_step(base, left, head, right);
        const struct promise_file_data *left_file = order <= 0 ? &base->items[left] : NULL;
        const struct promise_file_data *right_file = order >= 0 ? &head->items[right] : NULL;
        add_file_keys(keys, left_file, right_file);
        left += order <= 0 ? 1 : 0;
        right += order >= 0 ? 1 : 0;
    }
}

static bool has_helper_change(const struct dir_statuses *dirs, struct promise_key key)
{
    return !promises_others_equal(key.base, key.head, key.name) || has_other_changed_file(dirs, key.base->dir, key.path);
}

static enum promise_change key_kind(const struct dir_statuses *dirs, const struct promise_key *key,
                                    const struct promise_entry *entry)
{
    bool in_base = key->base != NULL && text_set_has(&key->base->names, key->name);
    bool in_head = key->head != NULL && text_set_has(&key->head->names, key->name);
    if (!in_base) {
        return PROMISE_NEW;
    }
    if (!in_head) {
        return PROMISE_REMOVED;
    }
    if (!promises_lists_equal(entry->old_tokens, entry->new_tokens)) {
        return PROMISE_CHANGED;
    }
    return has_helper_change(dirs, *key) ? PROMISE_HELPER_CHANGED : PROMISE_UNCHANGED;
}

static struct promise_entry classify_key(struct arena *arena, const struct dir_statuses *dirs, struct promise_key key)
{
    struct promise_entry entry = {.path = key.path,
                                  .shown = repo_path_display(arena, key.path),
                                  .name = key.name,
                                  .kind = PROMISE_UNCHANGED};
    bool in_base = key.base != NULL && text_set_has(&key.base->names, key.name);
    bool in_head = key.head != NULL && text_set_has(&key.head->names, key.name);
    if (in_base) {
        struct promise_lines lines = promises_text_of(arena, key.base, key.name);
        entry.old_lines = lines.shown;
        entry.old_tokens = lines.tokens;
    }
    if (in_head) {
        struct promise_lines lines = promises_text_of(arena, key.head, key.name);
        entry.new_lines = lines.shown;
        entry.new_tokens = lines.tokens;
    }
    entry.kind = key_kind(dirs, &key, &entry);
    entry.word = promises_change_word(entry.kind);
    return entry;
}

static void build_report(struct arena *arena, const struct file_list *base, const struct file_list *head, struct promise_report *report)
{
    struct dir_statuses dirs = find_dirty_dirs(arena, base, head);
    struct buffer keys;
    buffer_start(&keys, arena);
    collect_pair_keys(&keys, base, head);
    size_t count = keys.length / sizeof(struct promise_key);
    const struct promise_key *items = (const struct promise_key *)(const void *)keys.bytes;
    report->items = arena_allocate(arena, (count + 1) * sizeof *report->items);
    report->count = count;
    report->changed_count = 0;
    report->unchanged_count = 0;
    for (size_t index = 0; index < count; index++) {
        report->items[index] = classify_key(arena, &dirs, items[index]);
        if (report->items[index].kind == PROMISE_UNCHANGED) {
            report->unchanged_count++;
        } else {
            report->changed_count++;
        }
    }
}

static struct text module_dir_of(struct text path)
{
    size_t start = 0;
    for (size_t index = 0; index < path.length; index++) {
        if (path.bytes[index] != '/') {
            continue;
        }
        struct text segment = {path.bytes + start, index - start};
        if (text_is(segment, "promises")) {
            return start == 0 ? text_of("") : (struct text){path.bytes, start - 1};
        }
        start = index + 1;
    }
    return text_of("");
}

static void fill_entry_callers(struct arena *arena, const struct clex_nfa *lexer, const struct promise_caller_files *files,
                               struct promise_entry *entry)
{
    struct promise_caller_query query = {entry->name, module_dir_of(entry->path)};
    struct promise_caller_list list = promises_callers_find(arena, lexer, files, query);
    entry->callers = list.items;
    entry->caller_count = list.count;
}

static void fill_callers(struct arena *arena, const struct clex_nfa *lexer, const struct promise_caller_files *files,
                         struct promise_report *report)
{
    for (size_t index = 0; index < report->count; index++) {
        if (report->items[index].kind != PROMISE_UNCHANGED) {
            fill_entry_callers(arena, lexer, files, &report->items[index]);
        }
    }
}

static struct text content_hash(struct arena *arena, const struct blob_store *store, struct text blob)
{
    size_t position = text_set_position(&store->names, blob);
    return sha256_text(arena, store->contents[position]);
}

struct binding_walk {
    struct arena *arena;
    const struct file_list *base;
    const struct file_list *head;
    const struct blob_store *store;
    struct buffer *out;
};

static void add_binding_side(const struct binding_walk *walk, struct promise_binding_file *binding,
                             const struct promise_file_data *item, bool base_side)
{
    binding->path = item->path;
    struct text digest = content_hash(walk->arena, walk->store, item->blob);
    if (base_side) {
        binding->old_sha256 = digest;
        binding->has_old = true;
    } else {
        binding->new_sha256 = digest;
        binding->has_new = true;
    }
}

static void add_binding_step(const struct binding_walk *walk, size_t left, size_t right, int order)
{
    struct promise_binding_file binding = {{NULL, 0}, {NULL, 0}, {NULL, 0}, false, false};
    if (order <= 0 && walk->base->items[left].is_source && walk->base->items[left].names.count > 0) {
        add_binding_side(walk, &binding, &walk->base->items[left], true);
    }
    if (order >= 0 && walk->head->items[right].is_source && walk->head->items[right].names.count > 0) {
        add_binding_side(walk, &binding, &walk->head->items[right], false);
    }
    if (binding.has_old || binding.has_new) {
        buffer_add(walk->out, (const char *)&binding, sizeof binding);
    }
}

static void collect_bindings(const struct binding_walk *walk)
{
    size_t left = 0;
    size_t right = 0;
    while (left < walk->base->count || right < walk->head->count) {
        int order = compare_file_step(walk->base, left, walk->head, right);
        add_binding_step(walk, left, right, order);
        left += order <= 0 ? 1 : 0;
        right += order >= 0 ? 1 : 0;
    }
}

static void build_bindings(const struct report_build *build, const struct blob_store *store)
{
    struct buffer out;
    buffer_start(&out, build->arena);
    struct binding_walk walk = {build->arena, &build->base, &build->head, store, &out};
    collect_bindings(&walk);
    build->report->bindings = (struct promise_binding_file *)(void *)out.bytes;
    build->report->binding_count = out.length / sizeof(struct promise_binding_file);
}

static bool parse_and_build(struct report_build *build, const struct blob_store *store)
{
    struct clex_nfa *lexer = arena_allocate(build->arena, sizeof *lexer);
    clex_build(build->arena, lexer);
    parse_files(build->arena, lexer, &build->base, store);
    parse_files(build->arena, lexer, &build->head, store);
    build_report(build->arena, &build->base, &build->head, build->report);
    build_bindings(build, store);
    fill_callers(build->arena, lexer, &build->callers, build->report);
    return true;
}

static void init_build(const struct promise_build_inputs *inputs, struct promise_report *report, struct report_build *build)
{
    build->arena = inputs->arena;
    build->git = inputs->git;
    build->base = select_files(inputs->arena, inputs->base_tree);
    build->head = select_files(inputs->arena, inputs->head_tree);
    build->callers = (struct promise_caller_files){NULL, 0};
    build->report = report;
}

bool promises_report_build(const struct promise_build_inputs *inputs, struct promise_report *report)
{
    report->base = inputs->base;
    report->head = inputs->head;
    report->bindings = NULL;
    report->binding_count = 0;
    report->result_binding = PROMISE_BINDING_NONE;
    struct report_build *build = arena_allocate(inputs->arena, sizeof *build);
    init_build(inputs, report, build);
    promises_callers_select(inputs->arena, inputs->head_tree, &build->callers);
    struct blob_store *store = arena_allocate(inputs->arena, sizeof *store);
    if (!load_blobs(build, store)) {
        return false;
    }
    assign_caller_sources(store, &build->callers);
    return parse_and_build(build, store);
}
