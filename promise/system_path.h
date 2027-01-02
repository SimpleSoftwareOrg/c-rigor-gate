/* Which line markers name a header of the pinned compiler or of its C library. Only their text is free of the checks for the text of a
 * product: the flag 3 of a marker alone says nothing, because a product can write it. */
#ifndef PROMISE_SYSTEM_PATH_H
#define PROMISE_SYSTEM_PATH_H

#include <stdbool.h>

/* The `--sysroot` and the `--cpp` of this run. Before the first call no path is a system header. */
bool system_path_set(const char *sysroot, const char *compiler);

/* `path` lies below one of the two, by its own name or by the name that a build gives it, and the file is there. */
bool system_path_known(const char *path);

#endif
