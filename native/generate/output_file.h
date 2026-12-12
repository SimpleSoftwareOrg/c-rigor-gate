#ifndef RIGOR_OUTPUT_FILE_H
#define RIGOR_OUTPUT_FILE_H

#include "failure.h"
#include "arena.h"

struct output_file {
    const char *path;
    struct text contents;
};

bool output_file_write(struct arena *arena, const char *path, struct text contents, struct failure *failure);
bool output_file_write_fresh(struct arena *arena, const char *path, struct text contents, struct failure *failure);
bool output_file_write_all(struct arena *arena, const struct output_file *files, size_t count, struct failure *failure);
bool output_file_write_all_ascii(struct arena *arena, const struct output_file *files, size_t count, struct failure *failure);

#endif
