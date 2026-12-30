#include "count_rooms.h"

#include "callee_source.h"
#include "pytext.h"

enum settling { SETTLES_NOT, SETTLES_VALUE, SETTLES_WITHIN };

static struct c_types *types_of(const struct count_question *question)
{
    return &question->index->unit->types;
}

const struct node *count_bare(const struct node *node)
{
    bool wrapper = true;
    while (wrapper) {
        const struct node *inner = node_only_child(node);
        wrapper = inner != NULL && (node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST);
        node = wrapper ? inner : node;
    }
    return node;
}

bool is_count_place(const struct node *node)
{
    bool variable = node->kind == KIND_DECLARATION_REFERENCE && node->referenced != NULL &&
                    (node->referenced->kind == KIND_VARIABLE || node->referenced->kind == KIND_PARAMETER);
    return variable || node->kind == KIND_MEMBER || node->kind == KIND_SUBSCRIPT;
}

static bool is_same_size(struct c_types *types, const struct node *left, const struct node *right)
{
    bool traits = left->kind == KIND_TYPE_TRAIT && right->kind == KIND_TYPE_TRAIT && left->inner_count == right->inner_count;
    if (!traits || !text_equal(left->name, right->name) || !text_equal(left->argument_type, right->argument_type)) {
        return false;
    }
    const struct node *measured = left->inner_count == 1 ? left->inner[0] : NULL;
    return left->inner_count == 0 || (measured != NULL && right->inner[0] != NULL && count_is_same_value(types, measured, right->inner[0]));
}

bool is_same_room(struct c_types *types, const struct node *left, const struct node *right)
{
    const struct node *first = count_bare(left);
    const struct node *second = count_bare(right);
    if (count_is_same_value(types, left, right) || count_is_same_value(types, first, second)) {
        return true;
    }
    bool divided = first->kind == KIND_BINARY && second->kind == KIND_BINARY && text_is(first->operator, "/") && text_is(second->operator, "/");
    return divided && is_same_size(types, count_bare(first->inner[0]), count_bare(second->inner[0])) &&
           is_same_size(types, count_bare(first->inner[1]), count_bare(second->inner[1]));
}

bool is_room_or_less(const struct count_question *question, const struct node *value)
{
    const struct named_numbers *numbers = &question->index->unit->numbers;
    unsigned long long number = 0;
    unsigned long long room = 0;
    if (is_same_room(types_of(question), value, question->room)) {
        return true;
    }
    bool known = number_of(numbers, value, &number) || number_of(numbers, count_settled(question->index, value), &number);
    bool fits = (number_of(numbers, question->named, &room) && number <= room) || (question->has_bound && number <= question->bound);
    return known && (number == 0 || fits);
}

bool is_below_room(const struct count_question *question, const struct node *value)
{
    const struct named_numbers *numbers = &question->index->unit->numbers;
    unsigned long long number = 0;
    unsigned long long room = 0;
    if (!number_of(numbers, value, &number)) {
        return false;
    }
    return (number_of(numbers, question->named, &room) && number < room) || (question->has_bound && number < question->bound);
}

const struct node *count_settled(const struct count_index *index, const struct node *value)
{
    const struct count_change *changes = index->changes.items;
    const struct node *settled = NULL;
    value = count_bare(value);
    size_t count = value->kind == KIND_DECLARATION_REFERENCE && value->referenced != NULL ? index->changes.count : 0;
    *index->work += count;
    for (size_t i = 0; i < count; i++) {
        if (is_change_of(index, &changes[i], value)) {
            settled = changes[i].target == NULL && node_is(changes[i].place->node, NODE_HAS_INITIALIZER) ? node_first_child(changes[i].place->node) : NULL;
        }
    }
    return settled != NULL ? settled : value;
}

static bool is_part_of(const struct count_index *index, const struct node *value, const struct node *whole)
{
    while (value != NULL && (value->kind == KIND_MEMBER || value->kind == KIND_SUBSCRIPT)) {
        value = node_first_child(value);
        value = value == NULL ? NULL : count_bare(value);
        if (value != NULL && count_is_same_value(&index->unit->types, value, whole)) {
            return true;
        }
    }
    return false;
}

static unsigned variable_under(const struct node *value)
{
    while (value != NULL && (value->kind == KIND_MEMBER || value->kind == KIND_SUBSCRIPT)) {
        bool pointed = node_is(value, NODE_ARROW);
        value = pointed ? NULL : node_first_child(value);
        value = value == NULL ? NULL : count_bare(value);
    }
    return value != NULL && value->referenced != NULL ? value->referenced->identity : NAME_NONE;
}

