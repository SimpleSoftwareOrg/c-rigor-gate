#include "structure_pointers.h"

#include "buffer.h"

#include <stdlib.h>

static const char pointer_name[] = "a function pointer";

struct described {
    size_t node;
    struct pointer_effect effect;
    struct text callee;
    struct text open_callee;
    size_t open_parameter;
    bool is_pointer;
    bool is_defined;
    size_t module;
};

static struct text callee_name(const struct pointer_judge *judge, size_t node, const struct pointer_effect *effect)
{
    const struct pointer_place *into = &effect->move->into;
    const struct pointer_place *from = &effect->move->from;
    const struct pointer_place *result = into->kind == PLACE_ARGUMENT ? into : from;
    const struct pointer_call *call = pointer_call_of(&judge->nodes[node], result->number);
    if (into->kind == PLACE_ARGUMENT && effect->callee < judge->model->node_count) {
        return judge->model->nodes[effect->callee].func->name;
    }
    if (call == NULL || call->is_pointer) {
        return text_of(pointer_name);
    }
    return call->callee_count == 0 ? call->name : judge->model->nodes[call->callees[0]].func->name;
}

static struct described describe(const struct pointer_judge *judge, const struct pointer_record *record)
{
    struct pointer_effect effect = record->effect;
    struct described described = {record->node, effect, callee_name(judge, record->node, &effect), text_of(""), 0, false, false, 0};
    size_t node = record->node;
    described.module = judge->model->nodes[node].modules[0];
    while (effect.next != (size_t)NO_EFFECT) {
        node = effect.callee;
        effect = judge->nodes[node].effects[effect.next];
    }
    described.open_callee = callee_name(judge, node, &effect);
    described.is_pointer = text_is(described.open_callee, pointer_name);
    described.is_defined = effect.callee < judge->model->node_count;
    described.open_parameter = effect.move->into.kind == PLACE_ARGUMENT ? effect.move->into.position + 1 : 0;
    if (effect.move->into.kind != PLACE_ARGUMENT) {
        described.open_callee = judge->model->nodes[node].func->name;
    }
    return described;
}

static int compare_numbers(size_t left, size_t right)
{
    return (left > right) - (left < right);
}

static int compare_errors(const void *left, const void *right)
{
    const struct described *first = left;
    const struct described *second = right;
    const struct structure_fact *here = first->effect.move->fact;
    const struct structure_fact *there = second->effect.move->fact;
    int order = text_compare(here->file, there->file);
    order = order != 0 ? order : structure_line_compare(here->line, there->line);
    order = order != 0 ? order : text_compare(first->effect.from.name, second->effect.from.name);
    order = order != 0 ? order : text_compare(first->callee, second->callee);
    order = order != 0 ? order : compare_numbers(first->effect.move->into.kind, second->effect.move->into.kind);
    return order != 0 ? order : compare_numbers(first->effect.move->into.position, second->effect.move->into.position);
}

static int compare_ranked(const void *left, const void *right)
{
    const struct described *first = left;
    const struct described *second = right;
    int order = compare_errors(left, right);
    order = order != 0 ? order : compare_numbers(first->module, second->module);
    order = order != 0 ? order : compare_numbers(first->effect.kind, second->effect.kind);
    order = order != 0 ? order : compare_numbers(first->effect.into.number, second->effect.into.number);
    order = order != 0 ? order : compare_numbers(first->effect.callee, second->effect.callee);
    return order != 0 ? order : compare_numbers(first->effect.next, second->effect.next);
}

static int compare_open(const void *left, const void *right)
{
    const struct described *first = left;
    const struct described *second = right;
    int order = compare_numbers(first->module, second->module);
    order = order != 0 ? order : text_compare(first->open_callee, second->open_callee);
    return order != 0 ? order : compare_numbers(first->open_parameter, second->open_parameter);
}

static int compare_undecided(const void *left, const void *right)
{
    int order = compare_open(left, right);
    return order != 0 ? order : compare_ranked(left, right);
}

static struct text into_text(struct pointer_judge *judge, const struct pointer_effect *effect)
{
    struct buffer into;
    if (effect->kind == EFFECT_KEPT) {
        return text_of("static storage");
    }
    if (effect->kind == EFFECT_RESULT) {
        return text_of("the caller");
    }
    buffer_start(&into, judge->model->arena);
    buffer_add_string(&into, "the object of parameter ");
    buffer_add_unsigned(&into, effect->into.number + 1);
    return buffer_text(&into);
}

