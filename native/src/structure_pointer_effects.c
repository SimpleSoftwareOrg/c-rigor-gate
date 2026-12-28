#include "structure_pointers.h"

#include <string.h>

struct link {
    size_t node;
    const struct pointer_move *move;
    size_t callee;
    size_t effect;
};

static void *grown(struct arena *arena, const void *items, size_t count, size_t size)
{
    void *larger = arena_allocate(arena, (2 * count + 8) * size);
    if (count > 0) {
        memcpy(larger, items, count * size);
    }
    return larger;
}

static void add_place(struct pointer_judge *judge, struct pointer_places *places, struct pointer_place place)
{
    for (size_t i = 0; i < places->count; i++) {
        if (pointer_same_place(&places->items[i], &place)) {
            return;
        }
    }
    if (places->count == places->capacity) {
        places->items = grown(judge->model->arena, places->items, places->count, sizeof *places->items);
        places->capacity = 2 * places->count + 8;
    }
    places->items[places->count++] = place;
}

static void add_arguments(struct pointer_judge *judge, struct pointer_places *places, const struct link *link, struct pointer_place argument)
{
    const struct pointer_node *node = &judge->nodes[link->node];
    for (size_t i = 0; i < node->move_count; i++) {
        const struct pointer_place *into = &node->moves[i].into;
        if (into->kind == PLACE_ARGUMENT && into->number == argument.number && into->position == argument.position) {
            struct pointer_place from = node->moves[i].from;
            from.through = from.through || argument.through;
            add_place(judge, places, from);
        }
    }
}

static void add_callee_results(struct pointer_judge *judge, struct pointer_places *places, const struct link *link, struct pointer_place result)
{
    const struct pointer_node *callee = &judge->nodes[link->callee];
    for (size_t i = 0; i < callee->effect_count; i++) {
        struct pointer_place from = callee->effects[i].from;
        from.through = from.through || result.through;
        if (callee->effects[i].kind == EFFECT_RESULT && from.kind == PLACE_PARAMETER) {
            struct pointer_place argument = {PLACE_ARGUMENT, result.number, from.number, from.through, text_of("")};
            add_arguments(judge, places, link, argument);
        } else if (callee->effects[i].kind == EFFECT_RESULT) {
            add_place(judge, places, from);
        }
    }
}

static void add_results(struct pointer_judge *judge, struct pointer_places *places, size_t node, struct pointer_place result)
{
    const struct pointer_call *call = pointer_call_of(&judge->nodes[node], result.number);
    struct link link = {node, NULL, 0, 0};
    for (size_t i = 0; call != NULL && i < call->callee_count; i++) {
        link.callee = call->callees[i];
        add_callee_results(judge, places, &link, result);
    }
    if (call != NULL && call->callee_count == 0 && pointer_returns_first(call->name)) {
        struct pointer_place argument = {PLACE_ARGUMENT, result.number, 0, result.through, text_of("")};
        add_arguments(judge, places, &link, argument);
    }
}

