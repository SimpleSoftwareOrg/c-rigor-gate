#include "count_rooms.h"

enum { STEP_LIMIT = 4096, DEPTH_LIMIT = 48, WORK_LIMIT = 4000000 };

static struct c_types *types_of(const struct count_question *question)
{
    return &question->index->unit->types;
}

static struct arena *arena_of(const struct count_question *question)
{
    return question->index->unit->work.arena;
}

static enum shown worse(enum shown left, enum shown right)
{
    return left > right ? left : right;
}

static bool is_wrapper(const struct node *node)
{
    return node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST;
}

bool count_is_spent(const struct count_index *index)
{
    return *index->work > WORK_LIMIT;
}

static bool is_tired(struct count_question *question)
{
    size_t *work = question->index->work;
    question->steps++;
    *work += question->index->changes.count;
    question->spent = question->spent || count_is_spent(question->index) || question->steps > STEP_LIMIT || question->busy.count > DEPTH_LIMIT;
    return question->spent;
}

bool count_is_limited(const struct count_question *question, const struct trail *place, const struct node *value, bool below)
{
    struct list found = {NULL, 0, 0};
    bool limited = false;
    premises_of_place(types_of(question), place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !limited && i < found.count; i++) {
        bool about = is_same_value(types_of(question), premises[i].small, value);
        bool stops = premises[i].strict || !below ? is_room_or_less(question, premises[i].large) : is_below_room(question, premises[i].large);
        limited = about && stops;
    }
    return limited;
}

bool count_is_below(const struct count_question *question, const struct trail *place, const struct node *value)
{
    unsigned long long number = 0;
    value = count_bare(value);
    if (count_is_limited(question, place, value, true)) {
        return true;
    }
    bool less = value->kind == KIND_BINARY && value->inner_count == 2 && text_is(value->operator, "-");
    bool lower = less && number_of(&question->index->unit->numbers, value->inner[1], &number) && number > 0;
    return lower && count_is_limited(question, place, count_bare(value->inner[0]), false);
}

static struct trail part(const struct trail *value, size_t index)
{
    return (struct trail){value->node->inner[index], index, value};
}

static bool is_compared(const struct count_question *question, const struct node *value)
{
    const struct trail *const *compares = question->index->compares.items;
    bool compared = false;
    for (size_t i = 0; !compared && i < question->index->compares.count; i++) {
        const struct node *left = compares[i]->node->inner[0];
        const struct node *right = compares[i]->node->inner[1];
        compared = (is_same_value(types_of(question), left, value) && is_room_or_less(question, right)) ||
                   (is_same_value(types_of(question), right, value) && is_room_or_less(question, left));
    }
    return compared;
}

static enum shown stepped(struct count_question *question, const struct trail *step, const struct node *value)
{
    if (question->below) {
        return SHOWN_NOT;
    }
    if (count_is_below(question, step, value)) {
        return SHOWN_WITHIN;
    }
    struct trail old = part(step, 0);
    if (count_is_apart_from_room(question, step, value) && count_shown(question, &old) == SHOWN_WITHIN) {
        return SHOWN_WITHIN;
    }
    return is_compared(question, value) ? SHOWN_PAST : SHOWN_NOT;
}

bool count_first_value(const struct count_change *change, struct trail *whole)
{
    const struct node *variable = change->place->node;
    for (size_t i = 0; i < variable->inner_count; i++) {
        if (variable->inner[i] != NULL && node_is(variable->inner[i], NODE_EXPRESSION)) {
            *whole = part(change->place, i);
            return true;
        }
    }
    return false;
}

static enum shown member_shown(struct count_question *question, const struct trail *whole, const struct node *value)
{
    const unsigned *field = id_map_value(&question->index->unit->field_places, value->member);
    const struct node *owner = value->kind == KIND_MEMBER ? node_first_child(value) : NULL;
    bool direct = owner != NULL && bare_value(types_of(question), owner)->kind == KIND_DECLARATION_REFERENCE;
    bool listed = whole->node->kind == KIND_INIT_LIST && field != NULL && *field > 0 && *field <= whole->node->inner_count;
    if (!direct || !listed) {
        return SHOWN_NOT;
    }
    struct trail inner = part(whole, *field - 1);
    return inner.node == NULL || inner.node->kind == KIND_IMPLICIT_VALUE ? SHOWN_WITHIN : count_shown(question, &inner);
}

static enum shown initial_shown(struct count_question *question, const struct count_change *change, const struct node *value)
{
    struct trail whole;
    if (!node_is(change->place->node, NODE_HAS_INITIALIZER)) {
        return SHOWN_WITHIN;
    }
    if (!count_first_value(change, &whole)) {
        return SHOWN_NOT;
    }
    return value->kind == KIND_DECLARATION_REFERENCE ? count_shown(question, &whole) : member_shown(question, &whole, value);
}