static struct json_value *path_of(struct pointer_judge *judge, const struct described *described)
{
    struct structure_model *model = judge->model;
    struct json_value *path = json_new(model->arena, JSON_ARRAY);
    struct pointer_effect effect = described->effect;
    size_t node = described->node;
    for (;;) {
        struct buffer step;
        buffer_start(&step, model->arena);
        buffer_add_text(&step, structure_where(model->arena, effect.move->fact->file, effect.move->fact->line));
        buffer_add_byte(&step, ' ');
        buffer_add_text(&step, model->nodes[node].func->name);
        json_append(model->arena, path, json_string(model->arena, buffer_text(&step)));
        if (effect.next == (size_t)NO_EFFECT) {
            return path;
        }
        node = effect.callee;
        effect = judge->nodes[node].effects[effect.next];
    }
}

static void put_place(struct pointer_judge *judge, struct json_value *finding, const struct described *described)
{
    struct structure_model *model = judge->model;
    const struct structure_fact *fact = described->effect.move->fact;
    structure_put(model, finding, "module", model->graded[described->module]->label);
    structure_put(model, finding, "function", model->nodes[described->node].func->name);
    structure_put(model, finding, "file", fact->file);
    structure_put_value(model, finding, "line", fact->line);
}

static void emit_error(struct pointer_judge *judge, const struct described *described)
{
    struct structure_model *model = judge->model;
    const struct pointer_place *into = &described->effect.move->into;
    bool passed = into->kind == PLACE_ARGUMENT;
    struct json_value *finding = structure_finding(model, passed ? "kept-stack-address" : "returned-stack-address", SEVERITY_ERROR);
    put_place(judge, finding, described);
    structure_put(model, finding, "name", described->effect.from.name);
    structure_put(model, finding, "callee", described->callee);
    if (passed) {
        structure_put_value(model, finding, "parameter", json_integer(model->arena, (long long)into->position + 1));
    }
    structure_put(model, finding, "into", into_text(judge, &described->effect));
    structure_put_value(model, finding, "path", path_of(judge, described));
}

static const char *why_open(const struct described *described)
{
    if (described->open_parameter == 0) {
        return "the function stores it where the gate cannot tell";
    }
    if (described->is_pointer) {
        return "a call through a pointer that no function of the product is known to answer";
    }
    return described->is_defined ? "a variable argument" : "the product does not define the callee";
}

static void emit_undecided(struct pointer_judge *judge, const struct described *described, size_t count)
{
    struct structure_model *model = judge->model;
    struct json_value *finding = structure_finding(model, "undecided-stack-address", SEVERITY_INFO);
    put_place(judge, finding, described);
    structure_put(model, finding, "name", described->effect.from.name);
    structure_put(model, finding, "callee", described->open_callee);
    structure_put_value(model, finding, "parameter", json_integer(model->arena, (long long)described->open_parameter));
    structure_put_value(model, finding, "count", json_integer(model->arena, (long long)count));
    structure_put(model, finding, "why", text_of(why_open(described)));
    structure_put_value(model, finding, "path", path_of(judge, described));
}

static size_t select_records(const struct pointer_judge *judge, struct described *selected, bool undecided)
{
    size_t count = 0;
    for (size_t i = 0; i < judge->record_count; i++) {
        if ((judge->records[i].effect.kind == EFFECT_UNDECIDED) == undecided) {
            selected[count++] = describe(judge, &judge->records[i]);
        }
    }
    return count;
}

void pointer_findings(struct pointer_judge *judge)
{
    struct described *selected = arena_allocate(judge->model->arena, (judge->record_count + 1) * sizeof *selected);
    size_t count = select_records(judge, selected, false);
    qsort(selected, count, sizeof *selected, compare_ranked);
    for (size_t i = 0; i < count; i++) {
        if (i == 0 || compare_errors(&selected[i - 1], &selected[i]) != 0) {
            emit_error(judge, &selected[i]);
        }
    }
    count = select_records(judge, selected, true);
    qsort(selected, count, sizeof *selected, compare_undecided);
    size_t first = 0;
    for (size_t i = 1; i <= count; i++) {
        if (i == count || compare_open(&selected[first], &selected[i]) != 0) {
            emit_undecided(judge, &selected[first], i - first);
            first = i;
        }
    }
}

bool structure_pointer_findings(struct structure_model *graded, const struct structure_set *set, const struct structure_policy *policy)
{
    struct structure_model *model = arena_allocate(graded->arena, sizeof *model);
    struct pointer_judge judge = {.model = model, .policy = policy};
    model->context = graded->context;
    model->arena = graded->arena;
    model->with_tests = true;
    structure_build_model(model, set);
    structure_build_sites(model);
    structure_build_taken(model);
    if (!structure_build_typing(model) || !pointer_nodes_read(&judge)) {
        return false;
    }
    pointer_effects_run(&judge);
    pointer_findings(&judge);
    return true;
}
