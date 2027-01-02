#include "sources.h"

#include <stdio.h>
#include <string.h>

static promise_source_list_t g_sources;
static bool g_proof_mode;
static const char *g_model_path;
static char g_source_error[PROMISE_PATH_MAX + 128U];

promise_source_list_t *promise_sources_active(void)
{
    return &g_sources;
}

static bool path_has_parent(const char *path)
{
    const char *cursor = path;
    while (*cursor != '\0') {
        const char *slash = strchr(cursor, '/');
        size_t length = slash == NULL ? strlen(cursor) : (size_t)(slash - cursor);
        if (length == 2U && cursor[0] == '.' && cursor[1] == '.') {
            return true;
        }
        if (slash == NULL) {
            break;
        }
        cursor = slash + 1;
    }
    return false;
}

bool promise_source_path_valid(const char *path, const char **error)
{
    if (path == NULL || path[0] == '\0') {
        *error = "source path is empty";
        return false;
    }
    if (path[0] != '/') {
        (void)snprintf(g_source_error, sizeof g_source_error, "source path is not absolute: %s", path);
        *error = g_source_error;
        return false;
    }
    if (path_has_parent(path)) {
        (void)snprintf(g_source_error, sizeof g_source_error, "source path contains ..: %s", path);
        *error = g_source_error;
        return false;
    }
    return true;
}

static bool file_already_present(const promise_source_list_t *list, const char *file_path)
{
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (strcmp(list->items[idx].file_path, file_path) == 0) {
            return true;
        }
    }
    return false;
}

static bool shown_already_present(const promise_source_list_t *list, const char *shown_path)
{
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (list->items[idx].shown_path != NULL && strcmp(list->items[idx].shown_path, shown_path) == 0) {
            return true;
        }
    }
    return false;
}

bool promise_source_register(promise_source_list_t *list, const char *file_path, const char **error)
{
    if (list->count >= PROMISE_SOURCE_MAX) {
        *error = "too many source files, at most 64";
        return false;
    }
    if (file_path == NULL || file_path[0] == '\0') {
        *error = "source file path is empty";
        return false;
    }
    if (file_already_present(list, file_path)) {
        (void)snprintf(g_source_error, sizeof g_source_error, "source path appears twice: %s", file_path);
        *error = g_source_error;
        return false;
    }
    promise_source_t *item = &list->items[list->count++];
    memset(item, 0, sizeof *item);
    item->file_path = file_path;
    return true;
}

static uint32_t first_unnamed_source(const promise_source_list_t *list)
{
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (list->items[idx].shown_path == NULL) {
            return idx;
        }
    }
    return list->count;
}

bool promise_source_name(promise_source_list_t *list, const char *shown_path, const char **error)
{
    uint32_t target = first_unnamed_source(list);
    if (target == list->count) {
        *error = "source path without a source";
        return false;
    }
    if (!promise_source_path_valid(shown_path, error)) {
        return false;
    }
    if (shown_already_present(list, shown_path)) {
        (void)snprintf(g_source_error, sizeof g_source_error, "source path appears twice: %s", shown_path);
        *error = g_source_error;
        return false;
    }
    list->items[target].shown_path = shown_path;
    return true;
}

bool promise_sources_finish_names(promise_source_list_t *list, const char **error)
{
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (list->items[idx].shown_path != NULL) {
            continue;
        }
        if (!promise_source_name(list, list->items[idx].file_path, error)) {
            return false;
        }
    }
    return true;
}

void promise_run_set_proof(void)
{
    g_proof_mode = true;
}

bool promise_run_is_proof(void)
{
    return g_proof_mode;
}

const char *promise_model_path(void)
{
    return g_model_path;
}

void promise_model_set(const char *path)
{
    g_model_path = path;
}

int promise_inputs_append(char **argv, int argc, const char *primary)
{
    if (primary != NULL) {
        argv[argc++] = (char *)primary;
    }
    for (uint32_t idx = 0U; idx < g_sources.count; idx++) {
        argv[argc++] = (char *)g_sources.items[idx].file_path;
    }
    if (g_model_path != NULL) {
        argv[argc++] = (char *)g_model_path;
    }
    return argc;
}
