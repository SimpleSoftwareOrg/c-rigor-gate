#ifndef RIGOR_BIN2C_H
#define RIGOR_BIN2C_H

#include "options.h"

struct embed_source {
    struct text header;
    struct text symbol;
    struct text data;
    bool ends_with_nul;
};

struct text bin2c_source(struct arena *arena, const struct embed_source *embed);
int bin2c_run(struct arena *arena, struct arguments arguments);

#endif
