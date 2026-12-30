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
    bool negative;
    bool below;
};

struct count_need {
    const struct node *callee;
    size_t position;
    struct text held;
    bool negative;
};

struct count_floor {
    const struct trail *place;
    const struct node *value;
    unsigned long long least;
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
    bool negative;
    bool minus;
    bool below;
    bool has_bound;
    unsigned long long bound;
};

struct count_answer {
    struct count_question *question;
    enum shown shown;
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
bool is_below_room(const struct count_question *question, const struct node *value);
const struct node *count_settled(const struct count_index *index, const struct node *value);
bool is_room_changed(const struct count_index *index, const struct count_fill *fill);
bool is_count_place(const struct node *node);
bool is_lasting_place(const struct count_index *index, const struct node *value);
bool is_change_of(const struct count_index *index, const struct count_change *change, const struct node *value);
struct count_reach count_reach_of(const struct count_question *question, const struct node *value, const struct trail *place);
bool is_reached(const struct count_reach *reach, const struct count_change *change);

bool count_is_spent(const struct count_index *index);
enum shown count_shown(struct count_question *question, const struct trail *value);
bool count_is_same_value(struct c_types *types, const struct node *left, const struct node *right);
bool count_is_same_bound(struct c_types *types, const struct node *small, const struct node *value);
bool count_is_limited(const struct count_question *question, const struct trail *place, const struct node *value, bool below);
bool count_is_below(const struct count_question *question, const struct trail *place, const struct node *value);
bool count_is_one_or_less(const struct count_question *question, const struct node *node);
bool count_is_signed(const struct count_question *question, const struct node *node);
bool count_is_unsigned(const struct count_question *question, const struct node *node);
bool count_is_signed_open(const struct count_question *question, const struct trail *place, const struct node *value);
bool count_is_lowered(struct count_question *question, const struct count_change *change);
bool count_is_apart_from_room(const struct count_question *question, const struct trail *place, const struct node *value);
enum shown count_number_shown(const struct count_question *question, const struct trail *value);
bool count_at_least(const struct count_question *question, const struct count_floor *floor);
bool count_through_cast(const struct count_question *question, const struct trail *cast);
enum shown count_strictly_shown(struct count_question *question, const struct trail *value);
enum shown count_unary_shown(struct count_question *question, const struct trail *value);
enum shown count_minus_shown(struct count_question *question, const struct trail *value);
enum shown count_smaller_shown(struct count_question *question, const struct trail *value);
enum shown count_stepped_down_shown(struct count_question *question, const struct count_change *change);
bool count_goes_along(const struct count_question *question, const struct count_change *change);
enum shown count_under_shown(struct count_question *question, const struct trail *value);
enum shown count_sum_shown(struct count_question *question, const struct trail *value);
bool count_first_value(const struct count_change *change, struct trail *whole);
bool count_comes_from(struct count_question *question, const struct trail *value);

struct count_question *count_question_open(const struct count_index *index, const struct node *room);
bool count_loop_shown(const struct count_index *index, const struct count_fill *fill, struct count_answer *answer);
struct json_value *plain_loop_facts(struct unit_scan *unit, const struct node *body);
void count_room_facts(struct unit_scan *unit, const struct node *function, struct json_value *fact);

#endif
