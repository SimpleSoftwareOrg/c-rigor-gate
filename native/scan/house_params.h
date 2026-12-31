#ifndef RIGOR_SCAN_HOUSE_PARAMS_H
#define RIGOR_SCAN_HOUSE_PARAMS_H

#include "work.h"

struct param_tok {
    struct text word;
    long long line;
    bool is_ident;
};

struct param_sink {
    void (*emit)(void *state, struct text name, long long line);
    void *state;
};

void house_scan_params(const struct param_tok *tokens, size_t count, struct param_sink sink);
void house_tokenize_line(struct arena *arena, struct list *tokens, struct text line, long long line_no);

#endif
