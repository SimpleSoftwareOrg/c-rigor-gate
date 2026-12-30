#include "count_rooms.h"

#include "product_functions.h"
#include "sites.h"

struct fact_target {
    struct unit_scan *unit;
    struct fact_rows rows;
    struct site site;
    struct text name;
    struct text callee;
    size_t room;
    bool loop;
};

static struct text number_text(struct arena *arena, size_t number)
{
    struct buffer text;
    buffer_start(&text, arena);
    buffer_add_unsigned(&text, number);
    return buffer_text(&text);
}

static struct json_value *start_fact(const struct fact_target *target, struct row_key *key)
{
    struct arena *arena = target->rows.arena;
    struct json_value *fact = target->loop ? site_json(arena, &target->site) : json_new(arena, JSON_OBJECT);
    row_key_start(key, arena);
    if (target->loop) {
        site_key(key, arena, &target->site);
        json_put_literal(arena, fact, "name", json_string(arena, target->name));
        json_put_literal(arena, fact, "call", json_string(arena, target->callee));
        row_key_text(key, target->name);
        row_key_text(key, target->callee);
    } else {
        struct text room = number_text(arena, target->room);
        json_put_literal(arena, fact, "room", json_string(arena, room));
        row_key_text(key, room);
    }
    return fact;
}

static void add_fact(struct fact_target *target, const char *kind, const struct count_need *need)
{
    struct arena *arena = target->rows.arena;
    struct row_key key;
    struct json_value *fact = start_fact(target, &key);
    struct text target_key = need != NULL && need->callee != NULL ? function_key(&target->unit->keys, need->callee) : text_of("");
    struct text position = need != NULL ? number_text(arena, need->position) : text_of("0");
    struct text held = need != NULL ? need->held : text_of("");
    json_put_literal(arena, fact, "kind", json_literal(arena, kind));
    json_put_literal(arena, fact, "to", json_string(arena, target_key));
    json_put_literal(arena, fact, "at", json_string(arena, position));
    json_put_literal(arena, fact, "held", json_string(arena, held));
    row_key_text(&key, text_of(kind));
    row_key_text(&key, target_key);
    row_key_text(&key, position);
    row_key_text(&key, held);
    row_key_order_ends(&key);
    fact_rows_add(&target->rows, &key, fact);
}

static void add_answer(struct fact_target *target, const struct count_question *question, enum shown shown)
{
    const struct count_need *needs = question->needs.items;
    if (shown != SHOWN_WITHIN) {
        add_fact(target, shown == SHOWN_PAST ? "past" : "unshown", NULL);
        return;
    }
    for (size_t i = 0; i < question->needs.count; i++) {
        add_fact(target, needs[i].callee == NULL ? "given" : needs[i].negative ? "signed" : "call", &needs[i]);
    }
    if (question->minus && !target->loop) {
        add_fact(target, "minus", NULL);
    } else if (question->needs.count == 0) {
        add_fact(target, "within", NULL);
    }
}

static bool is_changed(const struct count_index *index, const struct node *value)
{
    const struct count_change *changes = index->changes.items;
    bool changed = false;
    for (size_t i = 0; i < index->changes.count; i++) {
        changed = changed || is_change_of(index, &changes[i], value);
    }
    return changed;
}

static bool gives_signed(struct unit_scan *unit, const struct node *function)
{
    struct text result;
    const struct integer_shape *shape = function_result(function->type, &result) ? integer_shape_of(&unit->types, result) : NULL;
    return shape != NULL && shape->is_signed;
}

