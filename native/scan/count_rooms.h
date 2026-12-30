#ifndef RIGOR_SCAN_COUNT_ROOMS_H
#define RIGOR_SCAN_COUNT_ROOMS_H

#include "conversions.h"
#include "premises.h"

enum shown { SHOWN_WITHIN, SHOWN_NOT, SHOWN_PAST };

struct count_change {
    const struct trail *place;
    const struct node *target;
    unsigned variable;
};

struct count_fill {
    const struct trail *place;
    size_t array;
    size_t changes;
};

struct count_index {
    struct unit_scan *unit;
    const struct node *function;
    struct list changes;
    struct list returns;
    struct list reads;
    struct list fills;
    struct list compares;
    bool jumps;
    size_t *work;
};

struct count_reach {
    struct list regions;
    const struct node *settled;
    bool within;
};

struct count_busy {
    const struct node *value;
    struct count_reach reach;
};

struct count_need {
    const struct node *callee;
    size_t position;
    struct text held;
};

struct count_question {
    const struct count_index *index;
    const struct node *room;
    const struct node *named;
    const struct count_fill *fill;
    struct list busy;
    struct list needs;
    size_t steps;
    bool spent;
    bool inner;
};

struct count_presence {
    bool fills;
    bool reads;
    bool loops;
    bool damaged;
};

void count_index_open(struct count_index *index, struct unit_scan *unit, const struct node *function);
struct count_presence count_presence_of(struct unit_scan *unit, const struct node *body);
bool is_count_type(struct c_types *types, struct text type);
size_t count_parameter(const struct count_index *index, const struct node *value);

const struct node *count_bare(const struct node *node);
bool is_same_room(struct c_types *types, const struct node *left, const struct node *right);
bool is_room_or_less(const struct count_question *question, const struct node *value);
const struct node *count_settled(const struct count_index *index, const struct node *value);
bool is_room_changed(const struct count_index *index, const struct count_fill *fill);
bool is_count_place(const struct node *node);
bool is_change_of(const struct count_index *index, const struct count_change *change, const struct node *value);
struct count_reach count_reach_of(const struct count_question *question, const struct node *value, const struct trail *place);
bool is_reached(const struct count_reach *reach, const struct count_change *change);

enum shown count_shown(struct count_question *question, const struct trail *value);
bool count_is_limited(const struct count_question *question, const struct trail *place, const struct node *value, bool below);
bool count_is_below(const struct count_question *question, const struct trail *place, const struct node *value);
enum shown count_sum_shown(struct count_question *question, const struct trail *value);
bool count_first_value(const struct count_change *change, struct trail *whole);
bool count_comes_from(struct count_question *question, const struct trail *value);

struct json_value *plain_loop_facts(struct unit_scan *unit, const struct node *body);
void count_room_facts(struct unit_scan *unit, const struct node *function, struct json_value *fact);

#endif
