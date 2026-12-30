#include "count_rooms.h"

enum { FOR_CONDITION = 2, FOR_STEP = 3 };

struct companion {
    const struct count_question *question;
    const struct trail *loop;
    const struct node *counter;
    unsigned long long start;
};

static struct c_types *types_of(const struct count_question *question)
{
    return &question->index->unit->types;
}

static bool is_loop(const struct node *node)
{
    return node->kind == KIND_FOR || node->kind == KIND_WHILE || node->kind == KIND_DO;
}

static const struct trail *loop_over(const struct trail *place)
{
    const struct trail *step = place->upper;
    while (step != NULL && !is_loop(step->node)) {
        step = step->upper;
    }
    return step;
}

static bool is_in(const struct trail *place, const struct node *region)
{
    while (place != NULL && place->node != region) {
        place = place->upper;
    }
    return region != NULL && place != NULL;
}

static bool first_number(const struct companion *along, const struct count_change *change, unsigned long long *number)
{
    const struct node *node = change->place->node;
    struct trail first;
    bool declared = change->target == NULL && count_first_value(change, &first);
    bool assigned = change->target != NULL && node->kind == KIND_BINARY && text_is(node->operator, "=");
    const struct node *value = declared ? first.node : assigned ? node->inner[1] : NULL;
    return value != NULL && number_of(&along->question->index->unit->numbers, value, number);
}

static bool is_every_time(const struct trail *place, const struct node *loop)
{
    const struct trail *step = place;
    while (step->upper != NULL && step->upper->node->kind == KIND_BINARY && text_is(step->upper->node->operator, ",")) {
        step = step->upper;
    }
    return step->node == loop->inner[FOR_STEP] && text_is(place->node->operator, "++");
}

static bool is_lent(const struct count_change *change)
{
    return text_is(change->place->node->operator, "&");
}

static bool is_start(struct companion *along, const struct count_change *change)
{
    return is_in(change->place, along->loop->node->inner[0]) && first_number(along, change, &along->start);
}

static bool counts_up(struct companion *along)
{
    const struct count_index *index = along->question->index;
    const struct count_change *changes = index->changes.items;
    size_t starts = 0;
    size_t steps = 0;
    size_t written = 0;
    for (size_t i = 0; i < index->changes.count; i++) {
        bool inside = is_lent(&changes[i]) || is_in(changes[i].place, along->loop->node);
        if (inside && is_change_of(index, &changes[i], along->counter)) {
            written++;
            starts += is_start(along, &changes[i]) ? 1 : 0;
            steps += is_every_time(changes[i].place, along->loop->node) ? 1 : 0;
        }
    }
    return starts == 1 && steps == 1 && written == 2;
}

static bool has_counter(struct companion *along)
{
    const struct count_question *question = along->question;
    struct list found = {NULL, 0, 0};
    struct truth truth = {along->loop->node->inner[FOR_CONDITION], true, false};
    bool counts = false;
    premises_of_condition(question->index->unit->work.arena, truth, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !counts && i < found.count; i++) {
        along->counter = count_bare(premises[i].small);
        bool local = along->counter->kind == KIND_DECLARATION_REFERENCE && !is_lasting_place(question->index, along->counter);
        counts = premises[i].strict && local && is_room_or_less(question, premises[i].large) && counts_up(along);
    }
    return counts;
}

static bool starts_no_later(const struct companion *along, const struct node *value)
{
    const struct count_index *index = along->question->index;
    const struct count_change *changes = index->changes.items;
    unsigned long long least = 0;
    size_t written = 0;
    bool first = false;
    for (size_t i = 0; i < index->changes.count; i++) {
        if (is_change_of(index, &changes[i], value)) {
            written++;
            first = first || (changes[i].target == NULL && !is_in(changes[i].place, along->loop->node) && first_number(along, &changes[i], &least));
        }
    }
    return written == 2 && first && least <= along->start;
}

static bool is_counted_in_body(const struct count_change *change, const struct node *loop)
{
    bool headed = is_in(change->place, loop->inner[0]) || is_in(change->place, loop->inner[FOR_CONDITION]);
    return !headed && node_has_content(loop->inner[FOR_CONDITION]) && text_is(change->place->node->operator, "++");
}

bool count_goes_along(const struct count_question *question, const struct count_change *change)
{
    const struct node *value = change->target;
    struct companion along = {question, loop_over(change->place), NULL, 0};
    if (question->below || question->index->jumps || value->kind != KIND_DECLARATION_REFERENCE || is_lasting_place(question->index, value)) {
        return false;
    }
    bool alone = along.loop != NULL && along.loop->node->kind == KIND_FOR && loop_over(along.loop) == NULL;
    return alone && is_counted_in_body(change, along.loop->node) && has_counter(&along) && starts_no_later(&along, value);
}

enum shown count_under_shown(struct count_question *question, const struct trail *value)
{
    struct list found = {NULL, 0, 0};
    size_t needs = question->needs.count;
    struct count_floor floor = {value, value->node, 0};
    bool signed_open = count_is_signed(question, value->node) && !count_at_least(question, &floor);
    if (!question->negative && signed_open) {
        return SHOWN_NOT;
    }
    premises_of_place(types_of(question), value, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; i < found.count; i++) {
        struct trail large = {premises[i].large, 0, value};
        bool about = count_is_same_value(types_of(question), premises[i].small, value->node) && (premises[i].strict || !question->below);
        if (about && count_strictly_shown(question, &large) == SHOWN_WITHIN) {
            question->minus = question->minus || signed_open;
            return SHOWN_WITHIN;
        }
        question->needs.count = needs;
    }
    return SHOWN_NOT;
}
