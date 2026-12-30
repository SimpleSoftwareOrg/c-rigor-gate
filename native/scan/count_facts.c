#include "count_rooms.h"

#include "product_functions.h"
#include "sites.h"

struct loop_search {
    struct count_question *question;
    const struct trail *read;
    enum shown shown;
    bool found;
    struct list premises;
};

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
        add_fact(target, needs[i].callee == NULL ? "given" : "call", &needs[i]);
    }
    if (question->needs.count == 0) {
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

static struct count_question *open_question(const struct count_index *index, const struct node *room)
{
    struct count_question *question = arena_allocate(index->unit->work.arena, sizeof *question);
    *question = (struct count_question){.index = index, .room = room, .named = count_settled(index, room)};
    return question;
}

static void judge_room(const struct count_index *index, struct node *parameter, struct fact_target *target)
{
    struct node *room = arena_allocate(index->unit->work.arena, sizeof *room);
    *room = (struct node){.kind = KIND_DECLARATION_REFERENCE, .referenced = parameter, .type = parameter->type};
    struct count_question *question = open_question(index, room);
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

static void judge_part(struct loop_search *search, const struct trail *part);

static bool stops_in_room(const struct loop_search *search, const struct node *counter)
{
    const struct count_question *question = search->question;
    const struct premise *premises = search->premises.items;
    bool stops = false;
    for (size_t i = 0; !stops && i < search->premises.count; i++) {
        bool about = premises[i].strict && is_same_value(&question->index->unit->types, premises[i].small, counter);
        stops = about && is_room_or_less(question, premises[i].large);
    }
    return stops;
}

static bool is_ordered(const struct node *node)
{
    static const char *const orders[] = {"<", ">", "<=", ">="};
    return node->kind == KIND_BINARY && node->inner_count == 2 && node_operator_is(node, orders, sizeof orders / sizeof orders[0]);
}

static bool is_required(const struct trail *part)
{
    const struct trail *step = part;
    bool required = true;
    while (required && step->upper != NULL) {
        const struct node *upper = step->upper->node;
        bool loop = upper->kind == KIND_FOR || upper->kind == KIND_WHILE || upper->kind == KIND_DO;
        if (loop) {
            return true;
        }
        required = upper->kind == KIND_PARENTHESES || upper->kind == KIND_IMPLICIT_CAST || (upper->kind == KIND_BINARY && text_is(upper->operator, "&&"));
        step = step->upper;
    }
    return required;
}

static void judge_order(struct loop_search *search, const struct trail *order)
{
    const struct node *node = order->node;
    size_t large = node->operator.bytes[0] == '<' ? 1 : 0;
    struct trail limit = {node->inner[large], large, order};
    struct trail counter = {node->inner[1 - large], 1 - large, order};
    if (stops_in_room(search, counter.node)) {
        search->found = search->found || count_comes_from(search->question, &limit);
        return;
    }
    enum shown before = search->shown;
    search->shown = SHOWN_WITHIN;
    judge_part(search, &limit);
    bool within = search->shown == SHOWN_WITHIN && (is_room_or_less(search->question, limit.node) || count_comes_from(search->question, &limit));
    search->shown = before > search->shown ? before : search->shown;
    if (!within) {
        judge_part(search, &counter);
    }
}

static void judge_value(struct loop_search *search, const struct trail *value)
{
    if (count_comes_from(search->question, value) || search->question->spent) {
        enum shown shown = search->question->spent ? SHOWN_NOT : count_shown(search->question, value);
        search->shown = shown > search->shown ? shown : search->shown;
        search->found = true;
    }
}

static void judge_inner(struct loop_search *search, const struct trail *part)
{
    for (size_t i = 0; i < part->node->inner_count; i++) {
        struct trail inner = {part->node->inner[i], i, part};
        if (inner.node != NULL) {
            judge_part(search, &inner);
        }
    }
}

static void judge_part(struct loop_search *search, const struct trail *part)
{
    static const char *const joining[] = {"&&", "||", "!", "<", ">", "<=", ">=", "==", "!="};
    const struct node *node = part->node;
    bool wraps = node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST;
    bool joins = (node->kind == KIND_BINARY || node->kind == KIND_UNARY) && node_operator_is(node, joining, sizeof joining / sizeof joining[0]);
    if (is_ordered(node) && is_required(part)) {
        judge_order(search, part);
    } else if (wraps || joins) {
        judge_inner(search, part);
    } else {
        judge_value(search, part);
    }
}

static void judge_loops(struct loop_search *search)
{
    for (const struct trail *step = search->read; step->upper != NULL; step = step->upper) {
        const struct node *loop = step->upper->node;
        size_t place = loop->kind == KIND_FOR ? 2 : loop->kind == KIND_DO ? 1 : 0;
        bool loops = loop->kind == KIND_FOR || loop->kind == KIND_WHILE || loop->kind == KIND_DO;
        if (loops && place < loop->inner_count && node_has_content(loop->inner[place])) {
            struct trail condition = {loop->inner[place], place, step->upper};
            struct truth truth = {condition.node, true};
            search->premises.count = 0;
            premises_of_condition(search->question->index->unit->work.arena, truth, &search->premises);
            judge_part(search, &condition);
        }
    }
}

static void judge_read(struct loop_search *search)
{
    size_t needs = search->question->needs.count;
    enum shown before = search->shown;
    judge_loops(search);
    if (count_is_below(search->question, search->read, search->read->node->inner[1])) {
        search->shown = before;
        search->question->needs.count = needs;
    }
}

static void judge_fill(const struct count_index *index, const struct count_fill *fill, struct fact_target *target)
{
    const struct node *call = fill->place->node;
    struct count_question *question = open_question(index, call->inner[fill->array + 1]);
    struct loop_search search = {.question = question, .shown = SHOWN_WITHIN};
    const struct trail *const *reads = index->reads.items;
    question->fill = fill;
    for (size_t i = 0; i < index->reads.count && !question->spent; i++) {
        if (is_same_value(&index->unit->types, call->inner[fill->array], reads[i]->node->inner[0])) {
            search.read = reads[i];
            judge_read(&search);
        }
    }
    if (question->spent) {
        search = (struct loop_search){.question = question, .shown = SHOWN_NOT, .found = true};
    }
    if (search.found) {
        search.shown = is_room_changed(index, fill) ? SHOWN_NOT : search.shown;
        add_answer(target, question, search.shown);
    }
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
        const struct node *call = fills[i].place->node;
        const struct node *callee = function_reference(peel(call->inner[0]));
        target.site = site_of_point(index->unit->files, &call->begin.expansion);
        target.name = shown_name(call->inner[fills[i].array]);
        target.callee = callee == NULL ? text_of("a function pointer") : callee->name;
        judge_fill(index, &fills[i], &target);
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
