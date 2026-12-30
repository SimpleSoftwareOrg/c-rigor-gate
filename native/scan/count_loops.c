#include "count_rooms.h"
#include "pytext.h"

struct loop_search {
    struct count_question *question;
    const struct trail *read;
    enum shown shown;
    bool found;
    struct list premises;
};

static void judge_part(struct loop_search *search, const struct trail *part);

static bool stops_in_room(const struct loop_search *search, const struct node *counter)
{
    const struct count_question *question = search->question;
    const struct premise *premises = search->premises.items;
    bool stops = false;
    for (size_t i = 0; !stops && i < search->premises.count; i++) {
        bool about = count_is_same_bound(&question->index->unit->types, premises[i].small, counter);
        stops = about && (premises[i].strict ? is_room_or_less(question, premises[i].large) : is_below_room(question, premises[i].large));
    }
    return stops;
}

static bool is_ordered(const struct node *node)
{
    static const char *const orders[] = {"<", ">", "<=", ">="};
    return node->kind == KIND_BINARY && node->inner_count == 2 && node_operator_is(node, orders, sizeof orders / sizeof orders[0]);
}

static bool is_required(const struct trail *part)
{
    const struct trail *step = part;
    bool required = true;
    while (required && step->upper != NULL) {
        const struct node *upper = step->upper->node;
        bool loop = upper->kind == KIND_FOR || upper->kind == KIND_WHILE || upper->kind == KIND_DO;
        if (loop) {
            return true;
        }
        required = upper->kind == KIND_PARENTHESES || upper->kind == KIND_IMPLICIT_CAST || (upper->kind == KIND_BINARY && text_is(upper->operator, "&&"));
        step = step->upper;
    }
    return required;
}

static bool is_read_at(const struct loop_search *search, const struct premise *bound)
{
    struct c_types *types = &search->question->index->unit->types;
    const struct node *index = search->read->node->inner[1];
    struct list found = {NULL, 0, 0};
    bool same = false;
    premises_of_place(types, search->read, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !same && i < found.count; i++) {
        bool about = count_is_same_value(types, premises[i].small, bound->small) && count_is_same_value(types, premises[i].large, bound->large);
        same = about && premises[i].strict == bound->strict;
    }
    return same && count_is_same_value(types, index, bound->strict || !count_is_same_value(types, index, bound->small) ? bound->large : bound->small);
}

static void judge_limit(struct loop_search *search, const struct trail *limit, const struct premise *bound)
{
    search->question->negative = true;
    search->question->below = is_read_at(search, bound);
    judge_part(search, limit);
    search->question->negative = false;
    search->question->below = false;
}

static void judge_order(struct loop_search *search, const struct trail *order, bool holds)
{
    const struct node *node = order->node;
    size_t large = (node->operator.bytes[0] == '<') == holds ? 1 : 0;
    struct trail limit = {node->inner[large], large, order};
    struct trail counter = {node->inner[1 - large], 1 - large, order};
    struct premise bound = {counter.node, limit.node, (node->operator.length == 1) == holds};
    if (stops_in_room(search, counter.node)) {
        search->found = search->found || count_comes_from(search->question, &limit);
        return;
    }
    enum shown before = search->shown;
    search->shown = SHOWN_WITHIN;
    judge_limit(search, &limit, &bound);
    bool within = search->shown == SHOWN_WITHIN && (is_room_or_less(search->question, limit.node) || count_comes_from(search->question, &limit));
    search->shown = before > search->shown ? before : search->shown;
    if (!within) {
        judge_part(search, &counter);
    }
}

static void judge_value(struct loop_search *search, const struct trail *value)
{
    if (count_comes_from(search->question, value) || search->question->spent) {
        enum shown shown = search->question->spent ? SHOWN_NOT : count_shown(search->question, value);
        search->shown = shown > search->shown ? shown : search->shown;
        search->found = true;
    }
}

