#ifndef RIGOR_STRUCTURE_POINTERS_H
#define RIGOR_STRUCTURE_POINTERS_H

#include "structure_decide.h"

enum place_kind { PLACE_STATIC, PLACE_UNKNOWN, PLACE_PARAMETER, PLACE_LOCAL, PLACE_RESULT, PLACE_ARGUMENT, PLACE_RETURN };
enum effect_kind { EFFECT_KEPT, EFFECT_STORED, EFFECT_UNDECIDED, EFFECT_RESULT };

struct pointer_place {
    enum place_kind kind;
    size_t number;
    size_t position;
    bool through;
    struct text name;
};

struct pointer_move {
    const struct structure_fact *fact;
    struct pointer_place from;
    struct pointer_place into;
};

struct pointer_call {
    size_t number;
    const size_t *callees;
    size_t callee_count;
    struct text name;
    bool is_pointer;
};

struct pointer_effect {
    enum effect_kind kind;
    struct pointer_place from;
    struct pointer_place into;
    const struct pointer_move *move;
    size_t callee;
    size_t next;
};

struct pointer_node {
    struct pointer_move *moves;
    size_t move_count;
    struct pointer_call *calls;
    size_t call_count;
    struct pointer_effect *effects;
    size_t effect_count;
    size_t effect_capacity;
};

struct pointer_places {
    struct pointer_place *items;
    size_t count;
    size_t capacity;
};

struct pointer_record {
    size_t node;
    struct pointer_effect effect;
};

struct pointer_judge {
    struct structure_model *model;
    const struct structure_policy *policy;
    struct pointer_node *nodes;
    struct pointer_places values;
    struct pointer_places places;
    struct pointer_record *records;
    size_t record_count;
    size_t record_capacity;
    bool reporting;
    bool changed;
};

enum { NO_EFFECT = -1 };

bool pointer_nodes_read(struct pointer_judge *judge);
const struct pointer_call *pointer_call_of(const struct pointer_node *node, size_t number);
size_t pointer_parameter_count(const struct structure_model *model, size_t node);
bool pointer_same_place(const struct pointer_place *left, const struct pointer_place *right);
bool pointer_keeps_nothing(struct text name);
bool pointer_returns_first(struct text name);
void pointer_effects_run(struct pointer_judge *judge);
void pointer_findings(struct pointer_judge *judge);

#endif
