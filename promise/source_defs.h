#ifndef PROMISE_SOURCE_DEFS_H
#define PROMISE_SOURCE_DEFS_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    const char *file;
    const char *line;
    bool is_source;
    bool is_function;
} promise_def_site_t;

void promise_defs_reset(void);

bool promise_defs_record(const promise_def_site_t *site, uint32_t unit, const char **error);

#endif
