#include "objection_internal.h"

#include <string.h>

void objection_refuse(struct objection_problem *problem, struct text key, struct text message)
{
    problem->key = key;
    problem->message = message;
    problem->named = key.length > 0;
}

static bool identifier_letter(unsigned char letter)
{
    return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') || letter == '_';
}

static bool identifier_part(unsigned char letter)
{
    return identifier_letter(letter) || (letter >= '0' && letter <= '9');
}

bool objection_identifier(struct text name)
{
    if (name.length == 0 || name.bytes == NULL || !identifier_letter((unsigned char)name.bytes[0])) {
        return false;
    }
    for (size_t i = 1; i < name.length; i++) {
        if (!identifier_part((unsigned char)name.bytes[i])) {
            return false;
        }
    }
    return true;
}

static int decimal_order(struct text digits, const char *limit)
{
    size_t limit_length = strlen(limit);
    if (digits.length != limit_length) {
        return (digits.length > limit_length) - (digits.length < limit_length);
    }
    return memcmp(digits.bytes, limit, limit_length);
}

bool objection_integer_fits(const struct json_value *value)
{
    if (value->digits.length == 0) {
        return true;
    }
    bool negative = value->digits.bytes[0] == '-';
    struct text magnitude = {value->digits.bytes + (negative ? 1 : 0), value->digits.length - (negative ? 1 : 0)};
    for (size_t i = 0; i < magnitude.length; i++) {
        if (magnitude.bytes[i] < '0' || magnitude.bytes[i] > '9') {
            return false;
        }
    }
    const char *limit = negative ? "9223372036854775808" : "18446744073709551615";
    return decimal_order(magnitude, limit) <= 0;
}

static bool check_scalar(const struct json_value *value, struct text key, struct objection_problem *problem)
{
    if (value->kind == JSON_FLOAT) {
        objection_refuse(problem, key, text_of("number is not an integer"));
        return false;
    }
    if (value->kind == JSON_INTEGER && !objection_integer_fits(value)) {
        objection_refuse(problem, key, text_of("number out of range"));
        return false;
    }
    return true;
}

struct check_frame {
    const struct json_value *container;
    size_t index;
    size_t depth;
    struct text key;
};

struct check_state {
    struct check_frame stack[OBJECTION_GIVEN_DEPTH_MAX + 1];
    size_t count;
    struct objection_problem *problem;
};

static bool take_check_child(struct check_frame *frame, struct json_value **child, struct text *child_key)
{
    bool is_object = frame->container->kind == JSON_OBJECT;
    size_t index = frame->index++;
    if (!is_object) {
        *child = frame->container->items[index];
        *child_key = frame->key;
        return true;
    }
    struct json_member *member = &frame->container->members[index];
    if (!objection_identifier(member->key)) {
        return false;
    }
    *child = member->value;
    *child_key = member->key;
    return true;
}

static bool check_nested(struct check_state *state, struct check_frame *frame, struct json_value *child,
                         struct text child_key)
{
    if (frame->depth >= OBJECTION_GIVEN_DEPTH_MAX) {
        objection_refuse(state->problem, child_key, text_of("nesting deeper than 8"));
        return false;
    }
    if (child->count == 0) {
        return true;
    }
    state->stack[state->count] = (struct check_frame){child, 0, frame->depth + 1, child_key};
    state->count++;
    return true;
}

static bool check_step(struct check_state *state)
{
    struct check_frame *frame = &state->stack[state->count - 1];
    if (frame->index >= frame->container->count) {
        state->count--;
        return true;
    }
    struct json_value *child = NULL;
    struct text child_key = {NULL, 0};
    if (!take_check_child(frame, &child, &child_key)) {
        objection_refuse(state->problem, text_of(""), text_of("field name is not a C identifier"));
        return false;
    }
    if (child->kind == JSON_OBJECT || child->kind == JSON_ARRAY) {
        return check_nested(state, frame, child, child_key);
    }
    return check_scalar(child, child_key, state->problem);
}

static bool check_tree(const struct json_value *given, struct objection_problem *problem)
{
    struct check_state state = {.stack = {{given, 0, 1, {NULL, 0}}}, .count = 1, .problem = problem};
    while (state.count > 0) {
        if (!check_step(&state)) {
            return false;
        }
    }
    return true;
}

bool objection_check_given(const struct json_value *given, struct objection_problem *problem)
{
    if (given->kind != JSON_OBJECT) {
        objection_refuse(problem, text_of("given"), text_of("given is not an object"));
        return false;
    }
    if (given->count > OBJECTION_GIVEN_MEMBERS_MAX) {
        objection_refuse(problem, text_of("given"), text_of("given has more than 64 members"));
        return false;
    }
    return check_tree(given, problem);
}
