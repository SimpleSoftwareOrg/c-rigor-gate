#include "count_rooms.h"

static struct c_types *types_of(const struct count_question *question)
{
    return &question->index->unit->types;
}

static bool known(const struct count_question *question, const struct node *node, unsigned long long *number)
{
    return number_of(&question->index->unit->numbers, node, number);
}

static bool is_count_wider(struct c_types *types, const struct node *cast, const struct node *source)
{
    const struct integer_shape *into = integer_shape_of(types, node_type(cast));
    const struct integer_shape *from = integer_shape_of(types, node_type(source));
    return into != NULL && from != NULL && into->bits >= from->bits && into->is_signed == from->is_signed;
}

static bool is_integer_cast(const struct node *node)
{
    return (node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST) && node->cast == CAST_INTEGER;
}

static const struct node *count_bare_same_sign(struct c_types *types, const struct node *node)
{
    for (;;) {
        const struct node *inner = node_only_child(node);
        bool plain = node->kind == KIND_PARENTHESES || (node->kind == KIND_IMPLICIT_CAST && node->cast != CAST_INTEGER);
        if (inner == NULL || !(plain || (is_integer_cast(node) && is_count_wider(types, node, inner)))) {
            return node;
        }
        node = inner;
    }
}

static bool has_same_parts(struct c_types *types, const struct node *left, const struct node *right)
{
    bool same = left->inner_count == right->inner_count && left->inner_count > 0;
    for (size_t index = 0; same && index < left->inner_count; index++) {
        same = left->inner[index] != NULL && right->inner[index] != NULL && count_is_same_value(types, left->inner[index], right->inner[index]);
    }
    return same;
}

static bool is_same_operator(const struct node *left, const struct node *right)
{
    static const char *const effects[] = {"=", "++", "--", "&&", "||", ","};
    return text_equal(left->operator, right->operator) && !node_operator_is(left, effects, sizeof effects / sizeof effects[0]);
}

static bool is_same_declaration(const struct node *left, const struct node *right)
{
    return left->referenced != NULL && right->referenced != NULL && left->referenced->identity == right->referenced->identity;
}

static bool is_same_part(struct c_types *types, const struct node *left, const struct node *right)
{
    if (left->kind == KIND_MEMBER) {
        return left->member == right->member && has_same_parts(types, left, right);
    }
    if (left->kind == KIND_UNARY || left->kind == KIND_BINARY) {
        return is_same_operator(left, right) && has_same_parts(types, left, right);
    }
    return left->kind == KIND_SUBSCRIPT && has_same_parts(types, left, right);
}

static bool is_same_kind(struct c_types *types, const struct node *left, const struct node *right)
{
    if (left->kind == KIND_INTEGER_LITERAL || left->kind == KIND_CHARACTER_LITERAL) {
        return text_equal(left->value, right->value);
    }
    if (left->kind == KIND_DECLARATION_REFERENCE) {
        return is_same_declaration(left, right);
    }
    return is_same_part(types, left, right);
}

static bool is_same_cast(struct c_types *types, const struct node *left, const struct node *right)
{
    const struct integer_shape *first = integer_shape_of(types, node_type(left));
    const struct integer_shape *second = integer_shape_of(types, node_type(right));
    bool same_shape = first != NULL && second != NULL && first->bits == second->bits && first->is_signed == second->is_signed;
    return same_shape && has_same_parts(types, left, right);
}

bool count_is_same_value(struct c_types *types, const struct node *left, const struct node *right)
{
    const struct node *first = count_bare_same_sign(types, left);
    const struct node *second = count_bare_same_sign(types, right);
    if (is_integer_cast(first) && is_integer_cast(second)) {
        return is_same_cast(types, first, second);
    }
    return first->kind == second->kind && is_same_kind(types, first, second);
}

static bool is_widening_to_unsigned(struct c_types *types, const struct node *cast, const struct node *inner)
{
    const struct integer_shape *into = integer_shape_of(types, node_type(cast));
    const struct integer_shape *from = integer_shape_of(types, node_type(inner));
    return into != NULL && from != NULL && !into->is_signed && from->is_signed && into->bits >= from->bits;
}

static bool is_wide_unsigned_cast(struct c_types *types, const struct node *node, const struct node *value)
{
    const struct node *bare = count_bare_same_sign(types, node);
    const struct node *inner = node_only_child(bare);
    return inner != NULL && is_integer_cast(bare) && is_widening_to_unsigned(types, bare, inner) && count_is_same_value(types, inner, value);
}

bool count_is_same_bound(struct c_types *types, const struct node *small, const struct node *value)
{
    return count_is_same_value(types, small, value) || is_wide_unsigned_cast(types, small, value);
}

