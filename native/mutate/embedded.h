#ifndef RIGOR_MUTATE_EMBEDDED_H
#define RIGOR_MUTATE_EMBEDDED_H

#include "process.h"
#include "work.h"

struct embedded {
    const char *source;
    const struct list *command;
    const char *overlay;
    struct text data;
    struct text whole;
    struct text scratch;
};

bool embedded_open(struct work work, const char *source, const struct list *command, struct embedded *embedded);
bool embedded_compile(struct work work, const struct embedded *embedded, const char *const *added, struct finished_process *finished);
void embedded_read_whole(struct embedded *embedded);
bool embedded_close(struct work work, const struct embedded *embedded);

#endif
