#ifndef RIGOR_PROMISE_DISCOVER_H
#define RIGOR_PROMISE_DISCOVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    PROMISE_DISCOVER_NAME_MAX = 128,
    PROMISE_DISCOVER_MAX_PROMISES = 128
};

struct promise_discovery {
    const char *source;
    size_t length;
    bool allow_empty;
    char (*names)[PROMISE_DISCOVER_NAME_MAX];
    uint32_t *count;
    const char **error;
};

bool promise_discover_names(struct promise_discovery *reader);

bool promise_reserved_names(const char *source, size_t length, const char **error);

#endif
