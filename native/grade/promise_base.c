#include "promise_base.h"

#include "archive.h"
#include "history_layout.h"
#include "inputs.h"

static size_t collect_base(const struct grading *grading, const struct git_entries *entries,
                           struct text *paths, struct text *blobs)
{
    struct arena *arena = grading->arena;
    struct history_layout layout = history_layout_of(arena, &grading->product);
    size_t count = 0;
    for (size_t index = 0; index < entries->count; index++) {
        const struct git_entry *entry = &entries->items[index];
        if (history_layout_copies(arena, &layout, entry)) {
            paths[count] = entry->path;
            blobs[count] = entry->blob;
            count++;
        }
    }
    return count;
}

struct base_files {
    const struct text *paths;
    const struct text *contents;
    size_t count;
};

static bool add_archive_files(const struct grading *grading, struct archive *archive, const struct base_files *files)
{
    for (size_t index = 0; index < files->count; index++) {
        if (!archive_add_file(archive, files->paths[index], files->contents[index], grading->failure)) {
            return false;
        }
    }
    return true;
}

bool promise_base_archive(const struct grading *grading, const struct git *git, const struct git_entries *entries)
{
    struct arena *arena = grading->arena;
    size_t capacity = entries->count + 1;
    struct text *paths = arena_allocate(arena, capacity * sizeof *paths);
    struct text *blobs = arena_allocate(arena, capacity * sizeof *blobs);
    size_t count = collect_base(grading, entries, paths, blobs);
    struct text *contents = arena_allocate(arena, capacity * sizeof *contents);
    if (count > 0 && !git_read_blobs(git, blobs, count, contents)) {
        return false;
    }
    struct archive archive;
    struct base_files files = {paths, contents, count};
    archive_start(&archive, arena);
    return add_archive_files(grading, &archive, &files) &&
           inputs_add_archive(grading, "tree", "base.tar", archive_finish(&archive));
}