bool is_lasting_place(const struct count_index *index, const struct node *value)
{
    unsigned variable = variable_under(value);
    return variable != NAME_NONE && id_map_has(&index->unit->lasting, variable);
}

bool is_change_of(const struct count_index *index, const struct count_change *change, const struct node *value)
{
    if (change->target == NULL) {
        return change->variable != NAME_NONE && change->variable == variable_under(value);
    }
    if (value->kind == KIND_DECLARATION_REFERENCE) {
        const struct node *named = change->target->kind == KIND_DECLARATION_REFERENCE ? change->target->referenced : NULL;
        return named != NULL && value->referenced != NULL && named->identity == value->referenced->identity;
    }
    return count_is_same_value(&index->unit->types, change->target, value) || is_part_of(index, value, change->target);
}

static void add_region(const struct count_question *question, struct count_reach *reach, const struct node *region)
{
    const struct node **slot = list_add(question->index->unit->work.arena, &reach->regions, sizeof *slot);
    *slot = region;
}

static bool is_inside(const struct trail *place, const struct node *region)
{
    while (place != NULL && place->node != region) {
        place = place->upper;
    }
    return place != NULL;
}

static bool changes_part(const struct count_index *index, const struct count_change *change, const struct node *room)
{
    bool changed = is_count_place(room) && is_change_of(index, change, room);
    for (size_t i = 0; !changed && i < room->inner_count; i++) {
        changed = room->inner[i] != NULL && changes_part(index, change, room->inner[i]);
    }
    return changed;
}

static bool is_unchanging_room(const struct count_index *index, const struct node *room)
{
    unsigned long long number = 0;
    bool volatile_room = text_contains(room->type, "volatile") || text_contains(room->desugared_type, "volatile");
    if (room->kind == KIND_TYPE_TRAIT || number_of(&index->unit->numbers, room, &number)) {
        return true;
    }
    return !volatile_room && is_constant_place(index->unit, room);
}

static bool has_lasting_room(const struct count_index *index, const struct node *room)
{
    if (is_unchanging_room(index, room)) {
        return false;
    }
    bool lasting = is_count_place(room) && is_lasting_place(index, room);
    for (size_t part = 0; !lasting && part < room->inner_count; part++) {
        lasting = room->inner[part] != NULL && has_lasting_room(index, room->inner[part]);
    }
    return lasting;
}

bool is_room_changed(const struct count_index *index, const struct count_fill *fill)
{
    const struct count_change *changes = index->changes.items;
    const struct node *room = fill->place->node->inner[fill->array + 1];
    bool changed = has_lasting_room(index, room);
    *index->work += index->changes.count;
    for (size_t i = 0; !changed && i < index->changes.count; i++) {
        bool after = i >= fill->changes || is_inside(fill->place, changes[i].place->node);
        changed = after && changes_part(index, &changes[i], room);
    }
    return changed;
}

bool is_reached(const struct count_reach *reach, const struct count_change *change)
{
    const struct node *const *regions = reach->regions.items;
    bool reached = reach->settled == NULL || (!reach->within && is_inside(change->place, reach->settled));
    for (size_t i = 0; !reached && i < reach->regions.count; i++) {
        reached = is_inside(change->place, regions[i]);
    }
    return reached;
}

static bool limits(const struct count_question *question, struct truth truth, const struct node *value)
{
    struct list found = {NULL, 0, 0};
    bool limited = false;
    premises_of_condition(question->index->unit->work.arena, truth, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; i < found.count; i++) {
        limited = limited || (is_same_value(types_of(question), count_bare(premises[i].small), value) && is_room_or_less(question, premises[i].large));
    }
    return limited;
}

static bool is_assignment(const struct count_question *question, const struct node *node, const struct node *value)
{
    bool assigns = node != NULL && node->kind == KIND_BINARY && text_is(node->operator, "=") && node->inner_count == 2;
    return assigns && count_is_same_value(types_of(question), count_bare(node->inner[0]), value);
}

static bool is_straight(const struct trail *place, const struct node *branch)
{
    return place->node == branch || (branch->kind == KIND_COMPOUND && place->upper != NULL && place->upper->node == branch);
}

