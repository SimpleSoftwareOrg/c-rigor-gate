#ifndef RIGOR_MUTATE_EMBEDDED_H
#define RIGOR_MUTATE_EMBEDDED_H

#include "work.h"

struct embedded {
    const char *source;
    const char *overlay;
    struct text data;
    struct text whole;
    struct text scratch;
};

bool embedded_open(struct work work, const char *source, struct embedded *embedded);
void embedded_read_whole(struct embedded *embedded);
bool embedded_close(struct work work, const struct embedded *embedded);

#endif
