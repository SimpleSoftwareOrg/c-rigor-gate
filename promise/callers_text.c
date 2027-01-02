#define _GNU_SOURCE
#include "callers.h"

#include "guard.h"
#include "system_regions.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_temp_paths[CALLERS_TEMP_MAX][PROMISE_PATH_MAX];
static uint32_t g_temp_count;
static char g_text_error[PROMISE_PATH_MAX + 128U];

static const char *text_error_path(const char *what, const char *path)
{
    (void)snprintf(g_text_error, sizeof g_text_error, "%s %s: %s", what, path, strerror(errno));
    return g_text_error;
}

bool callers_text_read(const char *path, size_t *out_length, const char **error)
{
    callers_context_t *context = callers_context();
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        *error = text_error_path("cannot read", path);
        return false;
    }
    size_t total = 0U;
    bool ok = true;
    while (total < sizeof context->text) {
        size_t got = fread(context->text + total, 1U, sizeof context->text - total, file);
        total += got;
        if (got == 0U) {
            if (ferror(file) != 0) {
                ok = false;
            }
            break;
        }
    }
    if (ok && total == sizeof context->text && fgetc(file) != EOF) {
        ok = false;
    }
    if (fclose(file) != 0) {
        ok = false;
    }
    if (!ok) {
        *error = "file too large or cannot be read";
        return false;
    }
    system_regions_settle(context->text, total);
    context->text_length = total;
    *out_length = total;
    return true;
}

static const char *temp_directory(void)
{
    const char *directory = getenv("TMPDIR");
    return (directory != NULL && directory[0] != '\0') ? directory : "/tmp";
}

static bool temp_remember(const char *path, const char **error)
{
    if (g_temp_count >= CALLERS_TEMP_MAX) {
        *error = "too many temporary files";
        return false;
    }
    (void)snprintf(g_temp_paths[g_temp_count++], PROMISE_PATH_MAX, "%s", path);
    return true;
}

bool callers_temp_open(char path_out[PROMISE_PATH_MAX], const char *suffix, const char **error)
{
    int wrote = snprintf(path_out, PROMISE_PATH_MAX, "%s/callers_tmp_XXXXXX%s", temp_directory(), suffix);
    if (wrote < 0 || (size_t)wrote >= PROMISE_PATH_MAX) {
        *error = "temporary path too long";
        return false;
    }
    int descriptor = mkstemps(path_out, (int)strlen(suffix));
    if (descriptor < 0) {
        *error = "cannot create temporary file";
        return false;
    }
    if (close(descriptor) != 0) {
        (void)unlink(path_out);
        *error = "cannot close temporary file";
        return false;
    }
    return temp_remember(path_out, error);
}

void callers_temp_cleanup(void)
{
    for (uint32_t index = 0U; index < g_temp_count; index++) {
        (void)unlink(g_temp_paths[index]);
    }
    g_temp_count = 0U;
}

static bool write_all(int descriptor, const char *data, size_t length)
{
    size_t written = 0U;
    while (written < length) {
        ssize_t step = write(descriptor, data + written, length - written);
        if (step <= 0) {
            return false;
        }
        written += (size_t)step;
    }
    return true;
}

static bool write_range(int descriptor, const char *body, size_t start, size_t end)
{
    return end <= start || write_all(descriptor, body + start, end - start);
}

static bool write_renamed(int descriptor, const char *body, size_t body_length, const callers_rename_t *renames,
                          uint32_t count)
{
    size_t position = 0U;
    for (uint32_t index = 0U; index < count; index++) {
        if (renames[index].offset < position || renames[index].offset + renames[index].length > body_length) {
            return false;
        }
        if (!write_range(descriptor, body, position, renames[index].offset)) {
            return false;
        }
        if (!write_all(descriptor, renames[index].replacement, strlen(renames[index].replacement))) {
            return false;
        }
        position = renames[index].offset + renames[index].length;
    }
    return write_range(descriptor, body, position, body_length);
}

bool callers_temp_write(const char *body, size_t body_length, const callers_rename_t *renames, uint32_t rename_count,
                        const char *appendix, size_t appendix_length, char path_out[PROMISE_PATH_MAX],
                        const char **error)
{
    if (!callers_temp_open(path_out, ".i", error)) {
        return false;
    }
    int descriptor = open(path_out, O_WRONLY | O_TRUNC);
    if (descriptor < 0) {
        *error = "cannot open temporary file";
        return false;
    }
    bool ok = true;
    if (rename_count == 0U) {
        ok = write_range(descriptor, body, 0U, body_length);
    } else {
        ok = write_renamed(descriptor, body, body_length, renames, rename_count);
    }
    if (ok && appendix_length > 0U) {
        ok = write_all(descriptor, appendix, appendix_length);
    }
    if (close(descriptor) != 0) {
        ok = false;
    }
    if (!ok) {
        *error = "cannot write temporary file";
        return false;
    }
    return true;
}

bool callers_text_is_free(const char *text, const char **error)
{
    bool is_free = strstr(text, PROMISE_HARNESS_FILE) == NULL && strstr(text, CALLERS_OWN_NAMES) == NULL;
    if (!is_free) {
        *error = "a source or a promise names the harness of the runner";
    }
    return is_free;
}

bool callers_harness_reset(void)
{
    callers_context_t *context = callers_context();
    context->harness_length = 0U;
    context->harness_overflow = false;
    context->harness[0] = '\0';
    return true;
}

bool callers_harness_append(const char *text, size_t length)
{
    callers_context_t *context = callers_context();
    if (context->harness_overflow || length > sizeof context->harness - context->harness_length) {
        context->harness_overflow = true;
        return false;
    }
    memcpy(context->harness + context->harness_length, text, length);
    context->harness_length += length;
    context->harness[context->harness_length] = '\0';
    return true;
}

bool callers_harness_printf(const char *format, ...)
{
    callers_context_t *context = callers_context();
    if (context->harness_overflow || context->harness_length >= sizeof context->harness) {
        context->harness_overflow = true;
        return false;
    }
    va_list arguments;
    va_start(arguments, format);
    int wrote = vsnprintf(context->harness + context->harness_length, sizeof context->harness - context->harness_length,
                          format, arguments);
    va_end(arguments);
    if (wrote < 0 || (size_t)wrote >= sizeof context->harness - context->harness_length) {
        context->harness_overflow = true;
        return false;
    }
    context->harness_length += (size_t)wrote;
    return true;
}