static enum shown lent_shown(const struct count_question *question, bool exact)
{
    return exact || question->fill == NULL ? SHOWN_NOT : SHOWN_WITHIN;
}

static bool is_lowered(const struct count_question *question, const struct count_change *change)
{
    struct list found = {NULL, 0, 0};
    const struct node *given = change->place->node->inner[1];
    bool lowered = false;
    premises_of_place(types_of(question), change->place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !lowered && i < found.count; i++) {
        lowered = is_same_room(types_of(question), premises[i].small, given) && is_same_value(types_of(question), premises[i].large, change->target);
    }
    return lowered;
}

static enum shown assigned_shown(struct count_question *question, const struct count_change *change)
{
    size_t needs = question->needs.count;
    struct trail given = part(change->place, 1);
    enum shown shown = count_shown(question, &given);
    if (shown != SHOWN_WITHIN && is_lowered(question, change)) {
        struct trail old = part(change->place, 0);
        question->needs.count = needs;
        shown = count_shown(question, &old);
    }
    return shown;
}

static enum shown written_shown(struct count_question *question, const struct count_change *change, const struct node *value)
{
    const struct node *node = change->place->node;
    bool exact = is_same_value(types_of(question), change->target, value);
    if (text_is(node->operator, "&") && node->kind == KIND_UNARY) {
        return lent_shown(question, exact);
    }
    if (!exact) {
        return SHOWN_NOT;
    }
    if (text_is(node->operator, "=")) {
        return assigned_shown(question, change);
    }
    if (text_is(node->operator, "++") || (text_is(node->operator, "+=") && count_is_one_or_less(question, node->inner[1]))) {
        return count_goes_along(question, change) ? SHOWN_WITHIN : stepped(question, change->place, value);
    }
    return text_is(node->operator, "--") ? count_stepped_down_shown(question, change) : SHOWN_NOT;
}

static enum shown change_shown(struct count_question *question, const struct count_change *change, const struct node *value)
{
    return change->target == NULL ? initial_shown(question, change, value) : written_shown(question, change, value);
}

static bool is_busy(const struct count_question *question, const struct trail *place, const struct node *value)
{
    const struct count_busy *busy = question->busy.items;
    struct count_change here = {place, NULL, NAME_NONE};
    bool found = false;
    for (size_t i = 0; i < question->busy.count; i++) {
        struct count_reach before = {busy[i].reach.regions, busy[i].reach.settled, true};
        bool enough = (question->negative || !busy[i].negative) && (busy[i].below || !question->below);
        found = found || (enough && is_same_value(types_of(question), busy[i].value, value) && is_reached(&before, &here));
    }
    return found;
}

static bool is_own(const struct node *value)
{
    while (value->kind == KIND_MEMBER && !node_is(value, NODE_ARROW) && node_first_child(value) != NULL) {
        value = peel_casts(node_first_child(value));
    }
    const struct node *named = value->kind == KIND_DECLARATION_REFERENCE ? value->referenced : NULL;
    return named != NULL && named->kind == KIND_VARIABLE;
}

static bool is_declared_here(const struct count_question *question, const struct node *value)
{
    const struct count_change *changes = question->index->changes.items;
    bool declared = false;
    for (size_t i = 0; i < question->index->changes.count; i++) {
        declared = declared || (changes[i].target == NULL && is_change_of(question->index, &changes[i], value));
    }
    return declared;
}

static bool is_room_lasting(const struct count_question *question, const struct node *value)
{
    unsigned long long room = 0;
    bool number = question->fill != NULL && number_of(&question->index->unit->numbers, question->named, &room);
    return number || !is_lasting_place(question->index, value);
}

static enum shown before_shown(struct count_question *question, const struct count_reach *reach, const struct node *value)
{
    if (reach->settled != NULL) {
        return reach->within && question->below ? SHOWN_NOT : SHOWN_WITHIN;
    }
    size_t parameter = count_parameter(question->index, value);
    if (question->fill == NULL && !question->below && parameter < question->index->function->inner_count) {
        struct count_need *need = list_add(arena_of(question), &question->needs, sizeof *need);
        *need = (struct count_need){NULL, parameter, text_of(""), false};
        return SHOWN_WITHIN;
    }
    return is_own(value) && is_declared_here(question, value) && is_room_lasting(question, value) ? SHOWN_WITHIN : SHOWN_NOT;
}

static bool touches(struct count_question *question, const struct count_reach *reach, const struct count_change *change)
{
    *question->index->work += reach->regions.count;
    return is_reached(reach, change);
}

