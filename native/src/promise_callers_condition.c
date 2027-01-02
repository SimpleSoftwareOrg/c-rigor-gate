#include "promise_callers_judge.h"

struct condition_state {
    struct arena *arena;
    struct text_set names;
    bool *broken;
};

static bool is_broken(const struct condition_state *state, struct text name)
{
    size_t position = text_set_position(&state->names, name);
    return position >= state->names.count || state->broken[position];
}

static bool break_name(struct condition_state *state, struct text name)
{
    size_t position = text_set_position(&state->names, name);
    if (position >= state->names.count || state->broken[position]) {
        return false;
    }
    state->broken[position] = true;
    return true;
}

static void begin_state(struct arena *arena, const struct promise_callers_answer *answers, size_t count,
                        struct condition_state *state)
{
    state->arena = arena;
    state->names = (struct text_set){NULL, 0U};
    for (size_t index = 0U; index < count; index++) {
        state->names = text_set_join(arena, &state->names, &answers[index].module->promises);
    }
    state->broken = arena_allocate(arena, (state->names.count + 1U) * sizeof *state->broken);
    for (size_t index = 0U; index < state->names.count; index++) {
        state->broken[index] = false;
    }
}

static void break_exported(struct condition_state *state, const struct promise_callers_export *export)
{
    for (size_t index = 0U; index < export->promises.count; index++) {
        if (promise_callers_is_exported(export, export->promises.items[index])) {
            (void)break_name(state, export->promises.items[index]);
        }
    }
}

static void break_unread(struct condition_state *state, const struct promise_callers_module *module)
{
    for (size_t index = 0U; index < module->promises.count; index++) {
        (void)break_name(state, module->promises.items[index]);
    }
}

static bool settle_call(struct condition_state *state, struct json_value *call)
{
    const struct json_value *under = json_get_literal(call, "under");
    bool is_shown = json_is_string(json_get_literal(call, "word"), "shown");
    if (is_shown && under != NULL && is_broken(state, under->string)) {
        json_set_literal(state->arena, call, "word", json_literal(state->arena, "undecided"));
        json_set_literal(state->arena, call, "reason", json_literal(state->arena, "own-promise"));
        is_shown = false;
    }
    return !is_shown && break_name(state, json_get_literal(call, "callee")->string);
}

static bool settle_entry(struct condition_state *state, const struct json_value *entry)
{
    bool is_changed = false;
    const struct json_value *calls = json_get_literal(entry, "calls");
    for (size_t index = 0U; index < calls->count; index++) {
        is_changed = settle_call(state, calls->items[index]) || is_changed;
    }
    return is_changed;
}

static bool settle_document(struct condition_state *state, const struct json_value *document)
{
    bool is_changed = false;
    const struct json_value *callers = json_get_literal(document, "callers");
    for (size_t index = 0U; index < callers->count; index++) {
        is_changed = settle_entry(state, callers->items[index]) || is_changed;
    }
    return is_changed;
}

void promise_callers_settle_conditions(struct arena *arena, const struct promise_callers_plan *plan,
                                       const struct promise_callers_answer *answers)
{
    size_t count = plan->count;
    struct condition_state state;
    begin_state(arena, answers, count, &state);
    for (size_t index = 0U; index < count; index++) {
        if (answers[index].problem != NULL || answers[index].document == NULL) {
            break_unread(&state, answers[index].module);
        }
    }
    for (size_t index = 0U; index < plan->export_count; index++) {
        break_exported(&state, &plan->exports[index]);
    }
    bool is_changed = true;
    while (is_changed) {
        is_changed = false;
        for (size_t index = 0U; index < count; index++) {
            if (promise_callers_answer_counts(&answers[index])) {
                is_changed = settle_document(&state, answers[index].document) || is_changed;
            }
        }
    }
}