static void judge_inner(struct loop_search *search, const struct trail *part, bool wraps)
{
    struct count_question *question = search->question;
    question->negative = wraps && count_through_cast(question, part);
    question->below = wraps && question->below;
    for (size_t i = 0; i < part->node->inner_count; i++) {
        struct trail inner = {part->node->inner[i], i, part};
        if (inner.node != NULL) {
            judge_part(search, &inner);
        }
    }
}

static bool is_denied(const struct trail *part, struct trail *order)
{
    bool denies = part->node->kind == KIND_UNARY && text_is(part->node->operator, "!") && is_required(part);
    *order = (struct trail){denies ? count_bare(part->node->inner[0]) : part->node, 0, part};
    return denies && is_ordered(order->node);
}

static void judge_part(struct loop_search *search, const struct trail *part)
{
    static const char *const joining[] = {"&&", "||", "!", "<", ">", "<=", ">=", "==", "!="};
    const struct node *node = part->node;
    struct trail order = *part;
    bool wraps = node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST;
    bool joins = (node->kind == KIND_BINARY || node->kind == KIND_UNARY) && node_operator_is(node, joining, sizeof joining / sizeof joining[0]);
    if (is_ordered(node) && is_required(part)) {
        judge_order(search, part, true);
    } else if (is_denied(part, &order)) {
        judge_order(search, &order, false);
    } else if (wraps || joins) {
        judge_inner(search, part, wraps);
    } else {
        judge_value(search, part);
    }
}

static void judge_loops(struct loop_search *search)
{
    for (const struct trail *step = search->read; step->upper != NULL; step = step->upper) {
        const struct node *loop = step->upper->node;
        size_t place = loop->kind == KIND_FOR ? 2 : loop->kind == KIND_DO ? 1 : 0;
        bool loops = loop->kind == KIND_FOR || loop->kind == KIND_WHILE || loop->kind == KIND_DO;
        if (loops && place < loop->inner_count && node_has_content(loop->inner[place])) {
            struct trail condition = {loop->inner[place], place, step->upper};
            struct truth truth = {condition.node, true, false};
            search->premises.count = 0;
            premises_of_condition(search->question->index->unit->work.arena, truth, &search->premises);
            judge_part(search, &condition);
        }
    }
}

static void judge_read(struct loop_search *search)
{
    size_t needs = search->question->needs.count;
    enum shown before = search->shown;
    judge_loops(search);
    if (count_is_below(search->question, search->read, search->read->node->inner[1])) {
        search->shown = before;
        search->question->needs.count = needs;
    }
}

static bool is_room_replaced(const struct count_index *index, const struct count_fill *fill)
{
    const struct trail *step = fill->place->upper;
    while (step != NULL && (step->node->kind == KIND_IMPLICIT_CAST || step->node->kind == KIND_EXPLICIT_CAST || step->node->kind == KIND_PARENTHESES)) {
        step = step->upper;
    }
    const struct node *room = count_bare(fill->place->node->inner[fill->array + 1]);
    bool assigned = step != NULL && step->node->kind == KIND_BINARY && text_is(step->node->operator, "=");
    return assigned && is_count_place(room) && count_is_same_value(&index->unit->types, count_bare(step->node->inner[0]), room);
}

static const struct node *unnamed_room(const struct count_index *index)
{
    struct node *room = arena_allocate(index->unit->work.arena, sizeof *room);
    *room = (struct node){.kind = KIND_OTHER};
    return room;
}