static enum shown place_shown(struct count_question *question, const struct trail *place)
{
    const struct node *value = place->node;
    if (is_busy(question, place, value)) {
        return SHOWN_WITHIN;
    }
    struct count_reach reach = count_reach_of(question, value, place);
    enum shown shown = before_shown(question, &reach, value);
    const struct count_change *changes = question->index->changes.items;
    struct count_busy *busy = list_add(arena_of(question), &question->busy, sizeof *busy);
    *busy = (struct count_busy){value, reach, question->negative, question->below};
    for (size_t i = 0; shown == SHOWN_WITHIN && i < question->index->changes.count; i++) {
        if (is_change_of(question->index, &changes[i], value) && touches(question, &reach, &changes[i])) {
            shown = worse(shown, change_shown(question, &changes[i], value));
        }
    }
    question->busy.count--;
    return shown;
}

static size_t smaller_position(const struct count_question *question, const struct node *call)
{
    for (size_t i = 1; i < call->inner_count; i++) {
        unsigned long long number = 0;
        bool known = call->inner[i] != NULL && number_of(&question->index->unit->numbers, call->inner[i], &number) && number > 1;
        if (known && is_room_or_less(question, call->inner[i])) {
            return i;
        }
    }
    return call->inner_count;
}

static size_t room_position(const struct count_question *question, const struct node *call)
{
    if (question->fill != NULL && question->fill->place->node == call) {
        return question->fill->array + 1;
    }
    for (size_t i = 1; i < call->inner_count; i++) {
        if (call->inner[i] != NULL && is_same_room(types_of(question), call->inner[i], question->room)) {
            return i;
        }
    }
    return smaller_position(question, call);
}

static bool needs_caller(const struct count_question *question, size_t first)
{
    const struct count_need *needs = question->needs.items;
    bool caller = false;
    for (size_t i = first; i < question->needs.count; i++) {
        caller = caller || needs[i].callee == NULL;
    }
    return caller;
}

static size_t shown_position(struct count_question *question, const struct trail *call)
{
    size_t needs = question->needs.count;
    size_t position = call->node->inner_count;
    for (size_t i = 1; position == call->node->inner_count && i < call->node->inner_count; i++) {
        struct trail argument = part(call, i);
        bool counts = argument.node != NULL && is_count_type(types_of(question), node_type(argument.node));
        bool within = counts && count_strictly_shown(question, &argument) == SHOWN_WITHIN && !needs_caller(question, needs);
        position = within ? i : position;
        question->needs.count = within ? question->needs.count : needs;
    }
    return position;
}

static void add_position(struct buffer *held, size_t position, const struct count_need *given)
{
    if (held->length > 0) {
        buffer_add_byte(held, ' ');
    }
    buffer_add_unsigned(held, position);
    if (given != NULL) {
        buffer_add_byte(held, '=');
        buffer_add_unsigned(held, given->position);
    }
}

static struct text held_arguments(struct count_question *question, const struct trail *call, size_t room)
{
    struct buffer held;
    buffer_start(&held, arena_of(question));
    for (size_t i = 1; i < call->node->inner_count; i++) {
        size_t before = question->needs.count;
        struct trail argument = part(call, i);
        if (i == room || argument.node == NULL || !is_count_type(types_of(question), node_type(argument.node))) {
            continue;
        }
        bool within = count_strictly_shown(question, &argument) == SHOWN_WITHIN;
        const struct count_need *needs = question->needs.items;
        size_t added = question->needs.count - before;
        if (within && added == 0) {
            add_position(&held, i - 1, NULL);
        } else if (within && added == 1 && needs[before].callee == NULL) {
            add_position(&held, i - 1, &needs[before]);
        }
        question->needs.count = before;
    }
    return buffer_text(&held);
}

static enum shown call_shown(struct count_question *question, const struct trail *call)
{
    struct node *callee = node_first_child(call->node);
    const struct node *function = callee == NULL ? NULL : function_reference(peel(callee));
    size_t room = room_position(question, call->node);
    room = function != NULL && room == call->node->inner_count ? shown_position(question, call) : room;
    if (question->below || function == NULL || room >= call->node->inner_count) {
        return SHOWN_NOT;
    }
    struct text held = held_arguments(question, call, room);
    struct count_need *need = list_add(arena_of(question), &question->needs, sizeof *need);
    *need = (struct count_need){function, room - 1, held, question->negative && count_is_signed(question, call->node)};
    return SHOWN_WITHIN;
}

static enum shown parts_shown(struct count_question *question, const struct trail *value, size_t first, size_t end)
{
    enum shown shown = SHOWN_WITHIN;
    for (size_t i = first; i < end; i++) {
        struct trail inner = part(value, i);
        shown = worse(shown, inner.node == NULL ? SHOWN_NOT : count_shown(question, &inner));
    }
    return shown;
}