static void resolve(struct pointer_judge *judge, struct pointer_places *places, size_t node)
{
    for (size_t i = 0; i < places->count; i++) {
        if (places->items[i].kind == PLACE_RESULT) {
            add_results(judge, places, node, places->items[i]);
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < places->count; i++) {
        if (places->items[i].kind != PLACE_RESULT) {
            places->items[kept++] = places->items[i];
        }
    }
    places->count = kept;
}

static bool same_effect(const struct pointer_effect *left, const struct pointer_effect *right)
{
    return left->kind == right->kind && pointer_same_place(&left->from, &right->from) && pointer_same_place(&left->into, &right->into);
}

static void add_effect(struct pointer_judge *judge, size_t index, const struct pointer_effect *effect)
{
    struct pointer_node *node = &judge->nodes[index];
    for (size_t i = 0; i < node->effect_count; i++) {
        if (same_effect(&node->effects[i], effect)) {
            return;
        }
    }
    if (node->effect_count == node->effect_capacity) {
        node->effects = grown(judge->model->arena, node->effects, node->effect_count, sizeof *node->effects);
        node->effect_capacity = 2 * node->effect_count + 8;
    }
    node->effects[node->effect_count++] = *effect;
    judge->changed = true;
}

static void add_record(struct pointer_judge *judge, size_t node, const struct pointer_effect *effect)
{
    if (judge->record_count == judge->record_capacity) {
        judge->records = grown(judge->model->arena, judge->records, judge->record_count, sizeof *judge->records);
        judge->record_capacity = 2 * judge->record_count + 8;
    }
    judge->records[judge->record_count++] = (struct pointer_record){node, *effect};
}

static void note(struct pointer_judge *judge, const struct link *link, struct pointer_place value, struct pointer_effect effect)
{
    effect.from = value;
    effect.move = link->move;
    effect.callee = link->callee;
    effect.next = link->effect;
    if (value.kind == PLACE_PARAMETER && !judge->reporting) {
        add_effect(judge, link->node, &effect);
    } else if (value.kind == PLACE_LOCAL && judge->reporting) {
        add_record(judge, link->node, &effect);
    }
}

static enum effect_kind kind_of(const struct pointer_place *value, const struct pointer_place *place)
{
    if (place->kind == PLACE_STATIC) {
        return EFFECT_KEPT;
    }
    bool reached = value->kind == PLACE_LOCAL && place->through;
    return place->kind == PLACE_PARAMETER && !reached ? EFFECT_STORED : EFFECT_UNDECIDED;
}

static void store(struct pointer_judge *judge, const struct link *link, const struct pointer_place *value, const struct pointer_place *place)
{
    struct pointer_effect effect = {kind_of(value, place), *value, {PLACE_UNKNOWN, 0, 0, false, text_of("")}, NULL, 0, 0};
    bool itself = value->kind == PLACE_PARAMETER && place->kind == PLACE_PARAMETER && value->number == place->number;
    bool outlives = value->kind == PLACE_LOCAL && place->number < value->number;
    if (value->through || itself || (place->kind == PLACE_LOCAL && !place->through && !outlives)) {
        return;
    }
    effect.into = effect.kind == EFFECT_STORED ? *place : effect.into;
    note(judge, link, *value, effect);
}

static void store_all(struct pointer_judge *judge, const struct link *link)
{
    static const struct pointer_place unknown = {PLACE_UNKNOWN, 0, 0, false, {"", 0}};
    for (size_t i = 0; i < judge->values.count; i++) {
        for (size_t j = 0; j < judge->places.count; j++) {
            store(judge, link, &judge->values.items[i], &judge->places.items[j]);
        }
        if (judge->places.count == 0) {
            store(judge, link, &judge->values.items[i], &unknown);
        }
    }
}

static void return_all(struct pointer_judge *judge, const struct link *link)
{
    struct pointer_effect effect = {EFFECT_RESULT, judge->places.items[0], judge->places.items[0], link->move, 0, link->effect};
    for (size_t i = 0; i < judge->values.count; i++) {
        effect.from = judge->values.items[i];
        if (effect.from.kind == PLACE_LOCAL && !effect.from.through && judge->reporting) {
            add_record(judge, link->node, &effect);
        } else if (effect.from.kind != PLACE_LOCAL && !judge->reporting) {
            add_effect(judge, link->node, &effect);
        }
    }
}

static void apply_effect(struct pointer_judge *judge, const struct link *link, const struct pointer_effect *effect)
{
    struct pointer_place place = {effect->kind == EFFECT_KEPT ? PLACE_STATIC : PLACE_UNKNOWN, 0, 0, false, text_of("")};
    judge->places.count = 0;
    if (effect->kind != EFFECT_STORED) {
        add_place(judge, &judge->places, place);
        store_all(judge, link);
        return;
    }
    struct pointer_place argument = {PLACE_ARGUMENT, link->move->into.number, effect->into.number, false, text_of("")};
    add_arguments(judge, &judge->places, link, argument);
    resolve(judge, &judge->places, link->node);
    for (size_t i = 0; i < judge->places.count; i++) {
        struct pointer_place *into = &judge->places.items[i];
        into->through = into->through || (effect->into.through && into->kind == PLACE_PARAMETER);
        into->kind = effect->into.through && into->kind == PLACE_STATIC ? PLACE_UNKNOWN : into->kind;
    }
    if (judge->places.count > 0) {
        store_all(judge, link);
    }
}

static void apply_callee(struct pointer_judge *judge, struct link *link)
{
    size_t position = link->move->into.position;
    if (position >= pointer_parameter_count(judge->model, link->callee)) {
        judge->places.count = 0;
        link->effect = (size_t)NO_EFFECT;
        store_all(judge, link);
        return;
    }
    for (size_t i = 0; i < judge->nodes[link->callee].effect_count; i++) {
        struct pointer_effect effect = judge->nodes[link->callee].effects[i];
        if (effect.kind != EFFECT_RESULT && effect.from.number == position) {
            link->effect = i;
            apply_effect(judge, link, &effect);
        }
    }
}

static void apply_call(struct pointer_judge *judge, struct link *link)
{
    const struct pointer_call *call = pointer_call_of(&judge->nodes[link->node], link->move->into.number);
    for (size_t i = 0; call != NULL && i < call->callee_count; i++) {
        link->callee = call->callees[i];
        apply_callee(judge, link);
    }
    if (call != NULL && (call->callee_count > 0 || pointer_keeps_nothing(call->name))) {
        return;
    }
    link->callee = judge->model->node_count;
    link->effect = (size_t)NO_EFFECT;
    bool registers = call != NULL && text_set_has(&judge->policy->registration, call->name);
    struct pointer_place place = {registers ? PLACE_STATIC : PLACE_UNKNOWN, 0, 0, false, text_of("")};
    judge->places.count = 0;
    add_place(judge, &judge->places, place);
    store_all(judge, link);
}

static void apply_move(struct pointer_judge *judge, size_t node, const struct pointer_move *move)
{
    struct link link = {node, move, judge->model->node_count, (size_t)NO_EFFECT};
    judge->values.count = 0;
    judge->places.count = 0;
    add_place(judge, &judge->values, move->from);
    resolve(judge, &judge->values, node);
    if (move->into.kind == PLACE_ARGUMENT) {
        apply_call(judge, &link);
        return;
    }
    add_place(judge, &judge->places, move->into);
    if (move->into.kind == PLACE_RETURN) {
        return_all(judge, &link);
        return;
    }
    resolve(judge, &judge->places, node);
    store_all(judge, &link);
}

static void apply_every(struct pointer_judge *judge)
{
    for (size_t i = 0; i < judge->model->node_count; i++) {
        for (size_t j = 0; j < judge->nodes[i].move_count; j++) {
            apply_move(judge, i, &judge->nodes[i].moves[j]);
        }
    }
}

void pointer_effects_run(struct pointer_judge *judge)
{
    do {
        judge->changed = false;
        apply_every(judge);
    } while (judge->changed);
    judge->reporting = true;
    apply_every(judge);
}
