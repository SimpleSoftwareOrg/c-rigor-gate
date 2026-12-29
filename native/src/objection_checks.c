#include "objection_internal.h"

#include "buffer.h"

struct checks_frame {
    const struct json_value *value;
    size_t index;
    const char *path;
    bool root;
};

struct checks_state {
    struct arena *arena;
    struct buffer *out;
    struct checks_frame stack[OBJECTION_GIVEN_DEPTH_MAX + 1];
    size_t count;
};

static void emit_checks(struct buffer *out, const char *path)
{
    buffer_add_string(out, "_Static_assert(__builtin_classify_type(");
    buffer_add_string(out, path);
    buffer_add_string(out, ") != 13, \"objection union\");\n");
    buffer_add_string(out, "_Static_assert(sizeof(&(");
    buffer_add_string(out, path);
    buffer_add_string(out, ")) > 0, \"objection bitfield\");\n");
}

static char *object_path(struct arena *arena, const struct checks_frame *frame, struct text key)
{
    struct buffer path;
    buffer_start(&path, arena);
    buffer_add_string(&path, frame->path);
    buffer_add_string(&path, frame->root ? "->" : ".");
    buffer_add_text(&path, key);
    return path.bytes;
}

static char *array_path(struct arena *arena, const struct checks_frame *frame, size_t index)
{
    struct buffer path;
    buffer_start(&path, arena);
    buffer_add_string(&path, frame->path);
    buffer_add_byte(&path, '[');
    buffer_add_unsigned(&path, (unsigned long long)index);
    buffer_add_byte(&path, ']');
    return path.bytes;
}

static bool checks_step(struct checks_state *state)
{
    struct checks_frame *frame = &state->stack[state->count - 1];
    if (frame->index >= frame->value->count) {
        state->count--;
        return true;
    }
    bool is_object = frame->value->kind == JSON_OBJECT;
    size_t index = frame->index++;
    const struct json_value *child = is_object ? frame->value->members[index].value : frame->value->items[index];
    char *path = is_object ? object_path(state->arena, frame, frame->value->members[index].key)
                           : array_path(state->arena, frame, index);
    emit_checks(state->out, path);
    if ((child->kind == JSON_OBJECT || child->kind == JSON_ARRAY) && child->count > 0) {
        if (state->count >= OBJECTION_GIVEN_DEPTH_MAX + 1) {
            return false;
        }
        state->stack[state->count] = (struct checks_frame){child, 0, path, false};
        state->count++;
    }
    return true;
}

bool objection_checks(struct buffer *out, struct text function, const struct json_value *given,
                      struct objection_problem *problem)
{
    struct buffer base;
    buffer_start(&base, out->arena);
    buffer_add_string(&base, "((struct ");
    buffer_add_text(&base, function);
    buffer_add_string(&base, "_given *)0)");
    struct checks_state state = {out->arena, out, {{given, 0, base.bytes, true}}, 1};
    while (state.count > 0) {
        if (!checks_step(&state)) {
            objection_refuse(problem, text_of("given"), text_of("nesting deeper than 8"));
            return false;
        }
    }
    return true;
}
