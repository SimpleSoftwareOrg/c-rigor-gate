#include "source_defs.h"

#include "source_models.h"

#include <stdio.h>
#include <string.h>

enum { DEF_TOTAL_MAX = 4096 };
enum { DEF_LINE_MAX = 32 };

typedef struct {
    char name[PROMISE_NAME_MAX];
    char file[PROMISE_PATH_MAX];
    char line[DEF_LINE_MAX];
    uint32_t unit;
} promise_def_t;

static promise_def_t g_defs[DEF_TOTAL_MAX];
static uint32_t g_def_count;
static char g_defs_error[2U * PROMISE_PATH_MAX + 256U];

static bool definition_forbidden(const promise_def_site_t *site, const char **error)
{
    const char *name = site->name;
    bool bad = strcmp(name, "main") == 0 || strncmp(name, "ctest_", 6U) == 0 ||
               strncmp(name, "__CPROVER_", 10U) == 0 ||
               (site->is_function && promise_is_modeled_function(name));
    if (!bad) {
        return false;
    }
    (void)snprintf(g_defs_error, sizeof g_defs_error, "source %s:%s: defines %s", site->file, site->line, name);
    *error = g_defs_error;
    return true;
}

static bool duplicate_definition(const promise_def_site_t *site, uint32_t unit, const char **error)
{
    for (uint32_t idx = 0U; idx < g_def_count; idx++) {
        if (strcmp(g_defs[idx].name, site->name) == 0 && g_defs[idx].unit != unit) {
            (void)snprintf(g_defs_error, sizeof g_defs_error,
                           "external definition of %s appears twice (%s and %s)", site->name, g_defs[idx].file,
                           site->file);
            *error = g_defs_error;
            return true;
        }
    }
    return false;
}

static bool store_definition(const promise_def_site_t *site, uint32_t unit, const char **error)
{
    if (g_def_count >= DEF_TOTAL_MAX) {
        *error = "too many definitions in sources";
        return false;
    }
    promise_def_t *def = &g_defs[g_def_count++];
    (void)snprintf(def->name, sizeof def->name, "%s", site->name);
    (void)snprintf(def->file, sizeof def->file, "%s", site->file);
    (void)snprintf(def->line, sizeof def->line, "%s", site->line);
    def->unit = unit;
    return true;
}

bool promise_defs_record(const promise_def_site_t *site, uint32_t unit, const char **error)
{
    if (site->is_source && definition_forbidden(site, error)) {
        return false;
    }
    if (duplicate_definition(site, unit, error)) {
        return false;
    }
    return store_definition(site, unit, error);
}

void promise_defs_reset(void)
{
    g_def_count = 0U;
}