static bool caps(const struct count_question *question, const struct node *branch, const struct node *value)
{
    const struct count_change *changes = question->index->changes.items;
    size_t written = 0;
    size_t capped = 0;
    for (size_t i = 0; i < question->index->changes.count; i++) {
        const struct trail *place = changes[i].place;
        if (is_inside(place, branch) && is_change_of(question->index, &changes[i], value)) {
            written++;
            capped += is_straight(place, branch) && is_assignment(question, place->node, value) && is_room_or_less(question, place->node->inner[1]) ? 1 : 0;
        }
    }
    return written == 1 && capped == 1;
}

static bool is_guard(const struct node *statement)
{
    struct node *callee = statement->kind == KIND_CALL && statement->inner_count == 2 ? node_first_child(statement) : NULL;
    const struct node *function = callee == NULL ? NULL : function_reference(peel(callee));
    return function != NULL && text_is(function->name, "rigor_require");
}

static bool declares(const struct count_index *index, const struct node *statement, const struct node *value)
{
    unsigned variable = is_lasting_place(index, value) ? NAME_NONE : variable_under(value);
    for (size_t i = 0; variable != NAME_NONE && i < statement->inner_count; i++) {
        const struct node *inner = statement->inner[i];
        if (inner != NULL && inner->kind == KIND_VARIABLE && inner->identity == variable) {
            return true;
        }
    }
    return false;
}

static bool leaves(const struct node *branch)
{
    while (branch != NULL && branch->kind == KIND_COMPOUND) {
        branch = branch->inner_count > 0 ? branch->inner[branch->inner_count - 1] : NULL;
    }
    return branch != NULL && (branch->kind == KIND_RETURN || branch->kind == KIND_BREAK || branch->kind == KIND_CONTINUE);
}

static enum settling settling_of(const struct count_question *question, const struct node *statement, const struct node *value)
{
    if (statement->kind == KIND_IF && statement->inner_count == 2) {
        struct truth passed = {statement->inner[0], false, false};
        const struct node *branch = statement->inner[1];
        bool capped = limits(question, passed, value) && (leaves(branch) || caps(question, branch, value));
        return capped ? SETTLES_WITHIN : SETTLES_NOT;
    }
    if (is_guard(statement)) {
        struct truth held = {statement->inner[1], true, false};
        return limits(question, held, value) ? SETTLES_WITHIN : SETTLES_NOT;
    }
    return is_assignment(question, statement, value) || declares(question->index, statement, value) ? SETTLES_VALUE : SETTLES_NOT;
}

static bool is_label(const struct node *node)
{
    return node->kind == KIND_CASE || node->kind == KIND_DEFAULT || node->kind == KIND_LABEL;
}

static bool climb_block(const struct count_question *question, const struct trail *step, const struct node *value, struct count_reach *reach)
{
    bool straight = !is_label(step->node);
    for (size_t i = step->index; i > 0; i--) {
        const struct node *before = step->upper->node->inner[i - 1];
        if (before == NULL) {
            continue;
        }
        straight = straight && !is_label(before);
        enum settling settling = straight ? settling_of(question, before, value) : SETTLES_NOT;
        if (settling != SETTLES_NOT) {
            reach->settled = before;
            reach->within = settling == SETTLES_WITHIN;
            return true;
        }
        add_region(question, reach, before);
    }
    return false;
}

static void climb_part(const struct count_question *question, const struct trail *step, struct count_reach *reach)
{
    const struct node *upper = step->upper->node;
    if (upper->kind == KIND_FOR || upper->kind == KIND_WHILE || upper->kind == KIND_DO) {
        add_region(question, reach, upper);
        return;
    }
    for (size_t i = 0; i < step->index; i++) {
        if (upper->inner[i] != NULL) {
            add_region(question, reach, upper->inner[i]);
        }
    }
}

struct count_reach count_reach_of(const struct count_question *question, const struct node *value, const struct trail *place)
{
    struct count_reach reach = {{NULL, 0, 0}, NULL, false};
    bool settled = question->index->jumps;
    for (const struct trail *step = place; !settled && step->upper != NULL; step = step->upper) {
        if (step->upper->node->kind == KIND_COMPOUND) {
            settled = climb_block(question, step, value, &reach);
        } else {
            climb_part(question, step, &reach);
        }
    }
    return reach;
}

struct count_question *count_question_open(const struct count_index *index, const struct node *room)
{
    struct count_question *question = arena_allocate(index->unit->work.arena, sizeof *question);
    *question = (struct count_question){.index = index, .room = room, .named = count_settled(index, room)};
    return question;
}
