#define _POSIX_C_SOURCE 200809L

#include "output_file.h"

#include "encode_error.h"
#include "file_io.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

enum { OUTPUT_MODE = 0666 };

static bool write_and_close(int descriptor, struct text contents)
{
    if (!file_write_all(descriptor, contents)) {
        int problem = errno;
        close(descriptor);
        errno = problem;
        return false;
    }
    return close(descriptor) == 0;
}

static bool written(struct arena *arena, int descriptor, struct text contents, struct failure *failure)
{
    return write_and_close(descriptor, contents) || file_os_error(arena, errno, NULL, failure);
}

bool output_file_write(struct arena *arena, const char *path, struct text contents, struct failure *failure)
{
    int descriptor = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, OUTPUT_MODE);
    if (descriptor < 0) {
        return file_os_error(arena, errno, path, failure);
    }
    return written(arena, descriptor, contents, failure);
}

bool output_file_write_fresh(struct arena *arena, const char *path, struct text contents, struct failure *failure)
{
    if (unlink(path) != 0 && errno != ENOENT) {
        return file_os_error(arena, errno, path, failure);
    }
    int descriptor = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, OUTPUT_MODE);
    if (descriptor < 0) {
        return file_os_error(arena, errno, path, failure);
    }
    return written(arena, descriptor, contents, failure);
}

static bool write_or_remove(struct arena *arena, const char *path, struct text contents, struct failure *failure)
{
    int descriptor = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, OUTPUT_MODE);
    if (descriptor < 0) {
        return file_os_error(arena, errno, path, failure);
    }
    if (!write_and_close(descriptor, contents)) {
        int problem = errno;
        unlink(path);
        return file_os_error(arena, problem, NULL, failure);
    }
    return true;
}

static void remove_written(const struct output_file *files, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        unlink(files[i].path);
    }
}

bool output_file_write_all(struct arena *arena, const struct output_file *files, size_t count, struct failure *failure)
{
    for (size_t i = 0; i < count; i++) {
        if (!write_or_remove(arena, files[i].path, files[i].contents, failure)) {
            remove_written(files, i);
            return false;
        }
    }
    return true;
}

static bool is_ascii(struct text contents)
{
    for (size_t i = 0; i < contents.length; i++) {
        if ((contents.bytes[i] & 0x80) != 0) {
            return false;
        }
    }
    return true;
}

static const struct codec ascii = {"ascii", 128};

bool output_file_write_all_ascii(struct arena *arena, const struct output_file *files, size_t count, struct failure *failure)
{
    for (size_t i = 0; i < count; i++) {
        if (!is_ascii(files[i].contents)) {
            return encode_error_refuse(arena, ascii, files[i].contents, failure);
        }
    }
    return output_file_write_all(arena, files, count, failure);
}
