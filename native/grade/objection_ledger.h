#ifndef RIGOR_OBJECTION_LEDGER_H
#define RIGOR_OBJECTION_LEDGER_H

#include "grading.h"

enum { OBJECTION_QUOTA_MAX = 8 };

struct objection_places {
    const char *repository;
    const char *work;
    const char *witness;
    const char *ledger;
};

struct objection_key {
    struct text witness;
    struct text path;
    struct text function;
    struct text input;
};

struct objection_row {
    struct text witness;
    struct text task;
    struct text head;
    struct text caller;
    struct text path;
    struct text function;
    struct text input;
    struct text answer;
    bool refused;
};

struct objection_ledger {
    int descriptor;
    struct objection_row *rows;
    size_t count;
    size_t capacity;
};

bool objection_ledger_open(const struct grading *grading, const struct objection_places *places, struct objection_ledger *ledger);
void objection_ledger_close(struct objection_ledger *ledger);
const struct objection_row *objection_ledger_find(const struct objection_ledger *ledger, const struct objection_key *key);
size_t objection_ledger_count(const struct objection_ledger *ledger, const struct objection_key *key);
bool objection_ledger_append(const struct grading *grading, struct objection_ledger *ledger, const struct objection_row *row);

#endif