bool count_is_limited(const struct count_question *question, const struct trail *place, const struct node *value, bool below)
{
    struct list found = {NULL, 0, 0};
    bool limited = false;
    premises_of_place(types_of(question), place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !limited && i < found.count; i++) {
        bool about = count_is_same_bound(types_of(question), premises[i].small, value);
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
    bool lower = less && known(question, value->inner[1], &number) && number > 0;
    return lower && count_is_limited(question, place, count_bare(value->inner[0]), false);
}

bool count_is_signed(const struct count_question *question, const struct node *node)
{
    const struct integer_shape *shape = integer_shape_of(types_of(question), node_type(node));
    return shape != NULL && shape->is_signed;
}

bool count_is_unsigned(const struct count_question *question, const struct node *node)
{
    const struct integer_shape *shape = integer_shape_of(types_of(question), node_type(node));
    return shape != NULL && !shape->is_signed;
}

bool count_is_signed_open(const struct count_question *question, const struct trail *place, const struct node *value)
{
    struct count_floor floor = {place, count_bare(value), 0};
    return count_is_signed(question, value) && !count_at_least(question, &floor);
}

static bool keeps_sign(struct count_question *question, const struct count_change *change, const struct node *small)
{
    if (!count_is_signed_open(question, change->place, small)) {
        return true;
    }
    bool allowed = question->negative && count_is_signed(question, change->target);
    question->minus = question->minus || allowed;
    return allowed;
}

bool count_is_lowered(struct count_question *question, const struct count_change *change)
{
    struct list found = {NULL, 0, 0};
    const struct node *given = change->place->node->inner[1];
    bool lowered = false;
    premises_of_place(types_of(question), change->place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !lowered && i < found.count; i++) {
        bool smaller = is_same_room(types_of(question), premises[i].small, given) && count_is_same_value(types_of(question), premises[i].large, change->target);
        lowered = smaller && keeps_sign(question, change, premises[i].small);
    }
    return lowered;
}

static bool is_apart_from_zero(const struct count_question *question, const struct trail *place, const struct node *value)
{
    struct list found = {NULL, 0, 0};
    unsigned long long number = 0;
    bool apart = false;
    differences_of_place(types_of(question), place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !apart && i < found.count; i++) {
        const struct node *left = premises[i].small;
        const struct node *right = premises[i].large;
        bool zero = left == right || (known(question, right, &number) && number == 0);
        apart = (zero && count_is_same_value(types_of(question), left, value)) ||
                (known(question, left, &number) && number == 0 && count_is_same_value(types_of(question), right, value));
    }
    return apart;
}

bool count_is_apart_from_room(const struct count_question *question, const struct trail *place, const struct node *value)
{
    struct list found = {NULL, 0, 0};
    bool apart = false;
    differences_of_place(types_of(question), place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !apart && i < found.count; i++) {
        const struct node *left = premises[i].small;
        const struct node *right = premises[i].large;
        apart = (count_is_same_value(types_of(question), left, value) && is_same_room(types_of(question), right, question->room)) ||
                (count_is_same_value(types_of(question), right, value) && is_same_room(types_of(question), left, question->room));
    }
    return apart;
}

bool count_at_least(const struct count_question *question, const struct count_floor *floor)
{
    struct list found = {NULL, 0, 0};
    unsigned long long number = 0;
    bool reached = false;
    premises_of_place(types_of(question), floor->place, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; !reached && i < found.count; i++) {
        bool about = known(question, premises[i].small, &number) && count_is_same_value(types_of(question), premises[i].large, floor->value);
        reached = about && (number >= floor->least || (premises[i].strict && number + 1 == floor->least));
    }
    bool one = floor->least == 1 && !count_is_signed(question, floor->value);
    return reached || (one && is_apart_from_zero(question, floor->place, floor->value));
}

bool count_through_cast(const struct count_question *question, const struct trail *cast)
{
    const struct node *inner = node_only_child(cast->node);
    if (inner == NULL || !count_is_signed(question, inner) || count_is_signed(question, cast->node)) {
        return question->negative;
    }
    struct count_floor floor = {cast, count_bare(inner), 0};
    return count_at_least(question, &floor);
}

enum shown count_number_shown(const struct count_question *question, const struct trail *value)
{
    struct count_floor floor = {value, count_bare(question->room), 0};
    bool number = !question->below && known(question, value->node, &floor.least);
    return number && count_at_least(question, &floor) ? SHOWN_WITHIN : SHOWN_NOT;
}

enum shown count_strictly_shown(struct count_question *question, const struct trail *value)
{
    bool negative = question->negative;
    bool below = question->below;
    question->negative = false;
    question->below = false;
    enum shown shown = count_shown(question, value);
    question->negative = negative;
    question->below = below;
    return shown;
}

static enum shown negative_shown(struct count_question *question)
{
    question->minus = question->minus || question->negative;
    return question->negative ? SHOWN_WITHIN : SHOWN_NOT;
}

enum shown count_unary_shown(struct count_question *question, const struct trail *value)
{
    unsigned long long number = 0;
    struct trail inner = {value->node->inner[0], 0, value};
    if (text_is(value->node->operator, "--")) {
        return count_shown(question, &inner);
    }
    return text_is(value->node->operator, "-") && known(question, inner.node, &number) && number > 0 ? negative_shown(question) : SHOWN_NOT;
}

static enum shown lowered_shown(struct count_question *question, const struct count_floor *floor, const struct node *typed)
{
    if (count_at_least(question, floor)) {
        return SHOWN_WITHIN;
    }
    return count_is_signed(question, typed) ? negative_shown(question) : SHOWN_NOT;
}

static enum shown rest_of_room_shown(struct count_question *question, const struct trail *value)
{
    struct trail taken = {value->node->inner[1], 1, value};
    bool whole = !count_is_signed(question, value->node) && is_same_room(types_of(question), value->node->inner[0], question->room);
    return whole && !question->below ? count_strictly_shown(question, &taken) : SHOWN_NOT;
}

enum shown count_minus_shown(struct count_question *question, const struct trail *value)
{
    unsigned long long less = 0;
    struct trail left = {value->node->inner[0], 0, value};
    struct count_floor floor = {value, count_bare(left.node), 0};
    if (!known(question, value->node->inner[1], &less) || less == 0) {
        return rest_of_room_shown(question, value);
    }
    floor.least = less;
    bool below = question->below;
    enum shown shown = lowered_shown(question, &floor, value->node);
    question->below = false;
    shown = shown == SHOWN_WITHIN ? count_shown(question, &left) : shown;
    question->below = below;
    return shown;
}

static bool is_answer(const struct node *node)
{
    static const char *const answers[] = {"<", ">", "<=", ">=", "==", "!=", "&&", "||", "!"};
    return (node->kind == KIND_BINARY || node->kind == KIND_UNARY) && node_operator_is(node, answers, sizeof answers / sizeof answers[0]);
}

bool count_is_one_or_less(const struct count_question *question, const struct node *node)
{
    unsigned long long number = 0;
    node = count_bare(node);
    if (node->kind == KIND_CONDITIONAL && node->inner_count == 3) {
        return count_is_one_or_less(question, node->inner[1]) && count_is_one_or_less(question, node->inner[2]);
    }
    return is_answer(node) || (number_of(&question->index->unit->numbers, node, &number) && number <= 1);
}

static bool is_shared_out(const struct count_question *question, const struct trail *value)
{
    unsigned long long parts = 0;
    struct count_floor floor = {value, count_bare(value->node->inner[0]), 0};
    bool divided = text_is(value->node->operator, "/") && known(question, value->node->inner[1], &parts) && parts > 0;
    return divided && (question->negative || count_at_least(question, &floor));
}

enum shown count_smaller_shown(struct count_question *question, const struct trail *value)
{
    static const char *const smaller[] = {"&", "/", ">>", "%"};
    static const char *const either[] = {"&", "%"};
    const struct node *node = value->node;
    if (question->below) {
        return SHOWN_NOT;
    }
    bool second = node_operator_is(node, either, sizeof either / sizeof either[0]) && count_is_unsigned(question, node->inner[1]);
    if (second && is_room_or_less(question, node->inner[1])) {
        return SHOWN_WITHIN;
    }
    bool first = node_operator_is(node, smaller, sizeof smaller / sizeof smaller[0]) && count_is_unsigned(question, node->inner[0]);
    struct trail left = {node->inner[0], 0, value};
    return first || is_shared_out(question, value) ? count_shown(question, &left) : SHOWN_NOT;
}

static bool is_loop_condition(const struct trail *place)
{
    while (place->upper != NULL && node_is(place->upper->node, NODE_EXPRESSION)) {
        place = place->upper;
    }
    enum node_kind kind = place->upper == NULL ? KIND_OTHER : place->upper->node->kind;
    return (kind == KIND_FOR && place->index == 2) || (kind == KIND_WHILE && place->index == 0) || (kind == KIND_DO && place->index == 1);
}

enum shown count_stepped_down_shown(struct count_question *question, const struct count_change *change)
{
    struct count_floor floor = {change->place, change->target, 1};
    return is_loop_condition(change->place) ? SHOWN_WITHIN : lowered_shown(question, &floor, change->target);
}
