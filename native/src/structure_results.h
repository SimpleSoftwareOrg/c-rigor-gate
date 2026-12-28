#ifndef RIGOR_STRUCTURE_RESULTS_H
#define RIGOR_STRUCTURE_RESULTS_H

#include "structure_model.h"

struct result_row {
    size_t module;
    const struct structure_fact *fact;
    size_t rank;
};

struct result_rows {
    struct result_row *items;
    size_t count;
};

typedef const struct structure_facts *(*result_facts_getter)(const struct structure_unit *unit);

struct result_rows structure_owned_results(const struct structure_model *model, result_facts_getter facts_of);

#endif
