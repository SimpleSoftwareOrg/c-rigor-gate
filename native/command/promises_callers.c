#include "promises_callers.h"

#include "buffer.h"
#include "decoupling_strip.h"
#include "promises_extract.h"
#include "repo_path.h"
#include "text_set.h"
#include "utf8.h"

static bool regular_blob(const struct git_entry *entry)
{
    bool mode_ok = text_is(entry->mode, "100644") || text_is(entry->mode, "100755");
    return mode_ok && text_is(entry->kind, "blob") && repo_path_unsafe_reason(entry->path) == NULL;
}

static struct text package_dir(struct text path)
{
    for (size_t index = path.length; index > 0; index--) {
        if (path.bytes[index - 1] == '/') {
            return (struct text){path.bytes, index - 1};
        }
    }
    return (struct text){path.bytes, 0};
}

static struct text_set buck_packages(struct arena *arena, const struct git_entries *head_tree)
{
    struct text *dirs = arena_allocate(arena, (head_tree->count + 1) * sizeof *dirs);
    size_t count = 0;
    for (size_t index = 0; index < head_tree->count; index++) {
        const struct git_entry *entry = &head_tree->items[index];
        if (regular_blob(entry) && text_is(text_after_last(entry->path, '/'), "BUCK")) {
            dirs[count++] = package_dir(entry->path);
        }
    }
    struct text_set packages;
    text_set_build(arena, dirs, count, &packages);
    return packages;
}

static bool is_caller_file(struct text path)
{
    struct text ignored;
    return !promises_dir_of(path, &ignored) && promises_is_code_file(path);
}

static bool owning_package(struct text path, const struct text_set *packages, struct text *package)
{
    struct text dir = package_dir(path);
    for (;;) {
        if (text_set_has(packages, dir)) {
            *package = dir;
            return true;
        }
        if (dir.length == 0) {
            return false;
        }
        size_t end = dir.length;
        while (end > 0 && dir.bytes[end - 1] != '/') {
            end--;
        }
        dir = (struct text){dir.bytes, end == 0 ? 0 : end - 1};
    }
}

void promises_callers_select(struct arena *arena, const struct git_entries *head_tree, struct promise_caller_files *files)
{
    struct text_set packages = buck_packages(arena, head_tree);
    files->items = arena_allocate(arena, (head_tree->count + 1) * sizeof *files->items);
    files->count = 0;
    for (size_t index = 0; index < head_tree->count; index++) {
        const struct git_entry *entry = &head_tree->items[index];
        struct text package = {NULL, 0};
        if (!regular_blob(entry) || !is_caller_file(entry->path) ||
            !owning_package(entry->path, &packages, &package)) {
            continue;
        }
        files->items[files->count++] = (struct promise_caller_file){entry->path, package, entry->blob, {NULL, 0}};
    }
}

static bool token_is_name(const uint32_t *points, size_t count, size_t offset, struct text name)
{
    if (offset + name.length > count) {
        return false;
    }
    for (size_t index = 0; index < name.length; index++) {
        if (points[offset + index] != (uint32_t)(unsigned char)name.bytes[index]) {
            return false;
        }
    }
    return true;
}

static bool followed_by_call(const uint32_t *points, size_t count, size_t offset)
{
    size_t index = offset;
    while (index < count && utf8_is_python_space(points[index])) {
        index++;
    }
    return index < count && points[index] == '(';
}

static bool scan_tokens(const struct stripped *text, struct text name)
{
    size_t offset = 0;
    while (offset < text->count) {
        if (!clex_is_name_start(text->points[offset])) {
            offset++;
            continue;
        }
        size_t start = offset;
        offset++;
        while (offset < text->count && clex_is_name(text->points[offset])) {
            offset++;
        }
        if (offset - start == name.length && token_is_name(text->points, text->count, start, name) &&
            followed_by_call(text->points, text->count, offset)) {
            return true;
        }
    }
    return false;
}

static bool source_uses_name(const struct clex_nfa *lexer, struct text source, struct text name)
{
    struct arena scratch;
    arena_open(&scratch);
    struct stripped stripped = decoupling_strip(&scratch, lexer, source, false);
    bool found = scan_tokens(&stripped, name);
    arena_close(&scratch);
    return found;
}

struct promise_caller_list promises_callers_find(struct arena *arena, const struct clex_nfa *lexer,
                                                 const struct promise_caller_files *files, struct promise_caller_query query)
{
    struct text *found = arena_allocate(arena, (files->count + 1) * sizeof *found);
    size_t count = 0;
    for (size_t index = 0; index < files->count; index++) {
        const struct promise_caller_file *file = &files->items[index];
        if (text_equal(file->package, query.module)) {
            continue;
        }
        if (source_uses_name(lexer, file->source, query.name)) {
            found[count++] = file->package;
        }
    }
    struct text_set unique;
    text_set_build(arena, found, count, &unique);
    return (struct promise_caller_list){unique.items, unique.count};
}
