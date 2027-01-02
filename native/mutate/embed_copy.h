#ifndef RIGOR_MUTATE_EMBED_COPY_H
#define RIGOR_MUTATE_EMBED_COPY_H

#include "text.h"

struct arena;

struct embed_copy {
    struct text whole;
    struct text text;
    struct text opening;
    struct text whole_tail;
    struct text tail;
};

bool embed_copy_make(struct arena *arena, struct text source, struct embed_copy *copy);
bool embed_copy_agrees(struct arena *arena, const struct embed_copy *copy, struct text printed_whole, struct text printed_copy);

#endif