static bool read_bound(struct text digits, unsigned long long *bound)
{
    unsigned long long value = 0;
    for (size_t index = 0; index < digits.length; index++) {
        if (digits.bytes[index] < '0' || digits.bytes[index] > '9') {
            return false;
        }
        unsigned long long digit = (unsigned long long)(digits.bytes[index] - '0');
        if (value > (~0ULL - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *bound = value;
    return value > 0;
}

static bool parse_array_bound(struct text type, unsigned long long *bound)
{
    type = pytext_strip(type);
    if (type.length < 3 || type.bytes[type.length - 1] != ']' || text_contains(type, "(")) {
        return false;
    }
    size_t open = text_find(type, text_of("["), 0);
    size_t close = open < type.length ? text_find(type, text_of("]"), open + 1) : type.length;
    if (close <= open + 1 || close >= type.length) {
        return false;
    }
    return read_bound(text_slice(type, open + 1, close), bound);
}

static bool array_bound(const struct node *array, unsigned long long *bound)
{
    while (array != NULL && (array->kind == KIND_PARENTHESES || array->kind == KIND_IMPLICIT_CAST)) {
        array = node_only_child(array);
    }
    return array != NULL && parse_array_bound(node_type(array), bound);
}

static void search_reads(const struct count_index *index, const struct count_fill *fill, struct loop_search *search)
{
    const struct node *call = fill->place->node;
    const struct trail *const *reads = index->reads.items;
    for (size_t place = 0; place < index->reads.count && !search->question->spent; place++) {
        if (count_is_same_value(&index->unit->types, call->inner[fill->array], reads[place]->node->inner[0])) {
            search->read = reads[place];
            judge_read(search);
        }
    }
}

static bool fits_array_bound(const struct count_index *index, const struct count_fill *fill, const struct loop_search *previous, struct count_answer *answer)
{
    const struct node *call = fill->place->node;
    unsigned long long bound = 0;
    if (previous->question->spent || !previous->found || !array_bound(call->inner[fill->array], &bound)) {
        return false;
    }
    struct count_question *question = count_question_open(index, unnamed_room(index));
    struct loop_search search = {.question = question, .shown = SHOWN_WITHIN};
    question->fill = fill;
    question->has_bound = true;
    question->bound = bound;
    search_reads(index, fill, &search);
    bool within = !question->spent && search.shown == SHOWN_WITHIN && question->needs.count == 0;
    if (within) {
        *answer = (struct count_answer){question, SHOWN_WITHIN};
    }
    return within;
}

static bool finds_loop(const struct count_index *index, const struct count_fill *fill, struct count_answer *answer)
{
    const struct node *call = fill->place->node;
    bool replaced = is_room_replaced(index, fill);
    struct count_question *question = count_question_open(index, replaced ? unnamed_room(index) : call->inner[fill->array + 1]);
    struct loop_search search = {.question = question, .shown = SHOWN_WITHIN};
    question->fill = fill;
    question->has_bound = replaced && array_bound(call->inner[fill->array], &question->bound);
    search_reads(index, fill, &search);
    bool changed = !replaced && is_room_changed(index, fill);
    if (changed && fits_array_bound(index, fill, &search, answer)) {
        return true;
    }
    *answer = (struct count_answer){question, question->spent || changed ? SHOWN_NOT : search.shown};
    return search.found || question->spent;
}

static bool is_covered(const struct count_index *index, const struct count_fill *fill, const struct count_fill *earlier)
{
    const struct node *call = earlier->place->node;
    const struct node *again = fill->place->node;
    struct trail have = {again->inner[fill->array + 1], fill->array + 1, fill->place};
    if (call == again || !count_is_same_value(&index->unit->types, call->inner[earlier->array], again->inner[fill->array])) {
        return false;
    }
    struct count_question *question = count_question_open(index, call->inner[earlier->array + 1]);
    question->fill = earlier;
    bool comes = count_comes_from(question, &have);
    return comes && count_shown(question, &have) == SHOWN_WITHIN && !is_room_changed(index, earlier);
}

static bool is_judged_before(const struct count_index *index, const struct count_fill *fill)
{
    const struct count_fill *fills = index->fills.items;
    unsigned long long number = 0;
    bool number_room = number_of(&index->unit->numbers, fill->place->node->inner[fill->array + 1], &number);
    bool judged = false;
    for (size_t i = 0; !number_room && !judged && !count_is_spent(index) && &fills[i] != fill; i++) {
        judged = is_covered(index, fill, &fills[i]);
    }
    return judged;
}

bool count_loop_shown(const struct count_index *index, const struct count_fill *fill, struct count_answer *answer)
{
    return !is_judged_before(index, fill) && finds_loop(index, fill, answer);
}
