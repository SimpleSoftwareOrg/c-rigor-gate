#include "objection_internal.h"

#include "buffer.h"

#include <limits.h>

struct initializer_frame {
    const struct json_value *value;
    size_t index;
};

struct initializer_state {
    struct buffer out;
    struct initializer_frame stack[OBJECTION_GIVEN_DEPTH_MAX];
    size_t depth;
    struct objection_problem *problem;
};

static bool emit_string(struct buffer *out, struct text value)
{
    if (value.length == 0) {
        buffer_add_string(out, "{ 0 }");
        return true;
    }
    buffer_add_string(out, "{ ");
    for (size_t i = 0; i < value.length; i++) {
        if (i > 0) {
            buffer_add_string(out, ", ");
        }
        buffer_add_unsigned(out, (unsigned long long)(unsigned char)value.bytes[i]);
    }
    buffer_add_string(out, " }");
    return true;
}

static bool emit_integer(struct buffer *out, const struct json_value *value, struct objection_problem *problem)
{
    if (value->digits.length > 0) {
        if (!objection_integer_fits(value)) {
            objection_refuse(problem, text_of(""), text_of("number out of range"));
            return false;
        }
        buffer_add_text(out, value->digits);
        buffer_add_string(out, "ULL");
        return true;
    }
    if (value->integer == LLONG_MIN) {
        buffer_add_string(out, "(-9223372036854775807LL - 1)");
        return true;
    }
    buffer_add_signed(out, value->integer);
    return true;
}

static bool emit_scalar(struct buffer *out, const struct json_value *value, struct objection_problem *problem)
{
    if (value->kind == JSON_INTEGER) {
        return emit_integer(out, value, problem);
    }
    if (value->kind == JSON_STRING) {
        return emit_string(out, value->string);
    }
    if (value->kind == JSON_TRUE || value->kind == JSON_FALSE) {
        buffer_add_string(out, value->kind == JSON_TRUE ? "true" : "false");
        return true;
    }
    if (value->kind == JSON_NULL) {
        buffer_add_string(out, "NULL");
        return true;
    }
    objection_refuse(problem, text_of(""), text_of("value is not representable"));
    return false;
}

static const struct json_value *take_child(struct buffer *out, struct initializer_frame *frame)
{
    bool is_object = frame->value->kind == JSON_OBJECT;
    size_t index = frame->index++;
    if (!is_object) {
        return frame->value->items[index];
    }
    struct json_member *member = &frame->value->members[index];
    buffer_add_byte(out, '.');
    buffer_add_text(out, member->key);
    buffer_add_string(out, " = ");
    return member->value;
}

static bool emit_child(struct initializer_state *state, const struct json_value *child)
{
    if (child->kind != JSON_OBJECT && child->kind != JSON_ARRAY) {
        return emit_scalar(&state->out, child, state->problem);
    }
    if (child->count == 0) {
        buffer_add_string(&state->out, "{ 0 }");
        return true;
    }
    if (state->depth + 1 >= OBJECTION_GIVEN_DEPTH_MAX) {
        objection_refuse(state->problem, text_of(""), text_of("nesting deeper than 8"));
        return false;
    }
    buffer_add_string(&state->out, "{ ");
    state->depth++;
    state->stack[state->depth] = (struct initializer_frame){child, 0};
    return true;
}

static bool emit_members(struct initializer_state *state)
{
    for (;;) {
        struct initializer_frame *frame = &state->stack[state->depth];
        if (frame->index >= frame->value->count) {
            buffer_add_string(&state->out, " }");
            if (state->depth == 0) {
                return true;
            }
            state->depth--;
            continue;
        }
        if (frame->index > 0) {
            buffer_add_string(&state->out, ", ");
        }
        const struct json_value *child = take_child(&state->out, frame);
        if (!emit_child(state, child)) {
            return false;
        }
    }
}

bool objection_initializer(struct arena *arena, const struct json_value *given, struct text *initializer,
                           struct objection_problem *problem)
{
    struct initializer_state state = {.out = {NULL, NULL, 0, 0}, .stack = {{NULL, 0}}, .depth = 0, .problem = problem};
    buffer_start(&state.out, arena);
    if (given->kind != JSON_OBJECT) {
        objection_refuse(problem, text_of("given"), text_of("given is not an object"));
        return false;
    }
    if (given->count == 0) {
        buffer_add_string(&state.out, "{ 0 }");
        *initializer = buffer_text(&state.out);
        return true;
    }
    buffer_add_string(&state.out, "{ ");
    state.stack[0] = (struct initializer_frame){given, 0};
    if (!emit_members(&state)) {
        return false;
    }
    *initializer = buffer_text(&state.out);
    return true;
}