static void judge_room(const struct count_index *index, struct node *parameter, struct fact_target *target)
{
    struct node *room = arena_allocate(index->unit->work.arena, sizeof *room);
    *room = (struct node){.kind = KIND_DECLARATION_REFERENCE, .referenced = parameter, .type = parameter->type};
    struct count_question *question = count_question_open(index, room);
    question->negative = gives_signed(index->unit, index->function);
    const struct trail *const *returns = index->returns.items;
    enum shown shown = SHOWN_WITHIN;
    for (size_t i = 0; i < index->returns.count && shown == SHOWN_WITHIN; i++) {
        struct trail value = {node_first_child(returns[i]->node), 0, returns[i]};
        shown = value.node == NULL ? SHOWN_NOT : count_shown(question, &value);
    }
    if (shown != SHOWN_NOT && index->returns.count > 0 && !is_changed(index, room)) {
        add_answer(target, question, shown);
    }
}

static bool returns_count(struct unit_scan *unit, const struct node *function)
{
    struct text result;
    return function->type.length > 0 && function_result(function->type, &result) && is_count_type(&unit->types, result);
}

static bool takes_count(struct unit_scan *unit, const struct node *function)
{
    size_t parameters = 0;
    size_t counts = 0;
    for (size_t i = 0; i < function->inner_count; i++) {
        const struct node *parameter = function->inner[i];
        bool given = parameter != NULL && parameter->kind == KIND_PARAMETER;
        parameters += given ? 1 : 0;
        counts += given && is_count_type(&unit->types, node_type(parameter)) ? 1 : 0;
    }
    return parameters > 1 && counts > 0;
}

static struct json_value *result_facts(const struct count_index *index)
{
    struct fact_target target = {.unit = index->unit, .rows = {index->unit->work.arena, {NULL, 0, 0}}};
    size_t place = 0;
    for (size_t i = 0; i < index->function->inner_count; i++) {
        struct node *parameter = index->function->inner[i];
        if (parameter == NULL || parameter->kind != KIND_PARAMETER) {
            continue;
        }
        if (is_count_type(&index->unit->types, node_type(parameter))) {
            target.room = place;
            judge_room(index, parameter, &target);
        }
        place++;
    }
    return fact_rows_unique_json(&target.rows);
}

static struct text shown_name(const struct node *value)
{
    while (value->referenced == NULL && value->kind != KIND_MEMBER && node_first_child(value) != NULL) {
        value = node_first_child(value);
    }
    struct text name = value->referenced != NULL ? value->referenced->name : value->name;
    return name.length > 0 ? name : text_of("a list");
}

static struct json_value *loop_facts(const struct count_index *index)
{
    struct fact_target target = {.unit = index->unit, .rows = {index->unit->work.arena, {NULL, 0, 0}}, .loop = true};
    const struct count_fill *fills = index->fills.items;
    for (size_t i = 0; i < index->fills.count; i++) {
        struct count_answer answer;
        if (!count_loop_shown(index, &fills[i], &answer)) {
            continue;
        }
        const struct node *call = fills[i].place->node;
        const struct node *callee = function_reference(peel(call->inner[0]));
        target.site = site_of_point(index->unit->files, &call->begin.expansion);
        target.name = shown_name(call->inner[fills[i].array]);
        target.callee = callee == NULL ? text_of("a function pointer") : callee->name;
        add_answer(&target, answer.question, answer.shown);
    }
    return fact_rows_unique_json(&target.rows);
}

static void put(struct unit_scan *unit, struct json_value *fact, const char *name, struct json_value *rows)
{
    if (rows->count > 0) {
        json_put_literal(unit->work.arena, fact, name, rows);
    }
}

void count_room_facts(struct unit_scan *unit, const struct node *function, struct json_value *fact)
{
    struct count_presence presence = count_presence_of(unit, node_body(function));
    bool summary = returns_count(unit, function) && takes_count(unit, function);
    if (presence.damaged) {
        return;
    }
    struct count_index *index = arena_allocate(unit->work.arena, sizeof *index);
    put(unit, fact, "plain_loops", plain_loop_facts(unit, node_body(function)));
    if (!summary && !(presence.fills && presence.reads)) {
        return;
    }
    count_index_open(index, unit, function);
    if (summary) {
        put(unit, fact, "count_results", result_facts(index));
    }
    if (presence.fills && presence.reads) {
        put(unit, fact, "count_loops", loop_facts(index));
    }
}
