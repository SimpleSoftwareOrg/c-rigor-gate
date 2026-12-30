#include "count_rooms.h"

#include "pytext.h"

struct sum {
    struct count_question *question;
    const struct trail *whole;
    size_t start;
    const struct node *rest;
};

static struct c_types *types_of(const struct sum *sum)
{
    return &sum->question->index->unit->types;
}

static const struct node *start_of(const struct sum *sum)
{
    return sum->whole->node->inner[sum->start];
}

static const struct node *added_of(const struct sum *sum)
{
    return sum->whole->node->inner[1 - sum->start];
}

static bool is_written_once(const struct count_index *index, const struct node *value)
{
    const struct count_change *changes = index->changes.items;
    size_t declared = 0;
    bool steady = true;
    for (size_t i = 0; steady && i < index->changes.count; i++) {
        bool touched = is_change_of(index, &changes[i], value);
        steady = !touched || changes[i].target == NULL;
        declared += touched ? 1 : 0;
    }
    return steady && declared == (count_parameter(index, value) < index->function->inner_count ? 0U : 1U);
}

static bool is_steady(const struct count_index *index, const struct node *value)
{
    unsigned long long number = 0;
    if (number_of(&index->unit->numbers, value, &number)) {
        return true;
    }
    value = count_bare(value);
    const struct node *named = value->kind == KIND_DECLARATION_REFERENCE ? value->referenced : NULL;
    return named != NULL && !node_is(named, NODE_STATIC) && !node_is(named, NODE_EXTERN) && is_written_once(index, value);
}

static bool is_rest(const struct sum *sum, const struct node *node)
{
    bool less = node->kind == KIND_BINARY && node->inner_count == 2 && text_is(node->operator, "-");
    return less && is_same_room(types_of(sum), node->inner[1], start_of(sum));
}

static const struct node *find_rest(const struct sum *sum, const struct node *node)
{
    const struct node *found = is_rest(sum, node) ? node : NULL;
    for (size_t i = 0; found == NULL && i < node->inner_count; i++) {
        found = node->inner[i] != NULL ? find_rest(sum, node->inner[i]) : NULL;
    }
    return found;
}

static bool is_within(struct sum *sum, const struct node *room, const struct trail *value)
{
    struct count_question *question = sum->question;
    struct count_question asked = {.index = question->index, .room = room, .steps = question->steps, .inner = true};
    asked.named = count_settled(question->index, room);
    bool within = count_shown(&asked, value) == SHOWN_WITHIN && !asked.spent;
    const struct count_need *needs = asked.needs.items;
    question->steps = asked.steps;
    question->spent = question->spent || asked.spent;
    for (size_t i = 0; within && i < asked.needs.count; i++) {
        within = needs[i].callee != NULL && !text_contains(needs[i].held, "=");
        if (within) {
            struct count_need *need = list_add(question->index->unit->work.arena, &question->needs, sizeof *need);
            *need = needs[i];
        }
    }
    return within;
}

static bool is_known_rest(struct sum *sum)
{
    struct list found = {NULL, 0, 0};
    premises_of_place(types_of(sum), sum->whole, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; i < found.count; i++) {
        const struct node *large = count_bare(premises[i].large);
        if (is_same_room(types_of(sum), premises[i].small, added_of(sum)) && is_rest(sum, large)) {
            sum->rest = large;
            return true;
        }
    }
    return false;
}

static bool is_chosen_rest(struct sum *sum)
{
    const struct count_index *index = sum->question->index;
    const struct count_change *changes = index->changes.items;
    const struct node *added = count_bare(added_of(sum));
    for (size_t i = 0; added->kind == KIND_DECLARATION_REFERENCE && i < index->changes.count; i++) {
        struct trail first;
        if (is_change_of(index, &changes[i], added) && count_first_value(&changes[i], &first)) {
            sum->rest = find_rest(sum, first.node);
            return sum->rest != NULL && is_within(sum, sum->rest, &first);
        }
    }
    return false;
}

static bool is_sum_within(struct sum *sum)
{
    const struct count_index *index = sum->question->index;
    if (!is_steady(index, start_of(sum)) || !is_steady(index, added_of(sum)) || !(is_known_rest(sum) || is_chosen_rest(sum))) {
        return false;
    }
    struct trail whole = {sum->rest->inner[0], 0, sum->whole};
    struct trail start = {start_of(sum), sum->start, sum->whole};
    bool steady = is_steady(index, whole.node);
    return steady && is_within(sum, whole.node, &start) && count_shown(sum->question, &whole) == SHOWN_WITHIN;
}

enum shown count_sum_shown(struct count_question *question, const struct trail *value)
{
    size_t needs = question->needs.count;
    for (size_t i = 0; !question->inner && i < 2; i++) {
        struct sum sum = {question, value, i, NULL};
        if (is_sum_within(&sum)) {
            return SHOWN_WITHIN;
        }
        question->needs.count = needs;
    }
    return SHOWN_NOT;
}
