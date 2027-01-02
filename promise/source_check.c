#include "source_check.h"

#include "agree_tokens.h"
#include "every_word.h"
#include "hash.h"
#include "limits.h"
#include "refusal.h"
#include "source_guard.h"
#include "system_regions.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static char g_source_buffer[PROMISE_INPUT_LIMIT_BYTES];
static char g_check_error[PROMISE_PATH_MAX + 256U];

static bool source_size_ok(const promise_source_t *item, size_t total, size_t *out_size, const char **error)
{
    struct stat info;
    if (stat(item->file_path, &info) != 0) {
        (void)snprintf(g_check_error, sizeof g_check_error, "cannot read %s: %s", item->file_path, strerror(errno));
        *error = g_check_error;
        return false;
    }
    if (info.st_size < 0 || (uint64_t)info.st_size > PROMISE_INPUT_LIMIT_BYTES ||
        (uint64_t)info.st_size + total > PROMISE_INPUT_LIMIT_BYTES) {
        *error = "source files exceed 64 MiB together";
        return false;
    }
    *out_size = (size_t)info.st_size;
    return true;
}

static bool read_source_bytes(const promise_source_t *item, size_t length, const char **error)
{
    FILE *file = fopen(item->file_path, "rb");
    if (file == NULL) {
        (void)snprintf(g_check_error, sizeof g_check_error, "cannot read %s: %s", item->file_path, strerror(errno));
        *error = g_check_error;
        return false;
    }
    size_t got = fread(g_source_buffer, 1U, length, file);
    int extra = fgetc(file);
    bool valid = got == length && extra == EOF && ferror(file) == 0;
    if (fclose(file) != 0 || !valid) {
        (void)snprintf(g_check_error, sizeof g_check_error, "cannot read %s: %s", item->file_path, strerror(errno));
        *error = g_check_error;
        return false;
    }
    return true;
}

static bool inspect_source(promise_source_t *item, size_t *total, const char **error)
{
    size_t length = 0U;
    if (!source_size_ok(item, *total, &length, error) || !read_source_bytes(item, length, error)) {
        return false;
    }
    *total += length;
    promise_sha256_hex((const unsigned char *)g_source_buffer, length, item->digest);
    system_regions_settle(g_source_buffer, length);
    return promise_source_guard_check(g_source_buffer, length, item->shown_path, error) &&
           promise_agree_tokens(g_source_buffer, length, item->shown_path, error) &&
           every_word_check(g_source_buffer, length, item->shown_path, &(promised_names_t){NULL, 0U}, error);
}

bool promise_sources_check(const char *promise_text, size_t promise_length, const char **error)
{
    (void)promise_text;
    (void)promise_length;
    promise_source_list_t *list = promise_sources_active();
    size_t total = 0U;
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (!inspect_source(&list->items[idx], &total, error)) {
            return false;
        }
    }
    return true;
}

typedef struct {
    promise_source_guard_site_fn visit;
    void *ctx;
    uint32_t source_index;
} module_guard_ctx_t;

static bool module_guard_site(void *ctx, size_t offset, uint32_t line, const char *file)
{
    module_guard_ctx_t *module = (module_guard_ctx_t *)ctx;
    (void)line;
    (void)file;
    return module->visit(module->ctx, module->source_index, offset);
}

/* A token always has a place. */
static void module_agree_site(void *ctx, const promise_refusal_place_t *place, promise_refusal_kind_t kind)
{
    module_guard_ctx_t *module = (module_guard_ctx_t *)ctx;
    (void)kind;
    (void)module->visit(module->ctx, module->source_index, place->offset);
}

static bool inspect_module_source(promise_source_t *item, size_t *total, const binding_names_t *names,
                                  module_guard_ctx_t *module, const char **error)
{
    size_t length = 0U;
    if (!source_size_ok(item, *total, &length, error) || !read_source_bytes(item, length, error)) {
        return false;
    }
    *total += length;
    promise_sha256_hex((const unsigned char *)g_source_buffer, length, item->digest);
    system_regions_settle(g_source_buffer, length);
    if (!promise_source_guard_collect(g_source_buffer, length, item->shown_path, names, module_guard_site, module, error)) {
        return false;
    }
    promise_refusal_visit(module_agree_site, module);
    bool read = promise_agree_tokens(g_source_buffer, length, item->shown_path, error) &&
                every_word_check(g_source_buffer, length, item->shown_path, &(promised_names_t){NULL, 0U}, error);
    promise_refusal_visit(NULL, NULL);
    return read;
}

bool promise_sources_check_module(const binding_names_t *names, promise_source_guard_site_fn visit, void *ctx, const char **error)
{
    promise_source_list_t *list = promise_sources_active();
    size_t total = 0U;
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        module_guard_ctx_t module = {visit, ctx, idx};
        if (!inspect_module_source(&list->items[idx], &total, names, &module, error)) {
            return false;
        }
    }
    return true;
}