static enum shown binary_shown(struct count_question *question, const struct trail *value)
{
    const struct node *node = value->node;
    if (text_is(node->operator, "=") || text_is(node->operator, ",")) {
        return parts_shown(question, value, 1, 2);
    }
    if (text_is(node->operator, "+")) {
        size_t needs = question->needs.count;
        enum shown shown = count_is_one_or_less(question, node->inner[1]) ? stepped(question, value, peel_casts(node->inner[0])) : SHOWN_NOT;
        if (shown != SHOWN_WITHIN && count_sum_shown(question, value) == SHOWN_WITHIN) {
            return SHOWN_WITHIN;
        }
        question->needs.count = shown == SHOWN_WITHIN ? question->needs.count : needs;
        return shown;
    }
    return text_is(node->operator, "-") ? count_minus_shown(question, value) : count_smaller_shown(question, value);
}

static enum shown built_shown(struct count_question *question, const struct trail *value)
{
    const struct node *node = value->node;
    if (is_count_place(node)) {
        return place_shown(question, value);
    }
    if (node->kind == KIND_CALL) {
        return call_shown(question, value);
    }
    if (node->kind == KIND_CONDITIONAL && node->inner_count == 3) {
        return parts_shown(question, value, 1, 3);
    }
    if (node->kind == KIND_UNARY && node->inner_count == 1) {
        return count_unary_shown(question, value);
    }
    return node->kind == KIND_BINARY && node->inner_count == 2 ? binary_shown(question, value) : count_number_shown(question, value);
}

static enum shown wrapped_shown(struct count_question *question, const struct trail *value)
{
    struct trail inner = {node_only_child(value->node), 0, value};
    bool negative = question->negative;
    question->negative = count_through_cast(question, value);
    enum shown shown = count_shown(question, &inner);
    question->negative = negative;
    return shown;
}

static bool is_limited_here(const struct count_question *question, const struct trail *value)
{
    if (question->below) {
        return is_below_room(question, value->node) || count_is_below(question, value, value->node);
    }
    return is_room_or_less(question, value->node) || count_is_limited(question, value, value->node, false);
}

enum shown count_shown(struct count_question *question, const struct trail *value)
{
    if (is_tired(question)) {
        return SHOWN_NOT;
    }
    if (is_wrapper(value->node) && node_only_child(value->node) != NULL) {
        return wrapped_shown(question, value);
    }
    if (is_limited_here(question, value)) {
        return SHOWN_WITHIN;
    }
    size_t needs = question->needs.count;
    enum shown shown = built_shown(question, value);
    if (shown != SHOWN_WITHIN) {
        question->needs.count = needs;
    }
    return shown != SHOWN_WITHIN && count_under_shown(question, value) == SHOWN_WITHIN ? SHOWN_WITHIN : shown;
}

static bool any_part_comes(struct count_question *question, const struct trail *value, size_t first)
{
    bool comes = false;
    for (size_t i = first; !comes && i < value->node->inner_count; i++) {
        struct trail inner = part(value, i);
        comes = inner.node != NULL && is_count_type(types_of(question), node_type(inner.node)) && count_comes_from(question, &inner);
    }
    return comes;
}

static bool change_comes(struct count_question *question, const struct count_change *change)
{
    const struct node *node = change->place->node;
    bool assigned = change->target == NULL || (node->kind == KIND_BINARY && text_is(node->operator, "=")) || text_is(node->operator, "+=");
    return assigned && any_part_comes(question, change->place, change->target == NULL ? 0 : 1);
}

static bool place_comes(struct count_question *question, const struct trail *place)
{
    const struct node *value = place->node;
    if (is_busy(question, place, value)) {
        return false;
    }
    struct count_reach reach = count_reach_of(question, value, place);
    reach.settled = reach.within ? NULL : reach.settled;
    const struct count_change *changes = question->index->changes.items;
    struct count_busy *busy = list_add(arena_of(question), &question->busy, sizeof *busy);
    *busy = (struct count_busy){value, reach, question->negative, question->below};
    bool comes = false;
    for (size_t i = 0; !comes && i < question->index->changes.count; i++) {
        bool touched = is_change_of(question->index, &changes[i], value) && touches(question, &reach, &changes[i]);
        comes = touched && change_comes(question, &changes[i]);
    }
    question->busy.count--;
    return comes;
}

bool count_comes_from(struct count_question *question, const struct trail *value)
{
    if (is_tired(question)) {
        return false;
    }
    if (question->fill->place->node == value->node) {
        return true;
    }
    if (is_count_place(value->node)) {
        return place_comes(question, value);
    }
    return any_part_comes(question, value, value->node->kind == KIND_CALL ? 1 : 0);
}
