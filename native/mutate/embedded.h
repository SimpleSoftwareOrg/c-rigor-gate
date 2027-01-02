#ifndef RIGOR_MUTATE_EMBEDDED_H
#define RIGOR_MUTATE_EMBEDDED_H

#include "work.h"

struct embedded {
    const char *source;
    struct text scratch;
    bool is_copy;
};

bool embedded_open(struct work work, const char *source, struct embedded *embedded);
bool embedded_close(struct work work, const struct embedded *embedded);

#endif
